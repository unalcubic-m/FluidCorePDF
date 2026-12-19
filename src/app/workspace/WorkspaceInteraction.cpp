#include "workspace/WorkspaceInteraction.h"
#include "FluidCoreEngine.h"
#include "graph/GraphTopology.h"
#include "undo/WorkspaceCommands.h"
#include "workspace/CanvasStrokeNode.h"
#include "workspace/CardLayoutEngine.h"
#include "workspace/CardStackNode.h"
#include "workspace/ExcerptCardNode.h"
#include "workspace/ExcerptPayload.h"
#include "workspace/NoteLayout.h"
#include "workspace/WorkspaceView.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <iomanip>
#include <sstream>

namespace FluidCoreApp {

namespace {

WorkspaceView* workspaceFor(GtkWidget* area) {
    return area ? static_cast<WorkspaceView*>(
                      g_object_get_data(G_OBJECT(area), "workspace-view-instance"))
                : nullptr;
}

std::string selectionText(GtkSelectionData* data) {
    // GTK 3.24.41 on Mint does not recognize the uppercase UTF-8 target.
    // Bare text/plain can also contain UTF-8 despite GTK assuming Latin-1.
    const auto target = gtk_selection_data_get_target(data);
    if (target == gdk_atom_intern_static_string("text/plain") ||
        target == gdk_atom_intern_static_string("text/plain;charset=UTF-8")) {
        auto* bytes = reinterpret_cast<const char*>(gtk_selection_data_get_data(data));
        const int length = gtk_selection_data_get_length(data);
        if (bytes && length > 0 && g_utf8_validate(bytes, length, nullptr))
            return {bytes, static_cast<std::size_t>(length)};
    }
    auto* utf8 = gtk_selection_data_get_text(data);
    std::string text = utf8 ? reinterpret_cast<const char*>(utf8) : "";
    g_free(utf8);
    return text;
}

} // namespace

std::string WorkspaceInteraction::getAssetsImagesDirectory(const std::string& projectBundlePath) {
    if (!projectBundlePath.empty()) {
        std::filesystem::path bundleImages =
            std::filesystem::path(projectBundlePath) / "assets" / "images";
        return bundleImages.string();
    }
    std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "FluidCore" /
                                    "session_assets" / "assets" / "images";
    return tempDir.string();
}

std::string WorkspaceInteraction::allocateUniqueImageFilename(const std::string& assetsDir,
                                                              const std::string& prefix) {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tmVal;
#if defined(_WIN32)
    localtime_s(&tmVal, &tt);
#else
    localtime_r(&tt, &tmVal);
#endif
    char timeBuf[32];
    std::strftime(timeBuf, sizeof(timeBuf), "%Y%m%d_%H%M%S", &tmVal);

    static std::atomic<uint32_t> s_seqCounter{1};
    uint32_t seq = s_seqCounter.fetch_add(1);

    std::error_code ec;
    for (int attempt = 0; attempt < 10000; ++attempt) {
        std::ostringstream ss;
        ss << prefix << "_" << timeBuf << "_" << std::setw(3) << std::setfill('0') << seq << ".png";
        std::string filename = ss.str();
        std::filesystem::path target = std::filesystem::path(assetsDir) / filename;
        if (!std::filesystem::exists(target, ec)) {
            return filename;
        }
        seq = s_seqCounter.fetch_add(1);
    }
    return prefix + "_" + std::to_string(g_get_real_time()) + ".png";
}

FluidCore::Rectangle WorkspaceInteraction::getMinimapRect(const WorkspaceState& state,
                                                          int viewWidth, int viewHeight) {
    const double w = std::min(state.minimapWidth, viewWidth * 0.4);
    const double h = std::min(state.minimapHeight, viewHeight * 0.4);
    const double x = viewWidth - w - state.minimapMargin;
    const double y = viewHeight - h - state.minimapMargin;
    return {x, y, w, h};
}

bool WorkspaceInteraction::minimapHitTest(const WorkspaceState& state, double screenX,
                                          double screenY, int viewWidth, int viewHeight) {
    const bool isVisible = state.showMinimap || state.isSpacePeekingMinimap;
    if (!isVisible)
        return false;
    const FluidCore::Rectangle r = getMinimapRect(state, viewWidth, viewHeight);
    return screenX >= r.x && screenX <= r.x + r.w && screenY >= r.y && screenY <= r.y + r.h;
}

void WorkspaceInteraction::handleMinimapInteraction(WorkspaceState& state,
                                                    FluidCore::FluidCoreAPI& api, GtkWidget* area,
                                                    double screenX, double screenY, int viewWidth,
                                                    int viewHeight) {
    const FluidCore::Rectangle mm = getMinimapRect(state, viewWidth, viewHeight);
    if (mm.w <= 0.0 || mm.h <= 0.0)
        return;

    FluidCore::Rectangle wsBounds = api.getWorkspaceBounds();
    const double currentViewW = viewWidth / state.viewport.zoom;
    const double currentViewH = viewHeight / state.viewport.zoom;

    if (wsBounds.w <= 0.0 || wsBounds.h <= 0.0) {
        wsBounds = {state.viewport.originX, state.viewport.originY, currentViewW, currentViewH};
    } else {
        const double minX = std::min(wsBounds.x, state.viewport.originX);
        const double minY = std::min(wsBounds.y, state.viewport.originY);
        const double maxX =
            std::max(wsBounds.x + wsBounds.w, state.viewport.originX + currentViewW);
        const double maxY =
            std::max(wsBounds.y + wsBounds.h, state.viewport.originY + currentViewH);
        wsBounds = {minX, minY, maxX - minX, maxY - minY};
    }

    const double padX = std::max(wsBounds.w * 0.1, 100.0);
    const double padY = std::max(wsBounds.h * 0.1, 100.0);
    const double mapWorldX = wsBounds.x - padX;
    const double mapWorldY = wsBounds.y - padY;
    const double mapWorldW = wsBounds.w + padX * 2.0;
    const double mapWorldH = wsBounds.h + padY * 2.0;

    const double nx = std::clamp((screenX - (mm.x + 8.0)) / (mm.w - 16.0), 0.0, 1.0);
    const double ny = std::clamp((screenY - (mm.y + 24.0)) / (mm.h - 32.0), 0.0, 1.0);

    const double targetCenterX = mapWorldX + nx * mapWorldW;
    const double targetCenterY = mapWorldY + ny * mapWorldH;

    state.viewport.originX = targetCenterX - currentViewW / 2.0;
    state.viewport.originY = targetCenterY - currentViewH / 2.0;

    if (area && GTK_IS_WIDGET(area)) {
        gtk_widget_queue_draw(area);
    }
}

const FluidCore::WorkspaceNode* WorkspaceInteraction::hitTestChildNodeAtWorldPoint(
    FluidCore::FluidCoreAPI& api, const FluidCore::Point& worldPt, std::string* outParentStackId) {
    const FluidCore::Rectangle queryRect{worldPt.x - 1.0, worldPt.y - 1.0, 2.0, 2.0};
    auto hits = api.queryVisibleNodes(queryRect);
    // The renderer paints the last overlapping card on top.
    std::reverse(hits.begin(), hits.end());
    for (const auto* node : hits) {
        if (const auto* stack = dynamic_cast<const FluidCore::CardStackNode*>(node)) {
            if (!stack->isCollapsed()) {
                const auto& children = stack->children();
                for (auto it = children.rbegin(); it != children.rend(); ++it) {
                    if (*it) {
                        const auto b = (*it)->bounds();
                        if (worldPt.x >= b.x && worldPt.x <= b.x + b.w && worldPt.y >= b.y &&
                            worldPt.y <= b.y + b.h) {
                            if (outParentStackId) {
                                *outParentStackId = stack->id();
                            }
                            return it->get();
                        }
                    }
                }
            }
        }
    }
    return nullptr;
}

const FluidCore::WorkspaceNode*
WorkspaceInteraction::hitTestNodeAtWorldPoint(FluidCore::FluidCoreAPI& api,
                                              const FluidCore::Point& worldPt) {
    const FluidCore::Rectangle queryRect{worldPt.x - 1.0, worldPt.y - 1.0, 2.0, 2.0};
    auto hits = api.queryVisibleNodes(queryRect);
    // The renderer paints the last overlapping card on top.
    std::reverse(hits.begin(), hits.end());
    for (const auto* node : hits) {
        if (dynamic_cast<const FluidCore::ExcerptCardNode*>(node) ||
            dynamic_cast<const FluidCore::CardStackNode*>(node)) {
            const auto b = node->bounds();
            if (worldPt.x >= b.x && worldPt.x <= b.x + b.w && worldPt.y >= b.y &&
                worldPt.y <= b.y + b.h) {
                return node;
            }
        }
    }
    for (const auto* node : hits) {
        if (!dynamic_cast<const FluidCore::CanvasStrokeNode*>(node)) {
            const auto b = node->bounds();
            if (worldPt.x >= b.x && worldPt.x <= b.x + b.w && worldPt.y >= b.y &&
                worldPt.y <= b.y + b.h) {
                return node;
            }
        }
    }
    return nullptr;
}

std::string WorkspaceInteraction::hitTestEdgeAtWorldPoint(FluidCore::FluidCoreAPI& api,
                                                          const FluidCore::Point& worldPt,
                                                          double tolerance) {
    const auto edgeIds = api.getAllEdges();
    for (const auto& eid : edgeIds) {
        FluidCore::BezierSpline spline = api.getEdgeGeometry(eid);
        if (FluidCore::GraphTopology::hitTestSpline(spline, worldPt, tolerance)) {
            return eid;
        }
    }
    return "";
}

void WorkspaceInteraction::showEdgeContextMenu(WorkspaceState& state, FluidCore::FluidCoreAPI& api,
                                               GtkWidget* area, const std::string& edgeId,
                                               GdkEventButton* event) {
    state.selectedEdgeId = edgeId;
    state.selectedNodeId.reset();
    if (area && GTK_IS_WIDGET(area)) {
        gtk_widget_queue_draw(area);
    }

    struct MenuContext {
        WorkspaceState* state;
        FluidCore::FluidCoreAPI* api;
        GtkWidget* area;
    };
    auto* ctx = new MenuContext{&state, &api, area};

    GtkWidget* menu = gtk_menu_new();
    GtkWidget* deleteItem = gtk_menu_item_new_with_label("Delete Connector");
    g_signal_connect_data(
        deleteItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer data) {
            auto* c = static_cast<MenuContext*>(data);
            if (c && c->state && c->state->selectedEdgeId) {
                auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(c->api);
                WorkspaceView* wsView = (c->area && GTK_IS_WIDGET(c->area))
                                            ? static_cast<WorkspaceView*>(g_object_get_data(
                                                  G_OBJECT(c->area), "workspace-view-instance"))
                                            : nullptr;
                if (wsView && engine) {
                    wsView->undoStack().pushAndExecute(
                        std::make_unique<FluidCore::RemoveEdgeCommand>(engine->graphTopology(),
                                                                       *c->state->selectedEdgeId));
                } else {
                    c->api->removeEdge(*c->state->selectedEdgeId);
                }
                c->state->selectedEdgeId.reset();
                if (c->area && GTK_IS_WIDGET(c->area)) {
                    gtk_widget_queue_draw(c->area);
                }
            }
        }),
        ctx, [](gpointer data, GClosure*) { delete static_cast<MenuContext*>(data); },
        static_cast<GConnectFlags>(0));

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), deleteItem);
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), reinterpret_cast<GdkEvent*>(event));
}

