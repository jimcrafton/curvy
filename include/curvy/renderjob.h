#pragma once

#include "curvy/backgroundtask.h"

#include <jitnodes/graph/network.h>

#include <memory>
#include <string>
#include <vector>

namespace curvy {

    class SketchDocument;

    inline const char* const imageOutNodeType = "imageOut";

    // One render to disk of an image output node (jitnodes imageOut) of the document's root graph: its frames, to its path, in its format
    // (see docs/render-output.md). The constructor copies the graph on the thread that owns the document; run() then works on the copy only,
    // so it can go on a worker while the document is left alone, and the document's playhead never moves.
    // @reflect ignore=true
    class RenderJob {
    public:
        // Throws std::runtime_error when `output` is not an image output node of the root graph, nothing is wired into it, or its path,
        // format or frames are refused.
        RenderJob(const SketchDocument& document, jitnodes::NodeId output);
        ~RenderJob();
        RenderJob(const RenderJob&) = delete;
        RenderJob& operator=(const RenderJob&) = delete;

        const std::vector<long long>& frames() const { return frames_; }
        // The file the first frame goes to, for messages.
        const std::string& firstPath() const { return firstPath_; }

        // Writes the frames in order, reporting the fraction done to `progress` and stopping between frames when it is cancelled. Returns
        // the paths written (the frames finished before a stop or an error stay on disk; no file is ever half written).
        std::vector<std::string> run(TaskProgress* progress = nullptr);

    private:
        std::unique_ptr<jitnodes::Network> network_;
        jitnodes::NodeId output_ = jitnodes::invalidNodeId;
        std::vector<long long> frames_;
        std::string firstPath_;
    };

}
