#pragma once

// Importing a file of another format into a document that already exists: replacing its content (Open, Python's doc.import_file, curvyCli)
// or adding to it (Place, doc.place). Both read into a scratch document first, so a failed or cancelled read touches nothing
// (docs/io-plan.md section 3).

#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // What Place read from a file: its layers as SketchDocument::copyItems text, and the box of what they draw.
    // @reflect ignore=true
    struct ImportedDrawing {
        IoResult result;
        std::string items;
        bool drawn = false;           // false: nothing of it draws, so there is no box
        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
        bool hasMetadata = false;     // the file had a title, authors ...: Place leaves them out
    };

    // Reads `path` into `scratch` (new and empty, used by nothing else) and copies its layers. On any thread.
    ImportedDrawing readDrawing(const FormatRegistry& formats, const std::string& path, SketchDocument& scratch, const FormatOptions& options,
                                TaskProgress& progress, const std::string& formatId = std::string());
    // Pastes a drawing readDrawing read on top of the document's layers as one undo step, "Place <file name>", and returns the new layers,
    // bottom first (none when the file has none). The middle of what it draws goes to `centre` (document units); without it the
    // drawing keeps its place on the page. Throws std::runtime_error, changing nothing, when it cannot. On the document's thread.
    std::vector<NodeRef> placeDrawing(SketchDocument& document, const ImportedDrawing& drawing, const std::string& path,
                                      std::optional<BLPoint> centre = std::nullopt);
    // Replaces the document's content with the file's (SketchDocument::adoptImport): untitled, modified, named after the file, no undo
    // history. A failure leaves it as it was. On the document's thread; it returns when the file is read.
    IoResult importInto(const FormatRegistry& formats, const std::string& path, SketchDocument& document, const FormatOptions& options,
                        TaskProgress& progress, const std::string& formatId = std::string());

}