void WorkspaceInteraction::showNodeContextMenu(WorkspaceState& state, FluidCore::FluidCoreAPI& api,
                                               GtkWidget* area,
                                               const FluidCore::WorkspaceNode* node,
                                               const std::string& parentStackId,
                                               GdkEventButton* event) {
    if (!node)
        return;
    const std::string nodeId = node->id();
    state.selectedNodeId = nodeId;
    state.selectedEdgeId.reset();
    if (area && GTK_IS_WIDGET(area)) {
        gtk_widget_queue_draw(area);
    }

    struct MenuContext {
        WorkspaceState* state;
        FluidCore::FluidCoreAPI* api;
        GtkWidget* area;
        std::string nodeId;
        std::string parentStackId;
    };
    auto* ctx = new MenuContext{&state, &api, area, nodeId, parentStackId};

    GtkWidget* menu = gtk_menu_new();
    const bool isStack = (dynamic_cast<const FluidCore::CardStackNode*>(node) != nullptr);

    const auto* note = dynamic_cast<const FluidCore::ExcerptCardNode*>(node);
    if (note && note->isNote()) {
        struct Choice {
            const char* label;
            FluidCore::Color color;
        };
        static constexpr Choice palette[] = {
            {"Neutral", {248, 249, 251, 255}},
            {"Pale yellow", FluidCore::ExcerptCardNode::kDefaultNoteColor},
            {"Pale blue", {219, 236, 254, 255}},
            {"Pale green", {218, 245, 227, 255}},
            {"Pale pink", {255, 226, 235, 255}},
        };
        auto* background = gtk_menu_item_new_with_label("Note color");
        auto* colors = gtk_menu_new();
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(background), colors);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), background);
        const auto current = note->color();
        for (guint i = 0; i < G_N_ELEMENTS(palette); ++i) {
            auto* item = gtk_check_menu_item_new_with_label(palette[i].label);
            const auto color = palette[i].color;
            gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(item), TRUE);
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item),
                                           current.r == color.r && current.g == color.g &&
                                               current.b == color.b && current.a == color.a);
            g_object_set_data(G_OBJECT(item), "note-color-index", GUINT_TO_POINTER(i));
            g_signal_connect(
                item, "activate", G_CALLBACK(+[](GtkCheckMenuItem* item, gpointer data) {
                    if (!gtk_check_menu_item_get_active(item))
                        return;
                    auto* c = static_cast<MenuContext*>(data);
                    auto* view = workspaceFor(c->area);
                    auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(c->api);
                    const auto* note = dynamic_cast<const FluidCore::ExcerptCardNode*>(
                        c->api->findNode(c->nodeId));
                    if (!view || !engine || !note || !note->isNote())
                        return;
                    auto index = GPOINTER_TO_UINT(
                        g_object_get_data(G_OBJECT(item), "note-color-index"));
                    view->undoStack().pushAndExecute(std::make_unique<FluidCore::EditNoteCommand>(
                        engine->workspaceModel(), c->nodeId, note->textSnippet(), note->bounds().h,
                        palette[index].color));
                    gtk_widget_queue_draw(c->area);
                }),
                ctx);
            gtk_menu_shell_append(GTK_MENU_SHELL(colors), item);
        }
    }

    if (isStack) {
        GtkWidget* renameItem = gtk_menu_item_new_with_label("Rename Stack…");
        g_signal_connect_data(
            renameItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer data) {
                auto* c = static_cast<MenuContext*>(data);
                if (c && c->area) {
                    auto* renameFn = static_cast<std::function<void(const std::string&)>*>(
                        g_object_get_data(G_OBJECT(c->area), "workspace-rename-handler"));
                    if (renameFn) {
                        (*renameFn)(c->nodeId);
                    } else {
                        promptRenameStack(*c->api, c->area, c->nodeId);
                    }
                }
            }),
            ctx, nullptr, static_cast<GConnectFlags>(0));
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), renameItem);

        GtkWidget* sep = gtk_separator_menu_item_new();
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), sep);
    }

    GtkWidget* deleteItem = gtk_menu_item_new_with_label(isStack ? "Delete Stack" : "Delete Card");
    g_signal_connect_data(
        deleteItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer data) {
            auto* c = static_cast<MenuContext*>(data);
            if (c && c->state) {
                auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(c->api);
                WorkspaceView* wsView = (c->area && GTK_IS_WIDGET(c->area))
                                            ? static_cast<WorkspaceView*>(g_object_get_data(
                                                  G_OBJECT(c->area), "workspace-view-instance"))
                                            : nullptr;
                if (wsView && engine) {
                    FluidCore::deleteNodeWithEdges(wsView->undoStack(), engine->workspaceModel(),
                                                    engine->graphTopology(), c->nodeId);
                } else {
                    if (!c->parentStackId.empty()) {
                        c->api->extractChildFromStack(c->parentStackId, c->nodeId, {0, 0});
                    }
                    c->api->removeNode(c->nodeId);
                }
                c->state->selectedNodeId.reset();
                if (c->area && GTK_IS_WIDGET(c->area)) {
                    gtk_widget_queue_draw(c->area);
                }
            }
        }),
        ctx, [](gpointer data, GClosure*) { delete static_cast<MenuContext*>(data); },
        static_cast<GConnectFlags>(0));

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), deleteItem);
    g_signal_connect_swapped(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), menu);
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), reinterpret_cast<GdkEvent*>(event));
}

