#include "services/PdfDocumentService.h"
#include "services/TextSelectionService.h"

#include <cairo-pdf.h>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Assertion failed: " << message << '\n';
        std::abort();
    }
}

FluidCoreApp::PopplerDocumentPtr makePaper() {
    std::string pdf;
    auto append = [](void* data, const unsigned char* bytes, unsigned length) {
        static_cast<std::string*>(data)->append(reinterpret_cast<const char*>(bytes), length);
        return CAIRO_STATUS_SUCCESS;
    };
    auto* surface = cairo_pdf_surface_create_for_stream(append, &pdf, 320, 200);
    auto* cr = cairo_create(surface);
    for (const char* caption : {"Implant geometry", "Stress in MPa"}) {
        cairo_move_to(cr, 30, 60);
        cairo_set_font_size(cr, 16);
        cairo_show_text(cr, caption);
        cairo_show_page(cr);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    auto* bytes = g_bytes_new(pdf.data(), pdf.size());
    FluidCoreApp::PopplerDocumentPtr doc(poppler_document_new_from_bytes(bytes, nullptr, nullptr));
    g_bytes_unref(bytes);
    return doc;
}

} // namespace

int main() {
    auto doc = makePaper();
    expect(doc != nullptr, "load synthetic paper");
    // DocumentPane keeps geometry only. A page handle must never live in the layout.
    std::vector<FluidCoreApp::DocumentPane::PageLayout> pages{
        {nullptr, 0, 320, 200}, {nullptr, 224, 320, 200}};
    FluidCoreApp::TextSelectionService selection;
    FluidCore::MultiPageSelectionState state;
    selection.updateLiveDrag(doc.get(), pages, 0, {20, 35}, 0, {240, 75}, state);
    expect(state.pages.size() == 1 && !state.pages[0].lineRects.empty(),
           "drag highlights glyphs on a page without a retained handle");
    selection.finalizeSelection(doc.get(), state);
    expect(state.fullText == "Implant geometry", "excerpt gets the extracted PDF text");

    selection.updateLiveDrag(doc.get(), pages, 0, {20, 35}, 1, {240, 75}, state);
    selection.finalizeSelection(doc.get(), state);
    expect(state.fullText == "Implant geometry\n\nStress in MPa", "reading order across pages");

    gpointer weakDoc = doc.get();
    g_object_add_weak_pointer(G_OBJECT(weakDoc), &weakDoc);
    doc.reset();
    expect(!weakDoc, "glyph cache holds no PDF references");
}
