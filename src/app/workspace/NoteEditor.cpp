#include "workspace/NoteEditor.h"

#include "workspace/NoteLayout.h"
#include "workspace/WorkspaceInteraction.h"

#include <algorithm>
#include <cmath>

namespace FluidCoreApp {

NoteEditor::NoteEditor(GtkWidget* overlay, const std::string& initial, FluidCore::Color color,
                       double zoom, double width, FluidCore::Point position,
                       std::optional<FluidCore::Point> caret, std::function<void(bool)> finish)
    : m_overlay(overlay), m_frame(gtk_scrolled_window_new(nullptr, nullptr)),
      m_view(GTK_TEXT_VIEW(gtk_text_view_new())), m_buffer(gtk_text_view_get_buffer(m_view)),
      m_finish(std::move(finish)), m_caret(caret), m_zoom(zoom), m_width(width) {
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(m_frame), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_text_view_set_wrap_mode(m_view, GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab(m_view, TRUE);
    atk_object_set_name(gtk_widget_get_accessible(GTK_WIDGET(m_view)), "Personal note");
    gtk_text_buffer_set_text(m_buffer, initial.c_str(), -1);
    const int padding = std::max(0, int(std::round(NoteLayout::Padding * zoom)) - 2);
    const int line = std::round(NoteLayout::LinePadding * zoom);
    gtk_text_view_set_left_margin(m_view, padding);
    gtk_text_view_set_right_margin(m_view, padding);
    gtk_text_view_set_top_margin(m_view, padding);
    gtk_text_view_set_bottom_margin(m_view, padding);
    gtk_text_view_set_pixels_above_lines(m_view, line);
    gtk_text_view_set_pixels_below_lines(m_view, line);
    gtk_text_view_set_pixels_inside_wrap(m_view, 2 * line);

    // CSS lengths and GDK allocations are both logical pixels. GTK accounts for
    // the display scale factor independently of the canvas camera.
    auto* css = gtk_css_provider_new();
    gchar size[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_dtostr(size, sizeof(size), NoteLayout::FontSize * zoom);
    auto* rule = g_strdup_printf(
        "scrolledwindow { border: 2px solid #2563eb; border-radius: 7px; }"
        "textview, textview text { background-color: rgb(%d,%d,%d); color: #202b3c;"
        " caret-color: #162136; font: %spx %s; padding: 0; }"
        "textview text selection { color: white; background-color: #2459ad; }",
        color.r, color.g, color.b, size, NoteLayout::FontFamily);
    gtk_css_provider_load_from_data(css, rule, -1, nullptr);
    g_free(rule);
    for (GtkWidget* widget : {m_frame, GTK_WIDGET(m_view)}) {
        gtk_style_context_add_provider(gtk_widget_get_style_context(widget), GTK_STYLE_PROVIDER(css),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
    g_object_unref(css);

    m_rect.x = std::round(position.x);
    m_rect.y = std::round(position.y);
    m_rect.width = std::round(width * zoom);
    g_signal_connect(overlay, "get-child-position",
                     G_CALLBACK(+[](GtkOverlay* parent, GtkWidget* child, GdkRectangle* rect,
                                     gpointer data) -> gboolean {
                         auto& editor = *static_cast<NoteEditor*>(data);
                         if (child != editor.m_frame)
                             return FALSE;
                         const int w = gtk_widget_get_allocated_width(GTK_WIDGET(parent));
                         const int h = gtk_widget_get_allocated_height(GTK_WIDGET(parent));
                         *rect = editor.m_rect;
                         rect->x = std::clamp(rect->x, 0, std::max(0, w - rect->width));
                         rect->y = std::clamp(rect->y, 0, std::max(0, h - rect->height));
                         rect->width = std::min(rect->width, w);
                         rect->height = std::min(rect->height, h);
                         return TRUE;
                     }), this);
    g_signal_connect(m_view, "size-allocate",
                     G_CALLBACK(+[](GtkWidget*, GtkAllocation*, gpointer data) {
                         auto& editor = *static_cast<NoteEditor*>(data);
                         if (!editor.m_caret)
                             return;
                         auto pt = *editor.m_caret;
                         editor.m_caret.reset();
                         GtkTextIter iter;
                         gtk_text_view_get_iter_at_location(editor.m_view, &iter, pt.x - 2, pt.y - 2);
                         gtk_text_buffer_place_cursor(editor.m_buffer, &iter);
                         gtk_text_view_scroll_mark_onscreen(
                             editor.m_view, gtk_text_buffer_get_insert(editor.m_buffer));
                     }), this);

    // GTK 3 has no GtkTextBuffer undo API. Group replacements (including a
    // selection deleted by paste) using GTK's own logical user action signals.
    g_signal_connect(m_buffer, "begin-user-action",
                     G_CALLBACK(+[](GtkTextBuffer*, gpointer data) {
                         auto& editor = *static_cast<NoteEditor*>(data);
                         editor.m_before = editor.snapshot();
                     }), this);
    g_signal_connect(m_buffer, "end-user-action",
                     G_CALLBACK(+[](GtkTextBuffer*, gpointer data) {
                         auto& editor = *static_cast<NoteEditor*>(data);
                         if (editor.m_before && editor.m_before->text != editor.text()) {
                             editor.m_redo.clear();
                             editor.m_historyBytes += editor.m_before->text.size();
                             editor.m_undo.push_back(std::move(*editor.m_before));
                             while (editor.m_undo.size() > 100 ||
                                    (editor.m_historyBytes > 8 * 1024 * 1024 &&
                                     editor.m_undo.size() > 1)) {
                                 editor.m_historyBytes -= editor.m_undo.front().text.size();
                                 editor.m_undo.pop_front();
                             }
                         }
                         editor.m_before.reset();
                     }), this);
    g_signal_connect(m_buffer, "changed", G_CALLBACK(+[](GtkTextBuffer*, gpointer data) {
                         static_cast<NoteEditor*>(data)->resize();
                     }), this);
    g_signal_connect(m_view, "key-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventKey* event, gpointer data) -> gboolean {
                         return static_cast<NoteEditor*>(data)->keyPress(event);
                     }), this);
    g_signal_connect(m_view, "paste-clipboard", G_CALLBACK(+[](GtkTextView* view, gpointer data) {
                         g_signal_stop_emission_by_name(view, "paste-clipboard");
                         static_cast<NoteEditor*>(data)->paste();
                     }), this);

    gtk_container_add(GTK_CONTAINER(m_frame), GTK_WIDGET(m_view));
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), m_frame);
    resize();
    gtk_widget_show_all(m_frame);
    gtk_widget_grab_focus(GTK_WIDGET(m_view));
}

NoteEditor::~NoteEditor() {
    g_signal_handlers_disconnect_by_data(m_overlay, this);
    g_signal_handlers_disconnect_by_data(m_buffer, this);
    g_signal_handlers_disconnect_by_data(m_view, this);
    gtk_widget_destroy(m_frame);
}

bool NoteEditor::contains(GtkWidget* widget) const {
    return widget && (widget == m_frame || gtk_widget_is_ancestor(widget, m_frame));
}

std::string NoteEditor::text() const {
    GtkTextIter begin, end;
    gtk_text_buffer_get_bounds(m_buffer, &begin, &end);
    auto* raw = gtk_text_buffer_get_text(m_buffer, &begin, &end, TRUE);
    std::string result(raw);
    g_free(raw);
    return result;
}

void NoteEditor::resize() {
    // A scrollable draft need only be measured up to the viewport. Avoid
    // reshaping an entire long article on every keystroke. The committed
    // card is always measured in full.
    const int limit = gtk_widget_get_allocated_height(m_overlay);
    const auto body = text();
    double measured = 0;
    if (body.size() > 4096) {
        auto* end = g_utf8_find_prev_char(body.data(), body.data() + 4097);
        measured = NoteLayout::height(body.substr(0, end - body.data()), m_width) * m_zoom;
    }
    if (measured < limit || !measured)
        measured = NoteLayout::height(body, m_width) * m_zoom;
    const int height = std::ceil(measured);
    if (height != m_rect.height) {
        m_rect.height = height;
        gtk_widget_queue_resize(m_frame);
    }
}

NoteEditor::Snapshot NoteEditor::snapshot() const {
    GtkTextIter cursor, anchor;
    gtk_text_buffer_get_iter_at_mark(m_buffer, &cursor, gtk_text_buffer_get_insert(m_buffer));
    gtk_text_buffer_get_iter_at_mark(m_buffer, &anchor, gtk_text_buffer_get_selection_bound(m_buffer));
    return {text(), gtk_text_iter_get_offset(&cursor), gtk_text_iter_get_offset(&anchor)};
}

void NoteEditor::restore(bool redo) {
    auto& from = redo ? m_redo : m_undo;
    auto& to = redo ? m_undo : m_redo;
    if (from.empty())
        return;
    to.push_back(snapshot());
    auto previous = std::move(from.back());
    from.pop_back();
    if (redo)
        m_historyBytes += to.back().text.size();
    else
        m_historyBytes -= previous.text.size();
    gtk_text_buffer_set_text(m_buffer, previous.text.c_str(), -1);
    GtkTextIter cursor, anchor;
    gtk_text_buffer_get_iter_at_offset(m_buffer, &cursor, previous.cursor);
    gtk_text_buffer_get_iter_at_offset(m_buffer, &anchor, previous.anchor);
    gtk_text_buffer_select_range(m_buffer, &cursor, &anchor);
    if (m_rect.height > gtk_widget_get_allocated_height(m_overlay))
        gtk_text_view_scroll_mark_onscreen(m_view, gtk_text_buffer_get_insert(m_buffer));
}

void NoteEditor::paste() {
    // Clipboard requests may spin a nested GTK loop. Esc or a click can end
    // the session before another application supplies its selection.
    GtkWidget* view = GTK_WIDGET(g_object_ref(m_view));
    auto* clipboard = gtk_widget_get_clipboard(view, GDK_SELECTION_CLIPBOARD);
    auto text = WorkspaceInteraction::clipboardText(clipboard);
    const bool closed = gtk_widget_get_parent(view) == nullptr;
    g_object_unref(view);
    if (closed || text.empty())
        return;
    gtk_text_buffer_begin_user_action(m_buffer);
    gtk_text_buffer_delete_selection(m_buffer, TRUE, TRUE);
    gtk_text_buffer_insert_at_cursor(m_buffer, text.c_str(), -1);
    gtk_text_buffer_end_user_action(m_buffer);
    if (m_rect.height > gtk_widget_get_allocated_height(m_overlay))
        gtk_text_view_scroll_mark_onscreen(m_view, gtk_text_buffer_get_insert(m_buffer));
}

gboolean NoteEditor::keyPress(GdkEventKey* event) {
    const auto key = gdk_keyval_to_lower(event->keyval);
    const bool ctrl = event->state & GDK_CONTROL_MASK;
    if (key == GDK_KEY_Escape || (ctrl && (key == GDK_KEY_Return || key == GDK_KEY_KP_Enter))) {
        auto finish = m_finish; // The callback tears down this session.
        finish(key != GDK_KEY_Escape);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_z || key == GDK_KEY_y)) {
        restore(key == GDK_KEY_y || (event->state & GDK_SHIFT_MASK));
        return TRUE;
    }
    return FALSE;
}

} // namespace FluidCoreApp
