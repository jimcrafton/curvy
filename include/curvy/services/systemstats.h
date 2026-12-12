#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    class SketchDocument;
    class TaskCenter;

    // What the app was built from. The commits are read when CMake configures, so they are those of the last configure.
    // @reflect ignore=true
    struct BuildVersions {
        std::string curvy;            // "0.1.0"
        std::string curvyCommit;      // short hash; "" when git was not found
        std::string newuiCommit;
        std::string jitnodesCommit;
        std::string configuration;    // "release" / "debug"
        std::string python;           // the Python the app embeds, "3.13.1"
    };

    // The figures of the About card (docs/shell-plan.md S1): plain data, so a script or a test reads what the card shows.
    // @reflect ignore=true
    struct SystemStats {
        BuildVersions versions;
        std::size_t processBytes = 0;   // the app's working set; 0 where the system cannot say
        std::size_t artworkBytes = 0;
        std::size_t shapes = 0;
        std::size_t primitives = 0;
        std::size_t points = 0;
        double lastCookMs = 0.0;
        double frameMs = 0.0;           // the canvas's last paint; 0 before the first
        unsigned threads = 0;           // the process's threads
        std::size_t runningTasks = 0;
        std::size_t queuedTasks = 0;
    };

    BuildVersions buildVersions();
    std::size_t processMemoryBytes();
    unsigned processThreadCount();

    // Gathers the figures; a null document or task center leaves its part zero. Cooks the artwork if it needs it.
    SystemStats systemStats(SketchDocument* document, const TaskCenter* tasks, double frameMs);

    // The figures as the card's rows, caption and value, in the card's order: version, newui / jitnodes, Python, app memory, artwork
    // memory, shapes / points, last cook pass, frame time, threads / tasks.
    std::vector<std::pair<std::string, std::string>> systemStatsRows(const SystemStats& stats);
    // The rows as text, one "caption: value" a line, for the clipboard.
    std::string systemStatsText(const SystemStats& stats);

}
