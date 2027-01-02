#include "curvy/app/curvycli.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/io/drawingimport.h"

#include <algorithm>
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

        void sayWarnings(const std::vector<std::string>& warnings, const CliOptions& options, std::ostream& err) {
            if (options.quiet) {
                return;
            }
            for (const std::string& warning : warnings) {
                err << "curvyCli: warning: " << warning << "\n";
            }
        }

        bool loadDocument(SketchDocument& document, const FormatRegistry& formats, const CliOptions& options, std::ostream& err) {
            std::string problem;
            if (formats.reads(options.documentPath)) {
                TaskProgress progress;
                const IoResult result = importInto(formats, options.documentPath, document, FormatOptions(), progress);
                if (result.ok) {
                    sayWarnings(result.warnings, options, err);
                    return true;
                }
                problem = result.problem;
            } else if (document.load(options.documentPath)) {
                return true;
            } else {
                problem = document.lastError();
            }
            err << "curvyCli: cannot open " << options.documentPath << (problem.empty() ? "" : ": ") << problem << "\n";
            return false;
        }

        // The format --format or the export path names, and the --option values read as it describes them; null, with the reason said, when
        // the command line is wrong.
        const FileFormat* exportFormat(const FormatRegistry& formats, const CliOptions& options, FormatOptions& values, std::ostream& err) {
            FileFormat* format = options.exportFormat.empty() ? formats.writerFor(options.exportPath) : formats.format(options.exportFormat);
            if (format == nullptr || format->exporter() == nullptr) {
                err << "curvyCli: no format writes " << (options.exportFormat.empty() ? options.exportPath : options.exportFormat) << "\n";
                return nullptr;
            }
            const std::vector<FormatOption> described = format->exporter()->exportOptions();
            for (const auto& [key, text] : options.exportOptions) {
                const std::string& wanted = key;
                const auto option = std::find_if(described.begin(), described.end(), [&wanted](const FormatOption& entry) { return entry.key == wanted; });
                if (option == described.end()) {
                    err << "curvyCli: " << format->info().name << " has no option " << key << "\n";
                    return nullptr;
                }
                OptionValue value;
                std::string problem;
                if (!parseOptionValue(*option, text, value, problem)) {
                    err << "curvyCli: --option " << key << ": " << problem << "\n";
                    return nullptr;
                }
                values.set(key, value);
            }
            return format;
        }

        CliExit exportDocument(SketchDocument& document, const FormatRegistry& formats, const FileFormat& format, const FormatOptions& values,
                               const CliOptions& options, std::ostream& out, std::ostream& err) {
            IoResult result;
            TaskProgress progress;
            document.runLocked([&](const SketchDocument& locked) {
                result = formats.exportFile(locked, options.exportPath, values, progress, format.info().id, options.strict);
            });
            if (!result.ok) {
                err << "curvyCli: cannot export " << options.exportPath << ": " << result.problem << "\n";
                return CliExit::renderFailed;
            }
            sayWarnings(result.warnings, options, err);
            if (!options.quiet) {
                for (const std::string& file : result.files) {
                    out << "exported " << file << "\n";
                }
            }
            return CliExit::ok;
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

    std::string cliUsage() {
        std::string text =
               "usage: curvyCli <document> [--node <name>] [--artboard <name> | --camera <name>] [--range a:b[:step]] [--out <path>]\n"
               "                [--samples <n> | --no-motion-blur] [--renderer 8bit|float] [--quiet]\n"
               "       curvyCli <document> --export <path> [--format <id>] [--option key=value ...] [--strict] [--quiet]\n"
               "  <document> is a .curvy file or one of the readable formats below; --open <document> is the same\n"
               "  --node   the image output node to render (default: the one wired from the render node)\n"
               "  --artboard  the artboard to render, by its name (default: the render node's source)\n"
               "  --camera    the camera to render through, by its name (default: the render node's source)\n"
               "  --range  the frames to render instead of the node's start/end/step; a single number renders one frame\n"
               "  --out    the file path instead of the node's ($F is the frame number, $F4 padded to 4 digits)\n"
               "  --samples   how many moments a frame with motion blur is averaged from, 2 to 64, instead of the camera's own number\n"
               "  --no-motion-blur  leave out the camera's motion blur\n"
               "  --renderer  what the picture is drawn in, instead of the render node's own setting: 8bit, or float, which keeps light above white\n"
               "  --export write the document in another format instead of rendering\n"
               "  --format the format to export; default: by the extension of the path\n"
               "  --option an option of the format; may be given several times\n"
               "  --strict export nothing, and fail, when something would be drawn as a picture instead of kept as vectors\n"
               "  --quiet  print only errors\n"
               "exit codes: 0 done, 1 the render or export failed, 2 bad command line, 3 the document cannot be opened, 4 nothing to render\n"
               "formats:\n";
        FormatRegistry formats;
        addStandardFormats(formats);
        for (const std::unique_ptr<FileFormat>& format : formats.formats()) {
            const bool reads = format->importer() != nullptr;
            const bool writes = format->exporter() != nullptr;
            text += "  " + format->info().id + " (" + format->info().name + "): " + (reads && writes ? "read, export" : reads ? "read" : "export") + "\n";
            if (!writes) {
                continue;
            }
            for (const FormatOption& option : format->exporter()->exportOptions()) {
                text += "    " + option.key + "=" + optionValueText(option.defaultValue) + "  " + option.help + "\n";
            }
        }
        return text;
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
            } else if (arg == "--strict") {
                options.strict = true;
            } else if (arg == "--no-motion-blur") {
                options.overrides.motionBlur = false;
            } else if (arg == "--node" || arg == "--artboard" || arg == "--camera" || arg == "--range" || arg == "--out" || arg == "--open" || arg == "--export" ||
                       arg == "--format" || arg == "--option" || arg == "--samples" || arg == "--renderer") {
                if (!hasValue) {
                    error = arg + " needs a value";
                    return false;
                }
                const std::string& value = args[++i];
                if (arg == "--node") {
                    options.nodeName = value;
                } else if (arg == "--artboard") {
                    if (value.empty()) {
                        error = "--artboard needs a name";
                        return false;
                    }
                    options.overrides.artboard = value;
                } else if (arg == "--camera") {
                    if (value.empty()) {
                        error = "--camera needs a name";
                        return false;
                    }
                    options.overrides.camera = value;
                } else if (arg == "--samples") {
                    long long samples = 0;
                    if (!parseFrame(value, samples) || samples < 2 || samples > 64) {
                        error = "--samples wants a number from 2 to 64, not " + value;
                        return false;
                    }
                    options.overrides.samples = int(samples);
                } else if (arg == "--renderer") {
                    if (value != "8bit" && value != "float") {
                        error = "--renderer wants 8bit or float, not " + value;
                        return false;
                    }
                    if (value == "float" && !RenderNode::drawsFloat()) {
                        error = "this curvyCli has no float renderer";
                        return false;
                    }
                    options.overrides.renderer = value == "float" ? RenderPixels::Float : RenderPixels::Bits8;
                } else if (arg == "--out") {
                    if (value.empty()) {
                        error = "--out needs a path";
                        return false;
                    }
                    options.overrides.path = value;
                } else if (arg == "--open") {
                    if (!options.documentPath.empty()) {
                        error = "more than one document given: " + value;
                        return false;
                    }
                    options.documentPath = value;
                } else if (arg == "--export") {
                    if (value.empty()) {
                        error = "--export needs a path";
                        return false;
                    }
                    options.exportPath = value;
                } else if (arg == "--format") {
                    options.exportFormat = value;
                } else if (arg == "--option") {
                    const std::size_t equals = value.find('=');
                    if (equals == std::string::npos || equals == 0) {
                        error = "--option wants key=value, not " + value;
                        return false;
                    }
                    options.exportOptions.emplace_back(value.substr(0, equals), value.substr(equals + 1));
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
        const bool renders = !options.nodeName.empty() || options.overrides.path || options.overrides.start || options.overrides.artboard ||
                             options.overrides.camera || options.overrides.motionBlur || options.overrides.samples || options.overrides.renderer;
        if (!options.exportPath.empty() && renders) {
            error = "--export does not go with --node, --artboard, --camera, --range, --out, --samples, --renderer or --no-motion-blur";
            return false;
        }
        if (options.overrides.artboard && options.overrides.camera) {
            error = "--artboard does not go with --camera";
            return false;
        }
        if (options.overrides.samples && options.overrides.motionBlur) {
            error = "--samples does not go with --no-motion-blur";
            return false;
        }
        if (options.exportPath.empty() && (!options.exportFormat.empty() || !options.exportOptions.empty() || options.strict)) {
            error = "--format, --option and --strict need --export";
            return false;
        }
        return true;
    }

    CliExit runCli(const CliOptions& options, std::ostream& out, std::ostream& err) {
        FormatRegistry formats;
        addStandardFormats(formats);
        FormatOptions values;
        const FileFormat* format = nullptr;
        if (!options.exportPath.empty()) {
            format = exportFormat(formats, options, values, err);
            if (format == nullptr) {
                return CliExit::usage;
            }
        }
        SketchDocument document;
        if (!loadDocument(document, formats, options, err)) {
            return CliExit::cannotOpen;
        }
        if (format != nullptr) {
            return exportDocument(document, formats, *format, values, options, out, err);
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
