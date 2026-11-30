#include "curvy/renderjob.h"

#include "curvy/sketchdocument.h"

#include <jitnodes/graph/imageOut.h>
#include <jitnodes/graph/serialize.h>

#include <stdexcept>

namespace curvy {

    namespace {

        jitnodes::ImageOutNode& imageOutOf(jitnodes::Network& network, jitnodes::NodeId id) {
            auto* node = network.hasNode(id) ? dynamic_cast<jitnodes::ImageOutNode*>(&network.node(id)) : nullptr;
            if (node == nullptr) {
                throw std::runtime_error("not an image output node");
            }
            return *node;
        }

    }

    RenderJob::RenderJob(const SketchDocument& document, jitnodes::NodeId output) : output_(output) {
        // Loading registers the asset definitions the graph embeds, which must happen on the thread that owns the registry (this one).
        network_ = std::make_unique<jitnodes::Network>(1);
        jitnodes::loadNetwork(*network_, document.graphToText());
        network_->setFps(document.frameRate());
        jitnodes::ImageOutNode& node = imageOutOf(*network_, output_);
        if (network_->inputOf(output_, 0) == jitnodes::invalidNodeId) {
            throw std::runtime_error(node.name() + ": no image is connected");
        }
        frames_ = node.frames();
        firstPath_ = node.settings(double(frames_.front()) / network_->fps(), network_.get()).path;
    }

    RenderJob::~RenderJob() = default;

    std::vector<std::string> RenderJob::run(TaskProgress* progress) {
        jitnodes::ImageOutNode& node = imageOutOf(*network_, output_);
        return node.renderRange(*network_, [progress](int done, int total) {
            if (progress == nullptr) {
                return true;
            }
            progress->set(total > 0 ? float(done) / float(total) : 1.0f);
            return !progress->cancelled();
        });
    }

}
