#include "curvy/document/camerapicture.h"

#include "curvy/document/rendernode.h"

#include <exception>

namespace curvy {

    const BLImage& CameraPicture::at(SketchDocument& document, const NodeRef& ref, int width, int height, std::uint32_t isolated) {
        const jitnodes::NodeId id = document.rendererNode();
        const auto* renderer = id != jitnodes::invalidNodeId ? dynamic_cast<const RenderNode*>(&document.network().node(id)) : nullptr;
        if (renderer == nullptr) {
            image_.reset();
            return image_;
        }
        const Camera camera = document.camera(ref);
        const jitnodes::GeometryHandle geometry = document.artwork();
        if (!image_.is_empty() && geometry_ == std::shared_ptr<const void>(geometry) && camera_ == camera && width_ == width && height_ == height &&
            isolated_ == isolated && revision_ == renderer->revision()) {
            return image_;
        }
        try {
            image_ = renderer->renderCamera(geometry, camera, width, height, &document.network(), isolated)->image();
        } catch (const std::exception&) {
            image_.reset();
        }
        geometry_ = geometry;
        camera_ = camera;
        width_ = width;
        height_ = height;
        isolated_ = isolated;
        revision_ = renderer->revision();
        return image_;
    }

}
