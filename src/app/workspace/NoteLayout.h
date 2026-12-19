#pragma once

#include <memory>
#include <pango/pangocairo.h>
#include <string>
#include <unordered_map>

namespace FluidCoreApp::NoteLayout {

// World units, shared by the canvas and the GtkTextView overlay.
inline constexpr int DefaultWidth = 320;
inline constexpr int MinHeight = 72;
inline constexpr int Padding = 14;
inline constexpr int LinePadding = 1;
inline constexpr int FontSize = 16;
inline constexpr char FontFamily[] = "Sans";

double height(const std::string& text, double width);

// Retain the shape of visible notes across pans and zooms. No raster tiles or
// borrowed node pointers, and no note contents retained beyond the workspace.
class Cache {
  public:
    // Draw in the current color, with the origin at the card's top left.
    void draw(cairo_t* cr, const std::string& id, const std::string& text, double width);
    void endFrame();

  private:
    struct Entry {
        std::shared_ptr<PangoLayout> layout;
        bool visible = false;
    };
    std::unordered_map<std::string, Entry> m_entries;
    std::size_t m_frameBytes = 0;
};

} // namespace FluidCoreApp::NoteLayout
