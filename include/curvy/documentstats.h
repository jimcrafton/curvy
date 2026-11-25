#pragma once

#include <cstddef>
#include <string>

namespace curvy {

    class SketchDocument;

    // What the document holds right now, for debugging: counts over the cooked artwork and the memory it and the app use. Plain data, so a script
    // or a test can read the same figures the Document panel shows.
    // @reflect ignore=true
    struct DocumentStats {
        std::size_t shapes = 0;
        std::size_t primitives = 0;
        std::size_t points = 0;
        std::size_t artworkBytes = 0;   // the artwork geometry's attribute columns, primitives and string tables
        std::size_t processBytes = 0;   // the app's working set; 0 where the system cannot say
        double lastCookMs = 0.0;        // wall time of the latest cook pass that had work to do (Network::lastCookMillis)
        double totalCookMs = 0.0;       // all such passes since the document was made

        // Cooks the artwork if needed; all zero for a document with none (or one that does not cook).
        static DocumentStats of(SketchDocument& document);
        // "1.4 MB", "812 KB", "96 B".
        static std::string bytesText(std::size_t bytes);
        // "0.4 ms", "35 ms", "2.31 s".
        static std::string millisText(double ms);
    };

}
