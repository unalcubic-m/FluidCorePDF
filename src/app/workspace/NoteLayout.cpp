#include "workspace/NoteLayout.h"

#include <algorithm>

namespace FluidCoreApp::NoteLayout {

namespace {

int wrapWidth(double width) {
    return pango_units_from_double(std::max(1.0, width - 2 * Padding));
}

// Shape at 1x, independent of the target's zoom and device scale. Using the
// transformed cairo_t for measurement could change line breaks during a zoom.
std::shared_ptr<PangoLayout> createLayout(const std::string& text, double width) {
    PangoContext* context = pango_font_map_create_context(pango_cairo_font_map_get_default());
    PangoLayout* layout = pango_layout_new(context);
    g_object_unref(context);

    PangoFontDescription* font = pango_font_description_new();
    pango_font_description_set_family(font, FontFamily);
    pango_font_description_set_absolute_size(font, FontSize * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);

    pango_layout_set_width(layout, wrapWidth(width));
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_spacing(layout, 2 * LinePadding * PANGO_SCALE);
    pango_layout_set_text(layout, text.c_str(), -1);
    return {layout, g_object_unref};
}

} // namespace

double height(const std::string& text, double width) {
    auto layout = createLayout(text, width);
    int pixels = 0;
    pango_layout_get_pixel_size(layout.get(), nullptr, &pixels);
    return std::max(MinHeight, pixels + 2 * (Padding + LinePadding));
}

void Cache::draw(cairo_t* cr, const std::string& id, const std::string& text, double width) {
    // Bound both the number of Pango contexts and the amount of source text
    // retained for shaping. Over-budget cards are still painted in full.
    constexpr std::size_t maxCards = 128;
    constexpr std::size_t maxTextBytes = 128 * 1024;
    const bool cache = text.size() <= maxTextBytes - m_frameBytes &&
                       (m_entries.size() < maxCards || m_entries.contains(id));
    Entry transient;
    auto& entry = cache ? m_entries[id] : transient;
    if (cache)
        m_frameBytes += text.size();

    PangoLayout* layout = entry.layout.get();
    if (!layout || pango_layout_get_width(layout) != wrapWidth(width) ||
        text != pango_layout_get_text(layout)) {
        entry.layout = createLayout(text, width);
    }
    entry.visible = true;
    cairo_move_to(cr, Padding, Padding + LinePadding);
    pango_cairo_show_layout(cr, entry.layout.get());
}

void Cache::endFrame() {
    m_frameBytes = 0;
    std::erase_if(m_entries, [](const auto& entry) { return !entry.second.visible; });
    for (auto& [id, entry] : m_entries)
        entry.visible = false;
}

} // namespace FluidCoreApp::NoteLayout