void WorkspaceInteraction::promptRenameStack(FluidCore::FluidCoreAPI& api, GtkWidget* area,
                                             const std::string& stackId) {
    if (area && GTK_IS_WIDGET(area)) {
        auto* renameFn = static_cast<std::function<void(const std::string&)>*>(
            g_object_get_data(G_OBJECT(area), "workspace-rename-handler"));
        if (renameFn) {
            (*renameFn)(stackId);
            return;
        }
    }

    GtkWidget* toplevel = area ? gtk_widget_get_toplevel(area) : nullptr;
    GtkWindow* parentWin = (toplevel && GTK_IS_WINDOW(toplevel)) ? GTK_WINDOW(toplevel) : nullptr;

    GtkWidget* dialog = gtk_dialog_new_with_buttons(
        "Rename Stack", parentWin,
        static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT), "_Cancel",
        GTK_RESPONSE_CANCEL, "_Rename", GTK_RESPONSE_ACCEPT, nullptr);

    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 360, -1);
    gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);

    GtkWidget* contentArea = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_container_set_border_width(GTK_CONTAINER(contentArea), 14);
    gtk_box_set_spacing(GTK_BOX(contentArea), 8);

    GtkWidget* label = gtk_label_new("Enter a new name for this card stack:");
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_box_pack_start(GTK_BOX(contentArea), label, FALSE, FALSE, 0);

    GtkWidget* entry = gtk_entry_new();
    const std::string currentTitle = api.getStackTitle(stackId);
    gtk_entry_set_text(GTK_ENTRY(entry), currentTitle.c_str());
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_box_pack_start(GTK_BOX(contentArea), entry, FALSE, FALSE, 0);

    struct DialogCtx {
        FluidCore::FluidCoreAPI* api;
        GtkWidget* area;
        GtkWidget* entry;
        std::string stackId;
    };
    auto* ctx = new DialogCtx{&api, area, entry, stackId};

    g_signal_connect_data(
        dialog, "response", G_CALLBACK(+[](GtkDialog* dlg, gint response, gpointer data) {
            auto* c = static_cast<DialogCtx*>(data);
            if (c && response == GTK_RESPONSE_ACCEPT) {
                const gchar* newText = gtk_entry_get_text(GTK_ENTRY(c->entry));
                if (newText && newText[0] != '\0') {
                    c->api->setStackTitle(c->stackId, std::string(newText));
                }
            }
            if (c && c->area && GTK_IS_WIDGET(c->area)) {
                gtk_widget_queue_draw(c->area);
            }
            gtk_widget_destroy(GTK_WIDGET(dlg));
        }),
        ctx, [](gpointer data, GClosure*) { delete static_cast<DialogCtx*>(data); },
        static_cast<GConnectFlags>(0));

    gtk_widget_show_all(dialog);
}

