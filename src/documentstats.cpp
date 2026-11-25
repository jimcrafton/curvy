#include "curvy/documentstats.h"

#include "curvy/sketchdocument.h"

#include <cstdio>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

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
        stats.totalCookMs = document.network().totalCookMillis();
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS counters = {};
        counters.cb = sizeof(counters);
        if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
            stats.processBytes = std::size_t(counters.WorkingSetSize);
        }
#endif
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
