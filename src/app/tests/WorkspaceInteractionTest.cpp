#include "workspace/WorkspaceInteraction.h"
#include "FluidCoreEngine.h"
#include "undo/UndoStack.h"
#include "workspace/CardStackNode.h"
#include "workspace/ExcerptCardNode.h"
#include "workspace/NoteLayout.h"

#include <cmath>
#include <cstring>
#include <iostream>

namespace {

using namespace FluidCore;
using namespace FluidCoreApp;

int check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << "\n";
        return 1;
    }
    return 0;
}

int testCoordinateTransforms() {
    int failed = 0;
    WorkspaceState state;
    state.viewport.originX = 100.0;
    state.viewport.originY = 200.0;
    state.viewport.zoom = 2.0;

    Point worldPt{150.0, 250.0};
    Point screenPt = state.viewport.worldToScreen(worldPt.x, worldPt.y);
    failed += check(screenPt.x == 100.0, "worldToScreen X is (150-100)*2 = 100");
    failed += check(screenPt.y == 100.0, "worldToScreen Y is (250-200)*2 = 100");

    Point roundTripWorld = state.viewport.screenToWorld(screenPt.x, screenPt.y);
    failed += check(roundTripWorld.x == 150.0, "screenToWorld roundtrip X matches");
    failed += check(roundTripWorld.y == 250.0, "screenToWorld roundtrip Y matches");

    return failed;
}

int testMinimapHitTestAndRect() {
    int failed = 0;
    WorkspaceState state;
    state.showMinimap = true;
    state.minimapWidth = 200.0;
    state.minimapHeight = 140.0;
    state.minimapMargin = 16.0;

    int viewW = 1000;
    int viewH = 800;

    Rectangle mm = WorkspaceInteraction::getMinimapRect(state, viewW, viewH);
    failed += check(mm.w == 200.0, "Minimap width is 200");
    failed += check(mm.h == 140.0, "Minimap height is 140");
    failed += check(mm.x == 1000.0 - 200.0 - 16.0, "Minimap right aligned with 16pt margin");
    failed += check(mm.y == 800.0 - 140.0 - 16.0, "Minimap bottom aligned with 16pt margin");

    failed += check(WorkspaceInteraction::minimapHitTest(state, mm.x + 10, mm.y + 10, viewW, viewH),
                    "Hit test inside minimap returns true");
    failed += check(!WorkspaceInteraction::minimapHitTest(state, 50, 50, viewW, viewH),
                    "Hit test outside minimap returns false");

    // Test spacebar peek visibility
    state.showMinimap = false;
    state.isSpacePeekingMinimap = false;
    failed +=
        check(!WorkspaceInteraction::minimapHitTest(state, mm.x + 10, mm.y + 10, viewW, viewH),
              "Hit test with minimap off and peek off returns false");

    state.isSpacePeekingMinimap = true;
    failed += check(WorkspaceInteraction::minimapHitTest(state, mm.x + 10, mm.y + 10, viewW, viewH),
                    "Hit test with spacebar peek on returns true");
    failed += check(!WorkspaceInteraction::minimapHitTest(state, 50, 50, viewW, viewH),
                    "Hit test outside minimap during spacebar peek returns false");

    return failed;
}

int testSpatialHitTesting() {
    int failed = 0;
    FluidCoreEngine engine("test_project");

    auto card = std::make_unique<ExcerptCardNode>("card-1", Rectangle{100.0, 100.0, 200.0, 100.0},
                                                  "doc-1", 0, Rectangle{0, 0, 1, 1}, "Snippet",
                                                  false, Color{255, 255, 0, 255}, 1000);
    engine.insertNode(std::move(card));

    const auto* hit = WorkspaceInteraction::hitTestNodeAtWorldPoint(engine, Point{150.0, 150.0});
    failed += check(hit != nullptr, "hitTestNodeAtWorldPoint finds node");
    if (hit) {
        failed += check(hit->id() == "card-1", "hit node id matches");
    }

    const auto* miss = WorkspaceInteraction::hitTestNodeAtWorldPoint(engine, Point{500.0, 500.0});
    failed += check(miss == nullptr, "hitTestNodeAtWorldPoint returns null for empty space");

    return failed;
}

const std::string noteText = "  ğ Ğ ü Ü ş Ş ı İ ö Ö ç Ç\n\nμ σ Δ ± ° × α β ≤ ≥ → N·cm MPa\n";

