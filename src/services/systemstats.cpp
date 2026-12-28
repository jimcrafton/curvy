#include "curvy/services/systemstats.h"

#include "curvy/document/documentstats.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/services/taskcenter.h"

#include <newui/system.h>

#include <patchlevel.h>

// Written on every build by cmake/curvyBuildInfo.cmake, and only when a commit changed, so only this file rebuilds then.
#include "curvyBuildInfo.h"

namespace curvy {

    namespace {
        std::string grouped(std::size_t n) {
            std::string digits = std::to_string(n);
            for (int i = int(digits.size()) - 3; i > 0; i -= 3) {
                digits.insert(std::size_t(i), ",");
            }
            return digits;
        }

        std::string orUnknown(const std::string& text) {
            return text.empty() ? std::string("?") : text;
        }
    }

    BuildVersions buildVersions() {
        BuildVersions versions;
        versions.curvy = CURVY_VERSION;
        versions.curvyCommit = CURVY_COMMIT;
        versions.newuiCommit = CURVY_NEWUI_COMMIT;
        versions.jitnodesCommit = CURVY_JITNODES_COMMIT;
        versions.configuration = CURVY_BUILD_CONFIG;
        versions.python = PY_VERSION;
        return versions;
    }

    SystemStats systemStats(SketchDocument* document, const TaskCenter* tasks, double canvasPaintMs) {
        SystemStats stats;
        stats.versions = buildVersions();
        stats.processBytes = newui::processMemoryBytes();
        stats.threads = newui::processThreadCount();
        stats.canvasPaintMs = canvasPaintMs;
        if (document != nullptr) {
            const DocumentStats counts = DocumentStats::of(*document);
            stats.shapes = counts.shapes;
            stats.primitives = counts.primitives;
            stats.points = counts.points;
            stats.artworkBytes = counts.artworkBytes;
            stats.lastCookMs = counts.lastCookMs;
            const newui::UndoStack& undo = document->undoStack();
            stats.undoSteps = undo.undoCount() + undo.redoCount();
            stats.undoBytes = undo.memoryBytes();
        }
        if (tasks != nullptr) {
            stats.runningTasks = tasks->current() ? 1 : 0;
            const std::size_t pending = tasks->pending();
            stats.queuedTasks = pending > stats.runningTasks ? pending - stats.runningTasks : 0;
        }
        return stats;
    }

    std::vector<std::pair<std::string, std::string>> systemStatsRows(const SystemStats& stats) {
        const BuildVersions& v = stats.versions;
        std::string version = v.curvy;
        if (!v.curvyCommit.empty()) {
            version += ", " + v.curvyCommit;
        }
        if (!v.configuration.empty()) {
            version += " (" + v.configuration + ")";
        }
        const std::string paint = stats.canvasPaintMs > 0.0 ? DocumentStats::millisText(stats.canvasPaintMs) : std::string("-");
        std::string tasks = std::to_string(stats.threads) + " / " + std::to_string(stats.runningTasks) + " running";
        if (stats.queuedTasks > 0) {
            tasks += ", " + std::to_string(stats.queuedTasks) + " queued";
        }
        return {
            {"Version", version},
            {"newui / jitnodes", orUnknown(v.newuiCommit) + " / " + orUnknown(v.jitnodesCommit)},
            {"Python", v.python},
            {"App memory", stats.processBytes > 0 ? DocumentStats::bytesText(stats.processBytes) : std::string("-")},
            {"Artwork memory", DocumentStats::bytesText(stats.artworkBytes)},
            {"Undo steps", grouped(stats.undoSteps) + " / " + DocumentStats::bytesText(stats.undoBytes)},
            {"Shapes / points", grouped(stats.shapes) + " / " + grouped(stats.points)},
            {"Last cook pass", DocumentStats::millisText(stats.lastCookMs)},
            {"Canvas paint", paint},
            {"Threads / tasks", tasks},
        };
    }

    std::string systemStatsText(const SystemStats& stats) {
        std::string text = "curvy\n";
        for (const auto& row : systemStatsRows(stats)) {
            text += row.first + ": " + row.second + "\n";
        }
        return text;
    }

}
