#include "curvy/document/rendernode.h"

#include "curvy/document/artworkpainter.h"
#include "curvy/document/graphdocument.h"
#include "curvy/document/shapegeometry.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

namespace curvy {

    namespace {

        constexpr int maxRenderSide = 16384;

        std::uint32_t packedColour(float r, float g, float b, float a) {
            const auto byte = [](float v) { return std::uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return (byte(a) << 24) | (byte(r) << 16) | (byte(g) << 8) | byte(b);
        }

    }

    bool BlendRenderResult::readPixels(jitnodes::Image& out) const {
        BLImageData data;
        if (image_.get_data(&data) != BL_SUCCESS || data.pixel_data == nullptr) {
            return false;
        }
        out.width = data.size.w;
        out.height = data.size.h;
        out.pixels.resize(std::size_t(out.width) * std::size_t(out.height));
        for (int y = 0; y < out.height; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
            std::copy(row, row + out.width, out.pixels.begin() + std::ptrdiff_t(y) * out.width);
        }
        return true;
    }

    RenderNode::RenderNode() : RenderNode(renderNodeType) {}

    RenderNode::RenderNode(const char* typeName) : RendererNode(typeName, 1) {
        declareFloat("pageWidth", 612.0f);
        declareFloat("pageHeight", 792.0f);
        declareFloat("bgR", 1.0f);
        declareFloat("bgG", 1.0f);
        declareFloat("bgB", 1.0f);
        declareFloat("bgAlpha", 1.0f);
        for (const char* size : {"pageWidth", "pageHeight"}) {
            tagParam(size, "min:1");
            tagParam(size, "quantity:length");
        }
        for (const char* channel : {"bgR", "bgG", "bgB", "bgAlpha"}) {
            tagParam(channel, "group:background");
            tagParam(channel, "kind:color");
            tagParam(channel, "unit:0.01");
            tagParam(channel, "min:0");
            tagParam(channel, "max:1");
        }
        tagParam("bgR", "channel:r");
        tagParam("bgG", "channel:g");
        tagParam("bgB", "channel:b");
        tagParam("bgAlpha", "channel:a");
        declareFloat("outputScale", 1.0f);
        tagParam("outputScale", "min:0.01");
        tagParam("outputScale", "max:64");
    }

    void RenderNode::setIsolated(std::uint32_t uid) {
        if (isolated_.exchange(uid) != uid) {
            invalidateCook();
        }
    }

    void RenderNode::setPreview(const jitnodes::GeometryHandle& geometry) {
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(previewMutex_);
            changed = preview_ != geometry;
            preview_ = geometry;
        }
        if (changed) {
            invalidateCook();
        }
    }