int testNoteInsertion() {
    int failed = 0;
    FluidCoreEngine engine("notes");
    UndoStack history;
    WorkspaceState state;
    state.selectedEdgeId = "old-selection";
    const Point origin{-100.0, 240.5};
    for (const std::string& bad : std::vector<std::string>{
             "", "  \t\r\n", "\u00a0\u2003", "\xff", std::string("a\0b", 3)}) {
        failed += check(!WorkspaceInteraction::insertNote(state, engine, origin, bad, &history),
                        "Empty, whitespace and invalid UTF-8 do not create notes");
    }
    failed += check(!history.canUndo() && !state.selectedNodeId && state.selectedEdgeId,
                    "Rejected text leaves selection and history unchanged");
    failed += check(WorkspaceInteraction::insertNote(state, engine, origin, noteText, &history),
                    "Pasted text creates a note");
    const auto id = state.selectedNodeId.value_or("");
    const auto* card = dynamic_cast<const ExcerptCardNode*>(engine.findNode(id));
    failed += check(card && card->isNote() && card->sourceDocId().empty() &&
                        card->textSnippet() == noteText && !state.selectedEdgeId,
                    "Note is selected, has no source and preserves exact UTF-8 and whitespace");
    failed += check(card && card->bounds().w == NoteLayout::DefaultWidth &&
                        card->bounds().h == NoteLayout::height(noteText, NoteLayout::DefaultWidth) &&
                        WorkspaceInteraction::hitTestNodeAtWorldPoint(engine, origin) == card,
                    "Inserted note is indexed at the requested position with wrapped bounds");
    failed += check(history.undo() && !engine.findNode(id) && history.redo() &&
                        engine.findNode(id),
                    "One canvas undo and redo preserves pasted note identity");
    failed += check(WorkspaceInteraction::insertNote(state, engine, origin, noteText, &history) &&
                        state.selectedNodeId != id,
                    "Pasting twice creates distinct cards");
    const auto visible = engine.queryVisibleNodes({-150, 180, 600, 600});
    failed += check(visible.size() == 2 &&
                        WorkspaceInteraction::hitTestNodeAtWorldPoint(engine, origin) == visible.back(),
                    "A click targets the last painted overlapping note");
    auto* original = dynamic_cast<ExcerptCardNode*>(engine.findNode(id));
    original->setColor({222, 245, 227, 255});
    engine.setNodeBounds(id, {origin.x, origin.y, 220, NoteLayout::height(noteText, 220)});
    engine.createInkLink(id, *state.selectedNodeId, {30, 144, 255, 255});
    failed += check(WorkspaceInteraction::insertNote(state, engine, {0, 0}, noteText, &history,
                                                     original),
                    "Duplicate a styled note");
    const auto* duplicate =
        dynamic_cast<const ExcerptCardNode*>(engine.findNode(*state.selectedNodeId));
    failed += check(duplicate && duplicate->id() != id && duplicate->textSnippet() == noteText &&
                        duplicate->color().r == 222 && duplicate->bounds().w == 220 &&
                        engine.getConnectedEdges(duplicate->id()).empty() && history.undo() &&
                        engine.getConnectedEdges(id).size() == 1,
                    "Duplicates preserve styling and width without copying links");
    return failed;
}