bool WorkspaceInteraction::usableText(const std::string& text) {
    if (!g_utf8_validate(text.data(), text.size(), nullptr))
        return false;
    for (const char* p = text.c_str(); *p; p = g_utf8_next_char(p)) {
        const auto ch = g_utf8_get_char(p);
        if (g_unichar_isprint(ch) && !g_unichar_isspace(ch))
            return true;
    }
    return false;
}

bool WorkspaceInteraction::insertNote(WorkspaceState& state, FluidCore::FluidCoreAPI& api,
                                      FluidCore::Point topLeft, const std::string& text,
                                      FluidCore::UndoStack* history,
                                      const FluidCore::ExcerptCardNode* original) {
    if (!usableText(text) || (original && !original->isNote()))
        return false;

    gchar* uuid = g_uuid_string_random();
    const std::string id = std::string("note-") + uuid;
    g_free(uuid);
    const double width = original ? original->bounds().w : NoteLayout::DefaultWidth;
    const FluidCore::Rectangle bounds{topLeft.x, topLeft.y, width, NoteLayout::height(text, width)};
    auto card = FluidCore::ExcerptCardNode::makeNote(id, bounds, text);
    if (original) {
        card->setColor(original->color());
        card->setTags(original->tags());
    }
    card->setCreationTimestamp(g_get_real_time() / 1000);
    auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(&api);
    if (history && engine) {
        if (!history->pushAndExecute(std::make_unique<FluidCore::InsertNodeCommand>(
                engine->workspaceModel(), std::move(card))))
            return false;
    } else if (api.insertNode(std::move(card)).empty()) {
        return false;
    }
    state.selectedEdgeId.reset();
    state.selectedNodeId = id;
    return true;
}

