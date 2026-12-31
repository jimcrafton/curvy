#include "curvy/document/camerapicture.h"

#include "curvy/document/imagechain.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>

namespace curvy {

    namespace {

        const RenderNode* rendererIn(SketchDocument& document) {
            const jitnodes::NodeId id = document.rendererNode();
            return id != jitnodes::invalidNodeId ? dynamic_cast<const RenderNode*>(&document.network().node(id)) : nullptr;
        }

        std::vector<std::string> lightNamesIn(SketchDocument& document, const jitnodes::Geometry* geometry) {
            std::vector<std::string> names;
            for (const lights::Point& light : geometry != nullptr ? lights::of(*geometry) : std::vector<lights::Point>()) {
                if (const jitnodes::Node* object = lights::ownerOf(document.network(), light.key)) {
                    names.push_back(object->name());
                    names.push_back(objectLabel(*object));
                }
            }
            return names;
        }

        // Stage 5 of docs/image-effects-plan.md 2a: clamped, dithered 8-bit sRGB, in the picture type the views paint. A picture with
        // no more than 8 bits is the renderer's own.
        BLImage forScreen(const jitnodes::RenderResult& result, jitnodes::ThreadPool* pool, bool effects) {
            if (const auto* drawn = dynamic_cast<const BlendRenderResult*>(&result); drawn != nullptr && drawn->pixels() == RenderPixels::Bits8 && (!effects || !drawn->holdsFloat())) {
                return drawn->image();
            }
            jitnodes::FloatImage floats;
            if (!result.readFloatPixels(floats)) {
                return BLImage();
            }
            const jitnodes::Image pixels = floats.toArgb8Dithered(pool);
            BLImage image(pixels.width, pixels.height, BL_FORMAT_PRGB32);
            BLImageData data;
            if (image.make_mutable(&data) != BL_SUCCESS) {
                return BLImage();
            }
            const std::size_t across = std::size_t(pixels.width);
            for (int y = 0; y < pixels.height; ++y) {
                std::memcpy(static_cast<char*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride, pixels.pixels.data() + std::size_t(y) * across, across * 4u);
            }
            return image;
        }

    }

    bool CameraPicture::Key::operator==(const Key& other) const {
        return geometry == other.geometry && ofCamera == other.ofCamera && camera == other.camera && width == other.width && height == other.height &&
               scale == other.scale && isolated == other.isolated && revision == other.revision && pixels == other.pixels && boost == other.boost &&
               lights == other.lights;
    }

    bool CameraPicture::keyOf(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated, bool effects,
                              RenderPixels pixels, Key& key) {
        const RenderNode* renderer = rendererIn(document);
        if (renderer == nullptr) {
            return false;
        }
        key.geometry = document.artwork();
        key.camera = document.camera(camera);
        key.width = width;
        key.height = height;
        key.isolated = isolated;
        key.pixels = pixels;
        key.revision = renderer->revision();
        if (effects) {
            key.boost = highlightBoostOf(document.network(), document.rendererNode());
            key.lights = lightNamesIn(document, document.artwork().get());
        }
        return true;
    }

    const BLImage& CameraPicture::at(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated, bool effects,
                                     RenderPixels pixels) {
        Key key;
        if (!keyOf(document, camera, width, height, isolated, effects, pixels, key)) {
            image_.reset();
            drawn_.reset();
            return image_;
        }
        return show(document, key, effects);
    }

    const BLImage& CameraPicture::page(SketchDocument& document, double scale, RenderPixels pixels) {
        const RenderNode* renderer = rendererIn(document);
        if (renderer == nullptr) {
            image_.reset();
            drawn_.reset();
            return image_;
        }
        Key key;
        key.geometry = document.artwork();
        key.ofCamera = false;
        key.camera.artboard = document.artboard(document.activeArtboard());
        key.width = int(std::ceil(key.camera.artboard.rect.w * scale - 1e-6));
        key.height = int(std::ceil(key.camera.artboard.rect.h * scale - 1e-6));
        key.scale = scale;
        key.pixels = pixels;
        key.revision = renderer->revision();
        key.boost = highlightBoostOf(document.network(), document.rendererNode());
        key.lights = lightNamesIn(document, document.artwork().get());
        return show(document, key, true);
    }

    bool CameraPicture::holds(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated, bool effects,
                              RenderPixels pixels) const {
        Key key;
        return !image_.is_empty() && keyOf(document, camera, width, height, isolated, effects, pixels, key) && key == key_ &&
               effects_ == (effects ? imagechain::stateOf(document.network()) : std::vector<double>());
    }

    const BLImage& CameraPicture::show(SketchDocument& document, const Key& key, bool effects) {
        const bool drawnAlready = drawn_ != nullptr && key == key_;
        const std::vector<double> state = effects ? imagechain::stateOf(document.network()) : std::vector<double>();
        if (drawnAlready && !image_.is_empty() && state == effects_) {
            return image_;
        }
        key_ = key;
        effects_ = state;
        try {
            if (!drawnAlready) {
                drawn_.reset();
                const RenderNode& renderer = *rendererIn(document);
                const jitnodes::GeometryHandle geometry = document.artwork();
                if (key.ofCamera) {
                    drawn_ = renderer.renderCamera(geometry, key.camera, key.width, key.height, &document.network(), key.isolated, effects, key.pixels);
                } else {
                    const Artboard& board = key.camera.artboard;
                    jitnodes::RenderView view;
                    view.transform = jitnodes::Matrix2D::translation(-board.rect.x, -board.rect.y).then(jitnodes::Matrix2D::scaling(key.scale));
                    view.width = key.width;
                    view.height = key.height;
                    drawn_ = renderer.renderAt(geometry, view, &document.network(), 0, &board, key.pixels);
                }
            }
        } catch (const std::exception&) {
            image_.reset();
            return image_;
        }
        return finish(document, effects);
    }

    const BLImage& CameraPicture::finished(SketchDocument& document, const jitnodes::ImageHandle& drawn, bool effects) {
        const std::vector<double> state = effects ? imagechain::stateOf(document.network()) : std::vector<double>();
        if (drawn_ == drawn && !image_.is_empty() && state == effects_) {
            return image_;
        }
        key_ = Key();
        effects_ = state;
        drawn_ = drawn;
        return finish(document, effects);
    }

    const BLImage& CameraPicture::finish(SketchDocument& document, bool effects) {
        jitnodes::ImageHandle shown = drawn_;
        if (effects) {
            try {
                shown = imagechain::apply(document.network(), drawn_);
            } catch (const std::exception&) {
                shown = drawn_;   // the Effects list says what is wrong
            }
        }
        image_ = forScreen(*shown, document.network().pool(), effects);
        return image_;
    }

}
