#include "curvy/document/documentstats.h"

#include "curvy/document/sketchdocument.h"

#include <cstdio>


namespace curvy {

    DocumentStats DocumentStats::of(SketchDocument& document) {
        DocumentStats stats;
        const jitnodes::GeometryHandle artwork = document.artwork();
        if (artwork != nullptr) {
            stats.shapes = artwork->shapes().size();
            stats.primitives = artwork->primitiveCount();
            stats.points = artwork->pointCount();
            stats.artworkBytes = artwork->memoryBytes();
        }
        stats.lastCookMs = document.network().lastCookMillis();
        return stats;
    }

    std::string DocumentStats::millisText(double ms) {
        char text[32];
        if (ms >= 1000.0) {
            std::snprintf(text, sizeof(text), "%.2f s", ms / 1000.0);
        } else if (ms >= 10.0) {
            std::snprintf(text, sizeof(text), "%.0f ms", ms);
        } else {
            std::snprintf(text, sizeof(text), "%.1f ms", ms);
        }
        return text;
    }

    std::string DocumentStats::bytesText(std::size_t bytes) {
        char text[32];
        if (bytes >= std::size_t(1) << 30) {
            std::snprintf(text, sizeof(text), "%.2f GB", double(bytes) / double(std::size_t(1) << 30));
        } else if (bytes >= std::size_t(1) << 20) {
            std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / double(std::size_t(1) << 20));
        } else if (bytes >= std::size_t(1) << 10) {
            std::snprintf(text, sizeof(text), "%.0f KB", double(bytes) / 1024.0);
        } else {
            std::snprintf(text, sizeof(text), "%zu B", bytes);
        }
        return text;
    }

}
