#include "curvy/services/systemstats.h"

#include "curvy/document/documentstats.h"
#include "curvy/services/taskcenter.h"

#include <patchlevel.h>

#include <cstdio>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#endif

#ifndef CURVY_COMMIT
#define CURVY_COMMIT ""
#endif
#ifndef CURVY_NEWUI_COMMIT
#define CURVY_NEWUI_COMMIT ""
#endif
#ifndef CURVY_JITNODES_COMMIT
#define CURVY_JITNODES_COMMIT ""
#endif
#ifndef CURVY_BUILD_CONFIG
#define CURVY_BUILD_CONFIG ""
#endif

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

    std::size_t processMemoryBytes() {
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS counters = {};
        counters.cb = sizeof(counters);
        if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
            return std::size_t(counters.WorkingSetSize);
        }
#endif
        return 0;
    }

    unsigned processThreadCount() {
#ifdef _WIN32
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) {
            return 0;
        }
        const DWORD self = GetCurrentProcessId();
        unsigned threads = 0;
        PROCESSENTRY32W entry = {};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
            if (entry.th32ProcessID == self) {
                threads = unsigned(entry.cntThreads);
                break;
            }
        }
        CloseHandle(snapshot);
        return threads;
#else
        return 0;
#endif
    }

    SystemStats systemStats(SketchDocument* document, const TaskCenter* tasks, double frameMs) {
        SystemStats stats;
        stats.versions = buildVersions();
        stats.processBytes = processMemoryBytes();
        stats.threads = processThreadCount();
        stats.frameMs = frameMs;
        if (document != nullptr) {
            const DocumentStats counts = DocumentStats::of(*document);
            stats.shapes = counts.shapes;
            stats.primitives = counts.primitives;
            stats.points = counts.points;
            stats.artworkBytes = counts.artworkBytes;
            stats.lastCookMs = counts.lastCookMs;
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
        std::string frame = "-";
        if (stats.frameMs > 0.0) {
            char text[48];
            std::snprintf(text, sizeof(text), " (%.0f fps)", 1000.0 / stats.frameMs);
            frame = DocumentStats::millisText(stats.frameMs) + text;
        }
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
            {"Shapes / points", grouped(stats.shapes) + " / " + grouped(stats.points)},
            {"Last cook pass", DocumentStats::millisText(stats.lastCookMs)},
            {"Frame time", frame},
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
