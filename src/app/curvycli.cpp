#include "curvy/app/curvycli.h"

#include "curvy/document/sketchdocument.h"

#include <cstddef>
#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>

namespace curvy {

    namespace {

        bool parseFrame(const std::string& text, long long& value) {
            if (text.empty()) {
                return false;
            }
            try {
                std::size_t used = 0;
                value = std::stoll(text, &used);
                return used == text.size();
            } catch (const std::exception&) {
                return false;
            }
        }

        std::vector<std::string> splitColons(const std::string& text) {
            std::vector<std::string> parts;
            std::size_t begin = 0;
            for (;;) {
                const std::size_t colon = text.find(':', begin);
                if (colon == std::string::npos) {
                    parts.push_back(text.substr(begin));
                    return parts;
                }
                parts.push_back(text.substr(begin, colon - begin));
                begin = colon + 1;
            }
        }

        NodeRef findOutput(SketchDocument& document, const CliOptions& options, std::ostream& err) {
            const jitnodes::Network& network = document.network();
            if (!options.nodeName.empty()) {
                const jitnodes::NodeId id = network.findNode(options.nodeName);
                if (id == jitnodes::invalidNodeId) {
                    err << "curvyCli: the document has no node named " << options.nodeName << "\n";
                    return NodeRef();
                }
                if (network.node(id).typeName() != imageOutNodeType) {
                    err << "curvyCli: " << options.nodeName << " is not an image output node\n";
                    return NodeRef();
                }
                return NodeRef(id);
            }
            if (const NodeRef existing = document.outputNode(); existing.valid()) {
                return existing;
            }
            const std::string path = options.overrides.path ? *options.overrides.path : RenderJob::defaultPath(options.documentPath);
            try {
                return document.ensureOutputNode(path);
            } catch (const std::exception& problem) {
                err << "curvyCli: " << problem.what() << "\n";
                return NodeRef();
            }
        }

    }

    const char* cliUsage() {
        return "usage: curvyCli <document.curvy> [--node <name>] [--range a:b[:step]] [--out <path>] [--quiet]\n"
               "  --node   the image output node to render (default: the one wired from the render node)\n"
               "  --range  the frames to render instead of the node's start/end/step; a single number renders one frame\n"
               "  --out    the file path instead of the node's ($F is the frame number, $F4 padded to 4 digits)\n"
               "  --quiet  print only errors\n"
               "exit codes: 0 rendered, 1 the render failed, 2 bad command line, 3 the document cannot be opened, 4 nothing to render\n";
    }

    bool parseFrameRange(const std::string& text, RenderOverrides& overrides) {
        const std::vector<std::string> parts = splitColons(text);
        if (parts.size() > 3) {
            return false;
        }
        long long start = 0;
        long long end = 0;
        long long step = 1;
        if (!parseFrame(parts[0], start)) {
            return false;
        }
        end = start;
        if (parts.size() > 1 && !parseFrame(parts[1], end)) {
            return false;
        }
        if (parts.size() > 2 && !parseFrame(parts[2], step)) {
            return false;
        }
        if (end < start || step < 1) {
            return false;
        }
        overrides.start = start;
        overrides.end = end;
        overrides.step = step;
        return true;
    }

    bool parseCliOptions(const std::vector<std::string>& args, CliOptions& options, std::string& error) {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string& arg = args[i];
            const bool hasValue = i + 1 < args.size();
            if (arg == "--help" || arg == "-h") {
                options.help = true;
            } else if (arg == "--quiet") {
                options.quiet = true;
            } else if (arg == "--node" || arg == "--range" || arg == "--out") {
                if (!hasValue) {
                    error = arg + " needs a value";
                    return false;
                }
                const std::string& value = args[++i];
                if (arg == "--node") {
                    options.nodeName = value;
                } else if (arg == "--out") {
                    if (value.empty()) {
                        error = "--out needs a path";
                        return false;
                    }
                    options.overrides.path = value;
                } else if (!parseFrameRange(value, options.overrides)) {
                    error = "--range wants a:b or a:b:step with a <= b and step >= 1, not " + value;
                    return false;
                }
            } else if (arg.rfind("--", 0) == 0) {
                error = "unknown option " + arg;
                return false;
            } else if (options.documentPath.empty()) {
                options.documentPath = arg;
            } else {
                error = "more than one document given: " + arg;
                return false;
            }
        }
        if (options.documentPath.empty() && !options.help) {
            error = "no document given";
            return false;
        }
        return true;
    }

    CliExit runCli(const CliOptions& options, std::ostream& out, std::ostream& err) {
        SketchDocument document;
        if (!document.load(options.documentPath)) {
            err << "curvyCli: cannot open " << options.documentPath;
            if (!document.lastError().empty()) {
                err << ": " << document.lastError();
            }
            err << "\n";
            return CliExit::cannotOpen;
        }
        const NodeRef output = findOutput(document, options, err);
        if (!output.valid()) {
            return CliExit::nothingToRender;
        }
        std::unique_ptr<RenderJob> job;
        try {
            job = std::make_unique<RenderJob>(document, output.id, options.overrides);
        } catch (const std::exception& problem) {
            err << "curvyCli: cannot render: " << problem.what() << "\n";
            return CliExit::nothingToRender;
        }
        const std::vector<long long>& frames = job->frames();
        try {
            const std::vector<std::string> written = job->run([&](int done, int total) {
                if (!options.quiet && done < total) {
                    out << "frame " << frames[std::size_t(done)] << " (" << (done + 1) << "/" << total << ")\n";
                    out.flush();
                }
                return true;
            });
            if (!options.quiet) {
                const std::string folder = std::filesystem::u8path(job->firstPath()).parent_path().u8string();
                out << "rendered " << written.size() << (written.size() == 1 ? " frame to " : " frames to ") << (folder.empty() ? "." : folder) << "\n";
            }
        } catch (const std::exception& problem) {
            err << "curvyCli: render failed: " << problem.what() << "\n";
            return CliExit::renderFailed;
        }
        return CliExit::ok;
    }

}
