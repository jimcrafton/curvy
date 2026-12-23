#include "curvy/document/renderjob.h"

#include "curvy/document/artboardnode.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <filesystem>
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

        void overrideFloat(jitnodes::ImageOutNode& node, const char* name, const std::optional<long long>& value) {
            if (!value) {
                return;
            }
            node.clearAnimation(name);
            node.setFloat(name, float(*value));
        }

        void applyOverrides(jitnodes::ImageOutNode& node, const RenderOverrides& overrides) {
            if (overrides.path) {
                node.setString("path", *overrides.path);
            }
            overrideFloat(node, "start", overrides.start);
            overrideFloat(node, "end", overrides.end);
            overrideFloat(node, "step", overrides.step);
        }

        void renderFrom(jitnodes::Network& root, jitnodes::NodeId source, const char* kind, const std::string& name) {
            if (source == jitnodes::invalidNodeId) {
                throw std::runtime_error("there is no " + std::string(kind) + " named \"" + name + "\"");
            }
            for (const jitnodes::NodeId id : root.nodeIds()) {
                if (auto* render = dynamic_cast<RenderNode*>(&root.node(id))) {
                    render->setString("source", root.node(source).name());
                }
            }
        }

    }

    RenderJob::RenderJob(const SketchDocument& document, jitnodes::NodeId output, const RenderOverrides& overrides) : output_(output) {
        network_ = copyGraphOf(document);
        jitnodes::ImageOutNode& node = imageOutOf(*network_, output_);
        if (network_->inputOf(output_, 0) == jitnodes::invalidNodeId) {
            throw std::runtime_error(node.name() + ": no image is connected");
        }
        applyOverrides(node, overrides);
        if (overrides.artboard && overrides.camera) {
            throw std::runtime_error("a render shows an artboard or a camera, not both");
        }
        if (overrides.artboard) {
            renderFrom(*network_, artboards::named(*network_, *overrides.artboard), "artboard", *overrides.artboard);
        }
        if (overrides.camera) {
            renderFrom(*network_, cameras::named(*network_, *overrides.camera), "camera", *overrides.camera);
        }
        frames_ = node.frames();
        firstPath_ = node.settings(double(frames_.front()) / network_->fps(), network_.get()).path;
    }

    RenderJob::~RenderJob() = default;

    std::string RenderJob::defaultPath(const std::string& documentFile) {
        const std::filesystem::path file = std::filesystem::u8path(documentFile);
        // A narrow string joined to a path is read as ANSI, so the UTF-8 name goes back through u8path.
        return (file.parent_path() / "render" / std::filesystem::u8path(file.stem().u8string() + ".$F4.exr")).u8string();
    }

    std::vector<std::string> RenderJob::run(TaskProgress* progress) {
        return run([progress](int done, int total) {
            if (progress == nullptr) {
                return true;
            }
            progress->set(total > 0 ? float(done) / float(total) : 1.0f);
            return !progress->cancelled();
        });
    }

    std::vector<std::string> RenderJob::run(const jitnodes::ImageOutNode::RangeProgress& progress) {
        jitnodes::ImageOutNode& node = imageOutOf(*network_, output_);
        return node.renderRange(*network_, progress);
    }

}
