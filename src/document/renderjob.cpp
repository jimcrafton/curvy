#include "curvy/document/renderjob.h"

#include "curvy/document/artboardnode.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/motionblur.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <cstddef>
#include <filesystem>
#include <set>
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

        std::vector<jitnodes::NodeId> renderersAbove(const jitnodes::Network& root, jitnodes::NodeId output) {
            std::vector<jitnodes::NodeId> found, pending = {output};
            std::set<jitnodes::NodeId> seen = {output};
            while (!pending.empty()) {
                const jitnodes::NodeId at = pending.back();
                pending.pop_back();
                if (dynamic_cast<const RenderNode*>(&root.node(at)) != nullptr) {
                    found.push_back(at);
                    continue;
                }
                for (int i = 0; i < root.node(at).inputCount(); ++i) {
                    const jitnodes::NodeId from = root.inputOf(at, i);
                    if (from != jitnodes::invalidNodeId && root.node(from).outputType() == jitnodes::PortType::image && seen.insert(from).second) {
                        pending.push_back(from);
                    }
                }
            }
            return found;
        }

    }

    void setNewImageOutput(jitnodes::Node& node) {
        if (node.typeName() == imageOutNodeType) {
            node.setFloat("half", 1.0f);
        }
    }

    RenderJob::RenderJob(const SketchDocument& document, jitnodes::NodeId output, const RenderOverrides& overrides)
        : output_(output), motionBlur_(overrides.motionBlur), samples_(overrides.samples) {
        if (samples_ && (*samples_ < 2 || *samples_ > 64)) {
            throw std::runtime_error("motion blur takes 2 to 64 samples, not " + std::to_string(*samples_));
        }
        network_ = copyGraphOf(document);
        jitnodes::ImageOutNode& node = imageOutOf(*network_, output_);
        if (network_->inputOf(output_, 0) == jitnodes::invalidNodeId) {
            throw std::runtime_error(node.name() + ": no image is connected");
        }
        applyOverrides(node, overrides);
        if (overrides.renderer == RenderPixels::Float && !RenderNode::drawsFloat()) {
            throw std::runtime_error("this build has no float renderer");
        }
        if (overrides.artboard && overrides.camera) {
            throw std::runtime_error("a render shows an artboard or a camera, not both");
        }
        if (overrides.artboard) {
            renderFrom(*network_, artboards::named(*network_, *overrides.artboard), "artboard", *overrides.artboard);
        }
        if (overrides.camera) {
            renderFrom(*network_, cameras::named(*network_, *overrides.camera), "camera", *overrides.camera);
        }
        for (const jitnodes::NodeId id : overrides.renderer ? network_->nodeIds() : std::vector<jitnodes::NodeId>()) {
            if (auto* render = dynamic_cast<RenderNode*>(&network_->node(id))) {
                render->clearAnimation("renderer");
                render->setFloat("renderer", *overrides.renderer == RenderPixels::Float ? 1.0f : 0.0f);
            }
        }
        renderers_ = renderersAbove(*network_, output_);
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
        const auto report = [progress](float fraction) {
            if (progress == nullptr) {
                return true;
            }
            progress->set(fraction);
            return !progress->cancelled();
        };
        const float frames = float(frames_.size());
        return run([report](int done, int total) { return report(total > 0 ? float(done) / float(total) : 1.0f); },
                   [report, frames](int frame, int done, int total) { return report((float(frame) + float(done) / float(total)) / frames); });
    }

    std::vector<std::string> RenderJob::run(const jitnodes::ImageOutNode::RangeProgress& progress) {
        return run(progress, {});
    }

    std::vector<std::string> RenderJob::run(const jitnodes::ImageOutNode::RangeProgress& progress,
                                            const std::function<bool(int frame, int done, int total)>& sample) {
        jitnodes::ImageOutNode& node = imageOutOf(*network_, output_);
        return node.renderRange(*network_, [&](int done, int total) {
            if (progress && !progress(done, total)) {
                return false;
            }
            return done >= total || expose(frames_[std::size_t(done)], [&](int part, int parts) { return !sample || sample(done, part, parts); });
        });
    }

    bool RenderJob::expose(long long frame, const std::function<bool(int done, int total)>& sample) {
        network_->setTime(double(frame) / network_->fps());
        for (const jitnodes::NodeId id : renderers_) {
            auto& renderer = dynamic_cast<RenderNode&>(network_->node(id));
            motionblur::Shot shot;
            shot.render = id;
            shot.camera = renderer.cameraIn(*network_);
            jitnodes::ImageHandle picture;
            if (shot.camera != jitnodes::invalidNodeId) {
                const Camera camera = cameras::read(*network_, shot.camera);
                CameraShutter shutter = camera.shutter;
                shutter.on = motionBlur_.value_or(shutter.on);
                shutter.samples = samples_.value_or(shutter.samples);
                if (shutter.blurs()) {
                    for (const char* name : {"outputWidth", "outputHeight", "outputScale", "renderer"}) {
                        network_->paramValue(id, name);   // outputSizeOf reads what was worked out last
                    }
                    const BLSizeI size = outputSizeOf(renderer, camera.artboard);
                    shot.width = size.w;
                    shot.height = size.h;
                    shot.pixels = renderer.pixels();
                    picture = motionblur::expose(*network_, shot, shutter, sample).picture;
                    if (picture == nullptr) {
                        return false;
                    }
                }
            }
            renderer.setExposure(picture);
        }
        return true;
    }

}
