#include "workspace/NoteLayout.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

namespace Layout = FluidCoreApp::NoteLayout;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Assertion failed: " << message << '\n';
        std::abort();
    }
}

void checkPaintBounds(Layout::Cache& cache, const std::string& text, double width, double zoom,
                      double deviceScale = 1.0) {
    cairo_surface_t* surface = cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, nullptr);
    cairo_surface_set_device_scale(surface, deviceScale, deviceScale);
    cairo_t* cr = cairo_create(surface);
    cairo_scale(cr, zoom, zoom);
    cache.draw(cr, "note", text, width);
    cache.endFrame();
    expect(cairo_status(cr) == CAIRO_STATUS_SUCCESS, "draw succeeds");
    double x, y, w, h;
    cairo_recording_surface_ink_extents(surface, &x, &y, &w, &h);
    const double height = Layout::height(text, width);
    const double scale = zoom * deviceScale;
    expect(x > 0 && y > 0 && w > 0, "text is painted inside the card");
    expect(x + w <= width * scale, "wrapped lines stay within card width");
    expect(y + h <= height * scale, "no clipping at the bottom");
    expect(y + h >= (height - Layout::Padding - Layout::FontSize) * scale,
           "last paragraph is painted at the measured height");
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

} // namespace

int main() {
    constexpr double width = Layout::DefaultWidth;
    expect(Layout::height("", width) == Layout::MinHeight, "empty draft has a usable size");

    const std::string text = "ğ Ğ ü Ü ş Ş ı İ ö Ö ç Ç\nμ σ Δ ± ° × α β ≤ ≥ → N·cm MPa\nİmplant";
    expect(Layout::height(text + "\n\n", width) > Layout::height(text + "\n", width),
           "trailing blank lines have height");

    std::string longNote;
    for (int i = 0; i < 20; ++i)
        longNote += text + "\n\n";
    longNote += std::string(200, 'M');
    expect(Layout::height(longNote, 180) > Layout::height(longNote, width),
           "narrowing reflows text");
    expect(Layout::height(longNote, width) > 1000, "long notes grow beyond excerpt height cap");
    Layout::Cache cache;
    for (double zoom : {0.5, 1.0, 1.25, 2.0})
        checkPaintBounds(cache, longNote, 180, zoom);
    checkPaintBounds(cache, longNote, 180, 0.75, 2.0);
    checkPaintBounds(cache, longNote, width, 1.0);
    checkPaintBounds(cache, text, width, 1.0);
}
