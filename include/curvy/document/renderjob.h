#pragma once

#include "curvy/base/backgroundtask.h"

#include <jitnodes/graph/imageOut.h>
#include <jitnodes/graph/network.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class SketchDocument;

    inline const char* const imageOutNodeType = "imageOut";

    // Settings a render uses instead of the output node's own, on the copy only (the document is left as it is). Unset fields keep the
    // node's value.
    // @reflect ignore=true
    struct RenderOverrides {
        std::optional<std::string> path;
        std::optional<long long> start;
        std::optional<long long> end;
        std::optional<long long> step;
        // The label or node name of the artboard or the camera to render, at most one of them; unset: the render node's source.
        std::optional<std::string> artboard;
        std::optional<std::string> camera;
    };

    // One render to disk of an image output node (jitnodes imageOut) of the document's root graph: its frames, to its path, in its format
    // (see docs/render-output.md). The constructor copies the graph (copyGraphOf, as PageCopy does) on the thread that owns the document;
    // run() then works on the copy only, so it can go on a worker while the document is left alone, and the document's playhead never moves.
    // @reflect ignore=true
    class RenderJob {
    public:
        // Throws std::runtime_error when `output` is not an image output node of the root graph, nothing is wired into it, its path,
        // format or frames are refused, or there is no artboard or camera of the name asked for.
        RenderJob(const SketchDocument& document, jitnodes::NodeId output, const RenderOverrides& overrides = {});
        ~RenderJob();

        // Where a document saved as `documentFile` renders when it has no output node yet: render/<name>.$F4.exr beside the file.
        static std::string defaultPath(const std::string& documentFile);
        RenderJob(const RenderJob&) = delete;
        RenderJob& operator=(const RenderJob&) = delete;

        const std::vector<long long>& frames() const { return frames_; }
        // The file the first frame goes to, for messages.
        const std::string& firstPath() const { return firstPath_; }

        // Writes the frames in order, reporting the fraction done to `progress` and stopping between frames when it is cancelled. Returns
        // the paths written (the frames finished before a stop or an error stay on disk; no file is ever half written).
        std::vector<std::string> run(TaskProgress* progress = nullptr);
        std::vector<std::string> run(const jitnodes::ImageOutNode::RangeProgress& progress);

    private:
        std::unique_ptr<jitnodes::Network> network_;
        jitnodes::NodeId output_ = jitnodes::invalidNodeId;
        std::vector<long long> frames_;
        std::string firstPath_;
    };

}
