#pragma once

#include "curvy/document/renderjob.h"

#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // curvyCli: renders a document's output node to disk, or exports the document to another format, without the editor (see
    // docs/curvy-cli.md).

    // @reflect ignore=true
    enum class CliExit {
        ok = 0,
        renderFailed = 1,
        usage = 2,
        cannotOpen = 3,
        nothingToRender = 4,
    };

    // @reflect ignore=true
    struct CliOptions {
        std::string documentPath;
        std::string nodeName;
        RenderOverrides overrides;
        std::string exportPath;       // not empty: export here instead of rendering
        std::string exportFormat;     // a format id; empty: by exportPath's extension
        std::vector<std::pair<std::string, std::string>> exportOptions;   // --option key=value, as typed
        bool strict = false;          // the export fails when something would be drawn as a picture
        bool quiet = false;
        bool help = false;
    };

    // `args` excludes the program name. False, with `error` set, when the command line is wrong.
    bool parseCliOptions(const std::vector<std::string>& args, CliOptions& options, std::string& error);
    // "a:b" or "a:b:step"; a single frame "a" is a:a.
    bool parseFrameRange(const std::string& text, RenderOverrides& overrides);
    // With the formats and their options, from the registry.
    std::string cliUsage();

    // Loads the document (a .curvy file, or one a format imports). With an export path it writes the document there; the export's warnings and
    // the import's go to `err`. Else it finds the output node (by name, else the one wired from the render node, else a new one at `--out` or
    // RenderJob::defaultPath) and writes its frames, reporting each file to `out` and problems to `err`. The file on disk is never changed.
    CliExit runCli(const CliOptions& options, std::ostream& out, std::ostream& err);

}
