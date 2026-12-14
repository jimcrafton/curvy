#pragma once

#include <blend2d/blend2d.h>

#include <optional>
#include <string>

namespace curvy {

    class SketchDocument;

    // The small picture of the page a .curvy file carries in its meta, for the recent documents (docs/shell-plan.md S8 stage 2). Its longest
    // side is the largest the recent documents' hover preview shows, so a preview never scales one up.
    inline constexpr int kSnapshotSide = 256;

    // The page and its artwork as the document's renderer draws them, the longest side `side` pixels (the page colour alone when there is no
    // renderer; a transparent page stays transparent). Empty when nothing is open. Cooks the graph, so it runs where the canvas paints, not on
    // the save worker.
    BLImage renderPageSnapshot(SketchDocument& document, int side = kSnapshotSide);
    // PNG bytes of `image`; empty when it is empty or cannot be encoded.
    std::string encodePng(const BLImage& image);
    // The picture in PNG bytes; empty when they are not a PNG.
    BLImage decodePng(const std::string& bytes);

    // What the recent documents show of a .curvy file, read from its meta alone: the rest of the file is not parsed.
    struct CurvyFileInfo {
        std::string saved;   // UTC, ISO 8601 ("2026-12-14T10:00:00Z"); empty when the file does not say
        BLImage snapshot;    // empty for a file saved before snapshots, or with a damaged one
    };
    // Nothing when the file cannot be read or is not a curvy file.
    std::optional<CurvyFileInfo> readCurvyFileInfo(const std::string& path);

}
