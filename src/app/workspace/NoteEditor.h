#pragma once

#include "FluidCoreAPI.h"

#include <deque>
#include <functional>
#include <gtk/gtk.h>
#include <optional>
#include <string>

namespace FluidCoreApp {

// One short-lived editing session. GTK handles IME, selection, navigation and
// clipboard ownership. Only the completed draft enters the workspace history.
class NoteEditor {
  public:
    NoteEditor(GtkWidget* overlay, const std::string& text, FluidCore::Color color, double zoom,
               double width, FluidCore::Point position, std::optional<FluidCore::Point> caret,
               std::function<void(bool)> finish);
    ~NoteEditor();
    NoteEditor(const NoteEditor&) = delete;
    NoteEditor& operator=(const NoteEditor&) = delete;

    std::string text() const;
    bool contains(GtkWidget* widget) const;

  private:
    struct Snapshot {
        std::string text;
        int cursor;
        int anchor;
    };
    Snapshot snapshot() const;
    void restore(bool redo);
    void paste();
    void resize();
    gboolean keyPress(GdkEventKey* event);

    GtkWidget* m_overlay;
    GtkWidget* m_frame;
    GtkTextView* m_view;
    GtkTextBuffer* m_buffer;
    std::function<void(bool)> m_finish;
    std::optional<FluidCore::Point> m_caret;
    GdkRectangle m_rect{};
    double m_zoom;
    double m_width;
    std::deque<Snapshot> m_undo;
    std::deque<Snapshot> m_redo;
    std::optional<Snapshot> m_before;
    size_t m_historyBytes = 0;
};

} // namespace FluidCoreApp
