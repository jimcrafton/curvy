#pragma once

#include "curvy/io/fileformat.h"

namespace curvy {

    // PDF, and the Illustrator files that are PDFs inside (docs/io-plan.md IO-5; reading only). Each page becomes a layer "Page 1",
    // "Page 2" ... all at the same place, the first one shown and the others hidden; the document's page is the first page's size.
    // Paths, rectangles and text (as the outlines of the fonts the file embeds, a shape for each run) become path objects in points,
    // transparency groups with an opacity or a blend mode become groups. What curvy cannot draw yet (gradients, patterns, dashes, caps
    // and joins, clip paths, soft masks, images, fonts the file does not embed) is approximated or left out with one warning per kind.
    // The document information fills the metadata.
    // @reflect ignore=true
    class PdfFormat : public FileFormat, public Importer {
    public:
        const FormatInfo& info() const override { return info_; }
        Importer* importer() override { return this; }

        bool recognises(std::string_view head) const override;
        std::vector<FormatOption> importOptions() const override;
        IoResult read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) override;

    private:
        FormatInfo info_{"pdf", "PDF / Illustrator", {".pdf", ".ai"}};
    };

}