std::string WorkspaceInteraction::clipboardText(GtkClipboard* clipboard, bool requireContent) {
    // GTK's default text request can miss bare text/plain and uppercase
    // charset=UTF-8 on X11. Request advertised plain targets directly.
    GdkAtom* targets = nullptr;
    gint count = 0;
    if (!gtk_clipboard_wait_for_targets(clipboard, &targets, &count))
        return {};
    std::string text;
    for (const char* mime : {"UTF8_STRING", "text/plain;charset=utf-8", "text/plain;charset=UTF-8",
                             "text/plain", "COMPOUND_TEXT", "TEXT", "STRING"}) {
        const auto target = gdk_atom_intern_static_string(mime);
        if (std::find(targets, targets + count, target) == targets + count)
            continue;
        if (auto* selection = gtk_clipboard_wait_for_contents(clipboard, target)) {
            text = selectionText(selection);
            gtk_selection_data_free(selection);
            // Whitespace is a valid insert inside an editor. On the canvas,
            // try other formats before falling back to an image.
            if (!text.empty() && (!requireContent || usableText(text)))
                break;
            text.clear();
        }
    }
    g_free(targets);
    return text;
}

bool WorkspaceInteraction::pasteText(WorkspaceState& state, FluidCore::FluidCoreAPI& api,
                                     GtkWidget* area) {
    const int width = gtk_widget_get_allocated_width(area);
    const int height = gtk_widget_get_allocated_height(area);
    auto* window = gtk_widget_get_window(area);
    auto* seat = gdk_display_get_default_seat(gtk_widget_get_display(area));
    auto* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
    double x = 0, y = 0;
    const bool inside = window && pointer &&
                        gdk_device_get_window_at_position_double(pointer, &x, &y) == window &&
                        x >= 0 && x < width && y >= 0 && y < height;
    if (!inside) {
        // Center the first lines, keeping the start of long notes visible.
        x = std::max(0.0, (width - NoteLayout::DefaultWidth * state.viewport.zoom) / 2);
        y = std::max(0.0, (height - NoteLayout::MinHeight * state.viewport.zoom) / 2);
    }
    const auto position = state.viewport.screenToWorld(x, y);
    // A slow clipboard owner can spin GTK's event loop. If the user moved
    // into an editor or closed the window, cancel both text and image paste.
    const bool focused = gtk_widget_is_focus(area);
    g_object_ref(area);
    auto text = clipboardText(gtk_widget_get_clipboard(area, GDK_SELECTION_CLIPBOARD), true);
    const bool canceled = !gtk_widget_get_mapped(area) || (focused && !gtk_widget_is_focus(area));
    g_object_unref(area);
    if (canceled)
        return true;
    auto* view = workspaceFor(area);
    if (!insertNote(state, api, position, text, view ? &view->undoStack() : nullptr))
        return false;
    gtk_widget_queue_draw(area);
    return true;
}