// Only run with --clipboard on an isolated display (xvfb-run).
int testClipboard() {
    gtk_init(nullptr, nullptr);
    int failed = 0;
    FluidCoreEngine engine("clipboard");
    WorkspaceState state;
    state.viewport = {100, -25, 0.5};
    auto* window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    auto* area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, 400, 300);
    gtk_container_add(GTK_CONTAINER(window), area);
    gtk_widget_show_all(window);
    auto* display = gtk_widget_get_display(area);
    auto* pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(display));
    int left, top;
    gdk_window_get_origin(gtk_widget_get_window(area), &left, &top);
    auto pointAt = [&](int x, int y) {
        gdk_device_warp(pointer, gtk_widget_get_screen(area), left + x, top + y);
        gdk_display_sync(display);
    };
    auto* clipboard = gtk_widget_get_clipboard(area, GDK_SELECTION_CLIPBOARD);
    auto send = +[](GtkClipboard*, GtkSelectionData* data, guint info, gpointer toHide) {
        if (toHide)
            gtk_widget_hide(GTK_WIDGET(toHide));
        const char* bytes = info == 0 ? "<p>Ignore HTML</p>" : noteText.c_str();
        if (info == 2)
            bytes = "  \n\n";
        gtk_selection_data_set(data, gtk_selection_data_get_target(data), 8,
                               reinterpret_cast<const guchar*>(bytes), std::strlen(bytes));
    };
    GtkTargetEntry targets[] = {{const_cast<char*>("text/html"), 0, 0},
                                {const_cast<char*>("UTF8_STRING"), 0, 1}};
    for (const char* mime : {"UTF8_STRING", "text/plain", "text/plain;charset=UTF-8",
                             "text/plain;charset=utf-8"}) {
        targets[1].target = const_cast<char*>(mime);
        gtk_clipboard_set_with_data(clipboard, targets, 2, send, nullptr, nullptr);
        failed += check(WorkspaceInteraction::clipboardText(clipboard) == noteText, mime);
    }
    GtkTargetEntry alternatives[] = {{const_cast<char*>("UTF8_STRING"), 0, 2},
                                     {const_cast<char*>("text/plain"), 0, 1}};
    gtk_clipboard_set_with_data(clipboard, alternatives, 2, send, nullptr, nullptr);
    failed += check(WorkspaceInteraction::clipboardText(clipboard) == "  \n\n",
                    "Whitespace-only paste is valid in the editor");
    failed += check(WorkspaceInteraction::clipboardText(clipboard, true) == noteText,
                    "Canvas paste prefers the first usable plain format over whitespace");
    gtk_clipboard_set_with_data(clipboard, targets, 2, send, nullptr, nullptr);
    pointAt(420, 30);
    failed += check(WorkspaceInteraction::pasteText(state, engine, area),
                    "Canvas paste also works with the pointer outside the canvas");
    const auto centered = engine.getNodeBounds(state.selectedNodeId.value_or(""));
    const auto center = state.viewport.screenToWorld(200, 150);
    failed += check(centered.x + centered.w / 2 == center.x &&
                        centered.y + NoteLayout::MinHeight / 2 == center.y,
                    "Off-canvas paste centers the start of the note in the viewport");
    pointAt(50, 100);
    failed += check(WorkspaceInteraction::pasteText(state, engine, area),
                    "Canvas paste consumes mixed HTML and text clipboard");
    const auto id = state.selectedNodeId.value_or("");
    const auto* note = dynamic_cast<const ExcerptCardNode*>(engine.findNode(id));
    failed += check(note && note->isNote() && note->textSnippet() == noteText,
                    "Only plain text is inserted into the card");
    failed += check(note && note->bounds().x == 200 && note->bounds().y == 175,
                    "Pointer position is transformed through pan and zoom");
    gtk_clipboard_set_with_data(clipboard, targets, 1, send, nullptr, nullptr);
    failed += check(!WorkspaceInteraction::pasteText(state, engine, area),
                    "HTML alone does not create notes");
    gtk_clipboard_set_text(clipboard, " \t\n", -1);
    failed += check(!WorkspaceInteraction::pasteText(state, engine, area),
                    "Whitespace leaves image fallback available");
    auto* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 2, 2);
    gdk_pixbuf_fill(pixbuf, 0x0000ffff);
    gtk_clipboard_set_image(clipboard, pixbuf);
    g_object_unref(pixbuf);
    failed += check(!WorkspaceInteraction::pasteText(state, engine, area) &&
                        gtk_clipboard_wait_is_image_available(clipboard) &&
                        state.selectedNodeId == id,
                    "Image-only clipboard remains available to the image paste handler");
    gtk_clipboard_set_with_data(clipboard, targets, 2, send, nullptr, area);
    failed += check(WorkspaceInteraction::pasteText(state, engine, area) &&
                        !gtk_widget_get_mapped(area) && state.selectedNodeId == id,
                    "A canvas hidden while waiting for clipboard data cancels the paste");
    gtk_clipboard_clear(clipboard);
    gtk_widget_destroy(window);
    return failed;
}

int testAssetImageHelpers() {
    int failed = 0;

    // Test asset directory resolution
    std::string bundlePath = "C:/Projects/MyProject.ltproj";
    std::string assetsDir = WorkspaceInteraction::getAssetsImagesDirectory(bundlePath);
    failed += check(assetsDir.find("assets") != std::string::npos &&
                        assetsDir.find("images") != std::string::npos,
                    "Bundle assets/images directory path contains assets/images");

    std::string tempAssetsDir = WorkspaceInteraction::getAssetsImagesDirectory("");
    failed += check(tempAssetsDir.find("session_assets") != std::string::npos,
                    "Session temp assets directory path contains session_assets");

    // Test unique filename allocation
    std::string name1 =
        WorkspaceInteraction::allocateUniqueImageFilename(tempAssetsDir, "screenshot");
    std::string name2 =
        WorkspaceInteraction::allocateUniqueImageFilename(tempAssetsDir, "screenshot");
    failed += check(name1 != name2, "Consecutive allocated image filenames are unique");
    failed += check(name1.rfind(".png") == name1.length() - 4, "Allocated filename ends with .png");
    failed += check(name1.find("screenshot_") == 0, "Allocated filename starts with prefix");

    return failed;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--clipboard")
        return testClipboard();
    int failed = 0;
    failed += testCoordinateTransforms();
    failed += testMinimapHitTestAndRect();
    failed += testSpatialHitTesting();
    failed += testNoteInsertion();
    failed += testAssetImageHelpers();

    if (failed == 0) {
        std::cout << "All WorkspaceInteraction tests passed!\n";
    }
    return failed;
}
