#pragma once

#include <blend2d/blend2d.h>

#include <filesystem>
#include <optional>
#include <string>

namespace curvy {

    class SketchDocument;

    // The small picture of the page a .curvy file carries in its meta, for the recent documents (docs/shell-plan.md S8 stage 2). Its longest
    // side is the largest the recent documents' hover preview shows, so a preview never scales one up.
    inline constexpr int kSnapshotSide = 256;

    // The first artboard and its artwork as the document's renderer draws them, the longest side `side` pixels (its background alone when there
    // is no renderer; a transparent one stays transparent). Empty when nothing is open. Cooks the graph, so it runs where the canvas paints, not on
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
        int version = 0;          // the format version (kCurvyFileVersion when current); 0 when the file does not say
        std::string appVersion;   // the version of the curvy that wrote it; empty when the file does not say
    };
    // Nothing when the file cannot be read or is not a curvy file.
    std::optional<CurvyFileInfo> readCurvyFileInfo(const std::string& path);

    // What storeSnapshotInFile did.
    enum class StoredSnapshot {
        Written,
        ReadOnly,       // the file cannot be written
        OtherVersion,   // not the current format version
        NotRoundTrip,   // a save of it would change more than the snapshot (the file was not written by this format's writer)
        Changed,        // the file changed on disk since it was read
        WriteFailed     // the temporary file could not be written or renamed over the file
    };
    // Adds the snapshot `png` (PNG bytes) to the meta of the .curvy file at `path`, changing nothing else in its text. `document` holds the
    // file loaded; `original` is the file's text and `written` its modified time from before that load. The file is written only when it is
    // writable, of the current version, still `original` and `written` on disk, and a save of `document` with the file's own appVersion
    // and saved time gives `original` back exactly. The new text goes to a temporary file beside it, which is renamed over it with the
    // file's modified time kept. Sets the document's snapshot to `png`.
    StoredSnapshot storeSnapshotInFile(SketchDocument& document, const std::string& path, const std::string& original,
                                       std::filesystem::file_time_type written, const std::string& png);

}
