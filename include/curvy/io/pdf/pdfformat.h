#pragma once

#include "curvy/io/fileformat.h"

namespace curvy {

    // PDF, and the Illustrator files that are PDFs inside (docs/io-plan.md IO-5). Reading: each page read becomes a layer "Page N", N
    // its number in the file, on an artboard "Page N" of the page's size, side by side with a gap of 40 points.
    // Images become Image objects (pdfimage.h). Paths, rectangles and text (as the outlines of the fonts the file embeds, a shape for each run) become path objects in points,
    // transparency groups with an opacity or a blend mode become groups. What curvy cannot draw yet (gradients, patterns, dashes, caps
    // and joins, clip paths, soft masks on shapes, fonts the file does not embed) is approximated or left out with one warning per kind.
    // The document information fills the metadata.
    // Writing (pdfwriter.cpp, IO-6) writes PDF 1.4, a page per artboard as drawn at a frame (PageCopy), its bleed around it (the trim box is
    // the artboard): each shape a path in RGB, each object with an opacity or blend a transparency group, splats as a picture; the options
    // are exportOptions(). Only `.pdf` is written.
    // @reflect ignore=true
    class PdfFormat : public FileFormat, public Importer, public Exporter {
    public:
        const FormatInfo& info() const override { return info_; }
        Importer* importer() override { return this; }
        Exporter* exporter() override { return this; }

        bool recognises(std::string_view head) const override;
        std::vector<FormatOption> importOptions() const override;
        std::size_t pageCount(std::string_view data, TaskProgress& progress) const override;
        IoResult read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) override;

        std::vector<FormatOption> exportOptions() const override;
        IoResult write(const SketchDocument& document, const FormatOptions& options, std::string& out, TaskProgress& progress) override;

    private:
        FormatInfo info_{"pdf", "PDF / Illustrator", {".pdf", ".ai"}, {".pdf"}};
    };

}