    jitnodes::Value RenderNode::cookValue(jitnodes::CookContext& context, const std::vector<jitnodes::Value>& inputs) {
        jitnodes::GeometryHandle geometry = inputs.empty() ? nullptr : inputs.front().geometry;
        {
            std::lock_guard<std::mutex> lock(previewMutex_);
            if (preview_ != nullptr) {
                geometry = preview_;
            }
        }
        const double pageWidth = std::max(1.0, double(getFloat("pageWidth")));
        const double pageHeight = std::max(1.0, double(getFloat("pageHeight")));

        jitnodes::RenderView window = renderView();
        jitnodes::RenderView view;
        if (window.valid()) {
            view = viewToRender(window);
        } else {
            const double scale = std::clamp(double(getFloat("outputScale")), 0.01, 64.0);
            view.transform = jitnodes::Matrix2D::scaling(scale);
            view.width = int(std::ceil(pageWidth * scale - 1e-6));
            view.height = int(std::ceil(pageHeight * scale - 1e-6));
            view.transparentPage = getFloat("bgAlpha") <= 0.0f;
        }
        const jitnodes::Network* root = context.network;
        while (root != nullptr && root->parent() != nullptr) {
            root = root->parent();
        }
        jitnodes::Value value;
        value.image = renderAt(geometry, view, root, isolated());
        setResult(value.image);
        return value;
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::renderAt(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                                  const jitnodes::Network* root, std::uint32_t isolated) const {
        const double pageWidth = std::max(1.0, double(getFloat("pageWidth")));
        const double pageHeight = std::max(1.0, double(getFloat("pageHeight")));
        if (view.width <= 0 || view.height <= 0 || view.width > maxRenderSide || view.height > maxRenderSide) {
            throw std::runtime_error(name() + ": cannot render a " + std::to_string(view.width) + " x " + std::to_string(view.height) + " picture");
        }
        if (!view.transform.isTranslateScale(1e-6)) {
            throw std::runtime_error(name() + ": the render view may only move and scale");
        }

        BLImage image(view.width, view.height, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        const double scale = view.transform.a;
        const double originX = view.transform.e, originY = view.transform.f;
        const float alpha = getFloat("bgAlpha");
        if (alpha > 0.0f) {
            ctx.fill_rect(BLRect(originX, originY, pageWidth * scale, pageHeight * scale),
                          BLRgba32(packedColour(getFloat("bgR"), getFloat("bgG"), getFloat("bgB"), alpha)));
        }
        if (geometry != nullptr) {
            paintArtwork(ctx, *geometry, pageWidth, pageHeight, originX, originY, scale, root, isolated);
        }
        ctx.end();
        return std::make_shared<BlendRenderResult>(view, std::move(image));
    }

    void RenderNode::paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, double pageWidth, double pageHeight, double originX,
                                  double originY, double scale, const jitnodes::Network* root, std::uint32_t isolated) const {
        const ArtworkPainter::EffectMap effects = root != nullptr ? ArtworkPainter::effectsOf(*root) : ArtworkPainter::EffectMap();
        std::function<bool(const std::string&)> dimmed;
        if (const std::uint32_t uid = isolated; uid != 0) {
            dimmed = [uid](const std::string& key) {
                const std::vector<std::uint32_t> uids = GraphDocument::uidsOfShapeKey(key);
                return std::find(uids.begin(), uids.end(), uid) == uids.end();
            };
        }
        ArtworkPainter::paint(ctx, geometry, pageWidth, pageHeight, originX, originY, scale, effects, dimmed);
    }

    ProxyRenderNode::ProxyRenderNode() : RenderNode(proxyRenderNodeType) {}

    void ProxyRenderNode::paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, double pageWidth, double pageHeight, double originX,
                                       double originY, double scale, const jitnodes::Network*, std::uint32_t) const {
        if (geometry.primitiveCount() == 0 || !geometry.hasPointAttrib("x")) {
            return;
        }
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geometry.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const float* fillRgba[4] = {column("fill.r"), column("fill.g"), column("fill.b"), column("fill.a")};
        const float* strokeRgba[4] = {column("stroke.r"), column("stroke.g"), column("stroke.b"), column("stroke.a")};
        const auto colourOf = [](const float* const (&channels)[4], std::size_t i, float& r, float& g, float& b) {
            if (channels[0] == nullptr || channels[1] == nullptr || channels[2] == nullptr || channels[3] == nullptr || channels[3][i] <= 0.0f) {
                return false;
            }
            r = channels[0][i];
            g = channels[1][i];
            b = channels[2][i];
            return true;
        };

        ctx.save();
        ctx.clip_to_rect(BLRect(originX, originY, pageWidth * scale, pageHeight * scale));
        ctx.set_stroke_width(1.0);
        const ShapeGeometry shapeGeometry(geometry);
        for (const jitnodes::ShapeRange& shape : geometry.shapes()) {
            const BLPath path = shapeGeometry.path(shape, originX, originY, scale);
            if (path.is_empty()) {
                continue;
            }
            float r = 0.35f, g = 0.35f, b = 0.35f;
            if (!colourOf(strokeRgba, shape.first, r, g, b)) {
                colourOf(fillRgba, shape.first, r, g, b);
            }
            ctx.stroke_path(path, BLRgba32(packedColour(r, g, b, 1.0f)));
        }
        ctx.restore();
    }

    void registerRenderNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            const auto info = [](const char* description) {
                jitnodes::NodeTypeInfo result;
                result.description = description;
                result.author = "curvy";
                return result;
            };
            jitnodes::NodeRegistry::instance().registerType(renderNodeType, [] { return std::make_unique<RenderNode>(); },
                                                            info("Draw the shapes with their fills, strokes, opacity and blend into a picture"));
            jitnodes::NodeRegistry::instance().registerType(proxyRenderNodeType, [] { return std::make_unique<ProxyRenderNode>(); },
                                                            info("Draw every shape as a hairline outline, for fast previews"));
        });
    }

}