void WorkspaceInteraction::handleExcerptDrop(WorkspaceState& state, FluidCore::FluidCoreAPI& api,
                                             GtkWidget* area, GdkDragContext* context, gint x,
                                             gint y, GtkSelectionData* data, guint info, guint time,
                                             const ExcerptAddedCallback& excerptAddedCb) {
    (void)info;
    state.isDropHovering = false;

    const guchar* rawData = gtk_selection_data_get_data(data);
    const gint len = gtk_selection_data_get_length(data);
    if (!rawData || len <= 0) {
        gtk_drag_finish(context, FALSE, FALSE, time);
        return;
    }

    FluidCore::Point dropWorld = state.viewport.screenToWorld(x, y);
    auto* wsView = workspaceFor(area);
    auto target = gtk_selection_data_get_target(data);

    // 1. Only a same-app excerpt target can carry a PDF source. A plain
    // text drop may itself happen to contain a serialized excerpt.
    std::optional<FluidCore::ExcerptDropPayload> payloadOpt;
    if (target == gdk_atom_intern_static_string("application/x-fluid-excerpt"))
        payloadOpt = FluidCore::deserializeExcerptPayload(rawData, len);

    // 2. Dragged file URIs from Windows Explorer / Desktop / Browser
    if (target == gdk_atom_intern_static_string("text/uri-list")) {
        gchar** uris = gtk_selection_data_get_uris(data);
        if (uris) {
            std::string assetsDir =
                WorkspaceInteraction::getAssetsImagesDirectory(state.projectBundlePath);
            std::error_code ec;
            std::filesystem::create_directories(assetsDir, ec);

            int droppedCount = 0;
            for (int i = 0; uris[i] != nullptr; ++i) {
                gchar* localFilename = g_filename_from_uri(uris[i], nullptr, nullptr);
                if (!localFilename)
                    continue;

                std::string filePath(localFilename);
                g_free(localFilename);

                std::filesystem::path p(filePath);
                std::string ext = p.extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(),
                               [](unsigned char c) { return std::tolower(c); });

                if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" ||
                    ext == ".webp" || ext == ".gif" || ext == ".tiff" || ext == ".ico") {
                    GError* gerr = nullptr;
                    GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file(filePath.c_str(), &gerr);
                    if (pixbuf) {
                        std::string uniqueName =
                            WorkspaceInteraction::allocateUniqueImageFilename(assetsDir, "image");
                        std::filesystem::path target =
                            std::filesystem::path(assetsDir) / uniqueName;
                        gboolean saved =
                            gdk_pixbuf_save(pixbuf, target.string().c_str(), "png", nullptr, NULL);
                        if (saved) {
                            int imgW = gdk_pixbuf_get_width(pixbuf);
                            int imgH = gdk_pixbuf_get_height(pixbuf);

                            double cardW = 320.0;
                            double headerH = 28.0;
                            double cardH =
                                (imgW > 0)
                                    ? (headerH + 16.0 + (cardW - 32.0) * ((double)imgH / imgW))
                                    : 240.0;
                            cardH = std::clamp(cardH, 120.0, 800.0);

                            double offsetX = droppedCount * 24.0;
                            double offsetY = droppedCount * 24.0;
                            FluidCore::Rectangle bounds{dropWorld.x + offsetX,
                                                        dropWorld.y + offsetY, cardW, cardH};

                            static std::atomic<uint64_t> s_imgDropSeq{0};
                            uint64_t ts = static_cast<uint64_t>(g_get_real_time());
                            std::string cardId = "card-img-" + std::to_string(ts) + "-" +
                                                 std::to_string(++s_imgDropSeq);

                            std::string sourceDocId = "assets/images/" + uniqueName;
                            auto card = std::make_unique<FluidCore::ExcerptCardNode>(
                                cardId, bounds, sourceDocId, 0, FluidCore::Rectangle{0, 0, 1, 1},
                                p.filename().string(), true, FluidCore::Color{220, 225, 235, 255},
                                ts);

                            auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(&api);
                            if (wsView && engine) {
                                wsView->undoStack().pushAndExecute(
                                    std::make_unique<FluidCore::InsertNodeCommand>(
                                        engine->workspaceModel(), std::move(card)));
                            } else {
                                api.insertNode(std::move(card));
                            }
                            droppedCount++;
                        }
                        g_object_unref(pixbuf);
                    }
                }
            }
            g_strfreev(uris);

            if (droppedCount > 0) {
                if (area && GTK_IS_WIDGET(area)) {
                    gtk_widget_queue_draw(area);
                }
                gtk_drag_finish(context, TRUE, FALSE, time);
                return;
            }
        }
    }

    // 3. Raw pixbuf drop
    if (gtk_targets_include_image(&target, 1, FALSE)) {
        GdkPixbuf* pixbuf = gtk_selection_data_get_pixbuf(data);
        if (pixbuf) {
            std::string assetsDir =
                WorkspaceInteraction::getAssetsImagesDirectory(state.projectBundlePath);
            std::error_code ec;
            std::filesystem::create_directories(assetsDir, ec);

            std::string uniqueName =
                WorkspaceInteraction::allocateUniqueImageFilename(assetsDir, "image");
            std::filesystem::path target = std::filesystem::path(assetsDir) / uniqueName;
            gboolean saved = gdk_pixbuf_save(pixbuf, target.string().c_str(), "png", nullptr, NULL);
            if (saved) {
                int imgW = gdk_pixbuf_get_width(pixbuf);
                int imgH = gdk_pixbuf_get_height(pixbuf);

                double cardW = 320.0;
                double headerH = 28.0;
                double cardH =
                    (imgW > 0) ? (headerH + 16.0 + (cardW - 32.0) * ((double)imgH / imgW)) : 240.0;
                cardH = std::clamp(cardH, 120.0, 800.0);

                FluidCore::Rectangle bounds{dropWorld.x, dropWorld.y, cardW, cardH};

                static std::atomic<uint64_t> s_imgDropSeq{0};
                uint64_t ts = static_cast<uint64_t>(g_get_real_time());
                std::string cardId =
                    "card-img-" + std::to_string(ts) + "-" + std::to_string(++s_imgDropSeq);

                std::string sourceDocId = "assets/images/" + uniqueName;
                auto card = std::make_unique<FluidCore::ExcerptCardNode>(
                    cardId, bounds, sourceDocId, 0, FluidCore::Rectangle{0, 0, 1, 1}, uniqueName,
                    true, FluidCore::Color{220, 225, 235, 255}, ts);

                auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(&api);
                if (wsView && engine) {
                    wsView->undoStack().pushAndExecute(
                        std::make_unique<FluidCore::InsertNodeCommand>(engine->workspaceModel(),
                                                                       std::move(card)));
                } else {
                    api.insertNode(std::move(card));
                }
                if (area && GTK_IS_WIDGET(area)) {
                    gtk_widget_queue_draw(area);
                }
                g_object_unref(pixbuf);
                gtk_drag_finish(context, TRUE, FALSE, time);
                return;
            }
            g_object_unref(pixbuf);
        }
    }

    // 4. External text is a personal note, without a source anchor.
    if (gtk_targets_include_text(&target, 1) ||
        target == gdk_atom_intern_static_string("text/plain;charset=UTF-8")) {
        const bool inserted = insertNote(state, api, dropWorld, selectionText(data),
                                         wsView ? &wsView->undoStack() : nullptr);
        if (area)
            gtk_widget_queue_draw(area);
        gtk_drag_finish(context, inserted, FALSE, time);
        return;
    }

    if (payloadOpt.has_value()) {
        const auto& payload = *payloadOpt;
        static std::atomic<uint64_t> s_excerptSeq{0};
        const uint64_t ts = static_cast<uint64_t>(g_get_real_time());
        std::string cardId = "excerpt-" + std::to_string(ts) + "-" + std::to_string(++s_excerptSeq);

        const auto [cardW, cardH] =
            FluidCore::CardLayoutEngine::computeExcerptCardDimensions(payload);
        const double safeW = (std::isnan(cardW) || cardW < 60.0) ? 240.0 : std::min(cardW, 2000.0);
        const double safeH = (std::isnan(cardH) || cardH < 40.0) ? 160.0 : std::min(cardH, 2000.0);
        FluidCore::Rectangle cardBounds{dropWorld.x, dropWorld.y, safeW, safeH};
        uint64_t timestamp = static_cast<uint64_t>(time);

        auto card = std::make_unique<FluidCore::ExcerptCardNode>(
            cardId, cardBounds, payload.sourceDocId, payload.sourcePageNo,
            payload.sourceNormalizedRect, payload.textSnippet, payload.isImageExcerpt,
            payload.color, timestamp);

        if (excerptAddedCb) {
            excerptAddedCb(*card);
        }

        auto* engine = dynamic_cast<FluidCore::FluidCoreEngine*>(&api);

        if (wsView && engine) {
            wsView->undoStack().pushAndExecute(std::make_unique<FluidCore::InsertNodeCommand>(
                engine->workspaceModel(), std::move(card)));
        } else {
            api.insertNode(std::move(card));
        }
        if (area && GTK_IS_WIDGET(area)) {
            gtk_widget_queue_draw(area);
        }
        gtk_drag_finish(context, TRUE, FALSE, time);
        return;
    }

    gtk_drag_finish(context, FALSE, FALSE, time);
}

} // namespace FluidCoreApp
