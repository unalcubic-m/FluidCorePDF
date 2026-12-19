#include "workspace/NoteEditor.h"
#include "workspace/NoteLayout.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>

namespace {

using FluidCoreApp::NoteEditor;
namespace Layout = FluidCoreApp::NoteLayout;

void expect(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "Failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// Use the active keymap so GTK's regular GtkTextView bindings handle shortcuts
// just as they would for a hardware keyboard, without an external input tool.
void press(GtkWidget* view, guint key, guint modifiers = 0) {
    auto* display = gtk_widget_get_display(view);
    GdkKeymapKey* keys = nullptr;
    int count = 0;
    expect(gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(display), key, &keys,
                                              &count),
           "key available on the test display");
    auto* event = gdk_event_new(GDK_KEY_PRESS);
    gdk_event_set_device(event, gdk_seat_get_keyboard(gdk_display_get_default_seat(display)));
    event->key.window = GDK_WINDOW(g_object_ref(gtk_widget_get_window(view)));
    event->key.send_event = TRUE;
    event->key.keyval = key;
    event->key.hardware_keycode = keys[0].keycode;
    event->key.group = keys[0].group;
    event->key.state = modifiers;
    g_free(keys);
    const bool handled = gtk_widget_event(view, event);
    gdk_event_free(event);
    if (!handled) {
        std::cerr << "Unhandled key " << gdk_keyval_name(key) << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void checkGeometry(GtkWidget* overlay, GtkWidget* view, const NoteEditor& editor, double zoom) {
    gtk_test_widget_wait_for_draw(view);
    auto* frame = gtk_widget_get_ancestor(view, GTK_TYPE_SCROLLED_WINDOW);
    int x = 0, y = 0;
    expect(frame && gtk_widget_translate_coordinates(frame, overlay, 0, 0, &x, &y) && x == 32 &&
               y == 24,
           "editor starts at the canvas position in logical pixels");
    expect(gtk_widget_get_allocated_width(frame) == std::round(Layout::DefaultWidth * zoom),
           "editor width follows canvas zoom");
    expect(gtk_widget_get_allocated_height(frame) ==
               std::ceil(Layout::height(editor.text(), Layout::DefaultWidth) * zoom),
           "editor height follows the wrapped card");
    auto* vertical = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view));
    expect(gtk_adjustment_get_page_size(vertical) == gtk_widget_get_allocated_height(view),
           "scrollable page size tracks the allocated text view after reflow");
}

void testEditing(GtkWindow* window, GtkWidget* overlay) {
    std::optional<bool> committed;
    NoteEditor editor(overlay, "", {255, 246, 203, 255}, 1.0, Layout::DefaultWidth, {32, 24},
                      std::nullopt, [&](bool save) { committed = save; });
    auto* view = gtk_window_get_focus(window);
    expect(GTK_IS_TEXT_VIEW(view) && editor.contains(view), "new editor immediately takes focus");
    checkGeometry(overlay, view, editor, 1.0);

    auto* buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    auto* clipboard = gtk_widget_get_clipboard(view, GDK_SELECTION_CLIPBOARD);
    const std::string source = "ğ Ğ ü Ü ş Ş ı İ ö Ö ç Ç";
    const std::string explanation = "μ σ Δ ± ° × α β ≤ ≥ → N·cm MPa\n\nİmplant açısı ve yük";
    for (char letter : std::string("patches"))
        press(view, letter);
    expect(editor.text() == "patches", "tool letters insert ordinary text");
    press(view, GDK_KEY_a, GDK_CONTROL_MASK);
    gtk_clipboard_set_text(clipboard, source.c_str(), -1);
    press(view, GDK_KEY_v, GDK_CONTROL_MASK);
    press(view, GDK_KEY_Return);
    expect(!committed && editor.text() == source + "\n", "Enter inserts a newline");

    press(view, GDK_KEY_a, GDK_CONTROL_MASK);
    expect(gtk_text_buffer_get_has_selection(buffer), "Ctrl+A selects the note");
    gtk_clipboard_set_text(clipboard, explanation.c_str(), -1);
    press(view, GDK_KEY_v, GDK_CONTROL_MASK);
    expect(editor.text() == explanation, "paste replaces selection and preserves blank lines");
    checkGeometry(overlay, view, editor, 1.0);
    press(view, GDK_KEY_z, GDK_CONTROL_MASK);
    expect(editor.text() == source + "\n" && gtk_text_buffer_get_has_selection(buffer),
           "one undo restores the pre-paste text and selection");
    checkGeometry(overlay, view, editor, 1.0);
    press(view, GDK_KEY_Z, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    expect(editor.text() == explanation && !gtk_text_buffer_get_has_selection(buffer),
           "editor redo reapplies the replacement");
    checkGeometry(overlay, view, editor, 1.0);

    gtk_clipboard_set_text(clipboard, "placeholder", -1);
    press(view, GDK_KEY_a, GDK_CONTROL_MASK);
    press(view, GDK_KEY_c, GDK_CONTROL_MASK);
    auto* copied = gtk_clipboard_wait_for_text(clipboard);
    expect(copied && explanation == copied && editor.text() == explanation, "copy selection");
    g_free(copied);
    gtk_clipboard_set_text(clipboard, "placeholder", -1);
    press(view, GDK_KEY_x, GDK_CONTROL_MASK);
    expect(editor.text().empty(), "cut removes selected text");
    press(view, GDK_KEY_v, GDK_CONTROL_MASK);
    expect(editor.text() == explanation, "paste restores cut text");
    press(view, GDK_KEY_Home, GDK_CONTROL_MASK);
    press(view, GDK_KEY_Right, GDK_SHIFT_MASK);
    gtk_clipboard_set_text(clipboard, "Δ", -1);
    press(view, GDK_KEY_v, GDK_CONTROL_MASK);
    expect(editor.text() == "Δ" + explanation.substr(std::string("μ").size()),
           "shift selection replaces a whole Unicode character");
    press(view, GDK_KEY_Return, GDK_CONTROL_MASK);
    expect(committed == true, "Ctrl+Enter commits the draft");
}

void testReopen(GtkWindow* window, GtkWidget* overlay, double zoom) {
    const std::string original = "İmplant\n\n20 N·cm";
    std::optional<bool> committed;
    NoteEditor editor(overlay, original, {210, 228, 255, 255}, zoom, Layout::DefaultWidth,
                      {32, 24}, FluidCore::Point{Layout::Padding * zoom, Layout::Padding * zoom},
                      [&](bool save) { committed = save; });
    auto* view = gtk_window_get_focus(window);
    expect(GTK_IS_TEXT_VIEW(view), "reopened editor takes focus");
    checkGeometry(overlay, view, editor, zoom);
    press(view, GDK_KEY_z, GDK_CONTROL_MASK);
    expect(editor.text() == original, "an editing session starts with empty local history");
    auto* clipboard = gtk_widget_get_clipboard(view, GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(clipboard, "Δ ", -1);
    press(view, GDK_KEY_v, GDK_CONTROL_MASK);
    expect(editor.text() == "Δ " + original, "the click sets the insertion position");
    press(view, GDK_KEY_End, GDK_CONTROL_MASK);
    press(view, GDK_KEY_Left, GDK_CONTROL_MASK);
    press(view, GDK_KEY_Home);
    press(view, GDK_KEY_End, GDK_SHIFT_MASK);
    gtk_clipboard_set_text(clipboard, "30 N·cm", -1);
    press(view, GDK_KEY_v, GDK_CONTROL_MASK);
    expect(editor.text() == "Δ İmplant\n\n30 N·cm", "replace the last line from Home to End");
    press(view, GDK_KEY_Escape);
    expect(committed == false, "Escape discards the current draft");
}

} // namespace

int main(int argc, char** argv) {
    gtk_init(&argc, &argv);
    // Synthetic key events run back-to-back. Keep adjustment animations from
    // spanning multiple sessions while scrolled windows are being replaced.
    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, nullptr);
    auto* window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    auto* overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(window), overlay);
    gtk_container_add(GTK_CONTAINER(overlay), gtk_drawing_area_new());
    gtk_window_set_default_size(GTK_WINDOW(window), 760, 480);
    gtk_widget_show_all(window);
    while (gtk_events_pending())
        gtk_main_iteration();
    testEditing(GTK_WINDOW(window), overlay);
    for (double zoom : {0.5, 1.0, 1.25, 2.0}) {
        testReopen(GTK_WINDOW(window), overlay, zoom);
    }
    std::cout << "Passed NoteEditor tests at GDK scale " << gtk_widget_get_scale_factor(window)
              << '\n';
    gtk_widget_destroy(window);
}
