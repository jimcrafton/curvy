#pragma once

#include "curvy/io/fileformat.h"

namespace curvy {

    // SVG (docs/io-plan.md IO-4a; the writer is IO-4b). Reading fills a new document: Inkscape layers become layers and other <g> groups,
    // each element a shape object, every transform on the object it is written on; rect, circle, ellipse and line become live shapes,
    // the rest paths. Fill and stroke colours, the fill rule, stroke width, opacity, blend and visibility are kept; what curvy cannot
    // draw yet (gradients, patterns, dashes, caps and joins, markers, text, clip paths, masks, filters, images) is approximated or skipped
    // with one warning per kind. <title>, <desc> and the RDF <metadata> fill the document's metadata.
    // Writing (svgwriter.cpp) writes the active artboard, or a file per artboard, as drawn at a frame (PageCopy), with its bleed: layers and
    // groups as <g>, each shape a <path>, splats as a picture; the options are exportOptions(). In a document with several artboards the
    // shapes that do not reach the one written are left out.
    // @reflect ignore=true
    class SvgFormat : public FileFormat, public Importer, public Exporter {
    public:
        const FormatInfo& info() const override { return info_; }
        Importer* importer() override { return this; }
        Exporter* exporter() override { return this; }

        bool recognises(std::string_view head) const override;
        IoResult read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) override;

        std::vector<FormatOption> exportOptions() const override;
        IoResult write(const SketchDocument& document, const FormatOptions& options, std::string& out, TaskProgress& progress) override;
        std::vector<std::string> parts(const SketchDocument& document, const FormatOptions& options) const override;
        IoResult writeParts(const SketchDocument& document, const FormatOptions& options, std::vector<std::string>& out, TaskProgress& progress) override;

    private:
        FormatInfo info_{"svg", "SVG", {".svg"}};
    };

}
