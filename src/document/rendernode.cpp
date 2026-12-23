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
        declareString("artboard", "");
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
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            changed = preview_ != geometry;
            preview_ = geometry;
        }
        if (changed) {
            invalidateCook();
        }
    }

    void RenderNode::setArtboards(const std::string& active, const std::vector<std::string>& all) {
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            if (activeArtboard_ == active && artboards_ == all) {
                return;
            }
            activeArtboard_ = active;
            artboards_ = all;
        }
        readNodesChanged();
        invalidateCook();
    }

    std::string RenderNode::activeArtboardName() const {
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        return activeArtboard_;
    }

    void RenderNode::readNodes(std::set<std::string>& names) const {
        for (const std::string& name : {activeArtboardName(), getString("artboard")}) {
            if (!name.empty()) {
                names.insert(name);
            }
        }
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        names.insert(artboards_.begin(), artboards_.end());
    }

    void RenderNode::readNodeRenamed(const std::string& from, const std::string& to) {
        std::string active;
        std::vector<std::string> all;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            active = activeArtboard_ == from ? to : activeArtboard_;
            all = artboards_;
        }
        std::replace(all.begin(), all.end(), from, to);
        setArtboards(active, all);
        if (getString("artboard") == from) {
            setString("artboard", to);
        }
    }

    void RenderNode::stringChanged(const std::string& name) {
        if (name == "artboard") {
            readNodesChanged();
        }
    }

    Artboard RenderNode::activeArtboardIn(const jitnodes::Network* root) const {
        if (root == nullptr) {
            return Artboard();
        }
        const jitnodes::NodeId active = root->findNode(activeArtboardName());
        if (artboards::isArtboard(*root, active)) {
            return artboards::read(*root, active);
        }
        const std::vector<jitnodes::NodeId> all = artboards::idsOf(*root);
        return all.empty() ? Artboard() : artboards::read(*root, all.front());
    }

    jitnodes::Value RenderNode::cookValue(jitnodes::CookContext& context, const std::vector<jitnodes::Value>& inputs) {
        jitnodes::GeometryHandle geometry = inputs.empty() ? nullptr : inputs.front().geometry;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            if (preview_ != nullptr) {
                geometry = preview_;
            }
        }
        const jitnodes::Network* root = context.network;
        while (root != nullptr && root->parent() != nullptr) {
            root = root->parent();
        }

        const jitnodes::RenderView window = renderView();
        jitnodes::Value value;
        if (window.valid()) {
            std::vector<Artboard> pages;
            for (const jitnodes::NodeId id : root != nullptr ? artboards::idsOf(*root) : std::vector<jitnodes::NodeId>()) {
                pages.push_back(artboards::read(*root, id));
            }
            if (pages.empty()) {
                pages.push_back(Artboard());
            }
            value.image = draw(geometry, viewToRender(window), pages, nullptr, root, isolated());
        } else {
            Artboard page = activeArtboardIn(root);
            if (const std::string& wanted = getString("artboard"); !wanted.empty()) {
                const jitnodes::NodeId id = root != nullptr ? root->findNode(wanted) : jitnodes::invalidNodeId;
                if (id == jitnodes::invalidNodeId || !artboards::isArtboard(*root, id)) {
                    throw std::runtime_error(name() + ": there is no artboard named '" + wanted + "'");
                }
                page = artboards::read(*root, id);
            }
            const double scale = std::clamp(double(getFloat("outputScale")), 0.01, 64.0);
            jitnodes::RenderView view;
            view.transform = jitnodes::Matrix2D::translation(-page.rect.x, -page.rect.y).then(jitnodes::Matrix2D::scaling(scale));
            view.width = int(std::ceil(page.rect.w * scale - 1e-6));
            view.height = int(std::ceil(page.rect.h * scale - 1e-6));
            view.transparentPage = page.transparent();
            value.image = draw(geometry, view, {page}, &page.rect, root, isolated());
        }
        setResult(value.image);
        return value;
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::renderAt(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                                  const jitnodes::Network* root, std::uint32_t isolated, const Artboard* page) const {
        const Artboard drawn = page != nullptr ? *page : activeArtboardIn(root);
        return draw(geometry, view, {drawn}, &drawn.rect, root, isolated);
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::draw(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                              const std::vector<Artboard>& pages, const BLRect* clip, const jitnodes::Network* root,
                                                              std::uint32_t isolated) const {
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
        for (const Artboard& page : pages) {
            if (!page.transparent()) {
                ctx.fill_rect(BLRect(originX + page.rect.x * scale, originY + page.rect.y * scale, page.rect.w * scale, page.rect.h * scale),
                              BLRgba32(packedColour(page.background.r, page.background.g, page.background.b, page.background.a)));
            }
        }
        if (geometry != nullptr) {
            const BLRect whole(-originX / scale, -originY / scale, double(view.width) / scale, double(view.height) / scale);
            paintArtwork(ctx, *geometry, clip != nullptr ? *clip : whole, originX, originY, scale, root, isolated);
        }
        ctx.end();
        return std::make_shared<BlendRenderResult>(view, std::move(image));
    }

    void RenderNode::paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY,
                                  double scale, const jitnodes::Network* root, std::uint32_t isolated) const {
        const ArtworkPainter::EffectMap effects = root != nullptr ? ArtworkPainter::effectsOf(*root) : ArtworkPainter::EffectMap();
        std::function<bool(const std::string&)> dimmed;
        if (const std::uint32_t uid = isolated; uid != 0) {
            dimmed = [uid](const std::string& key) {
                const std::vector<std::uint32_t> uids = GraphDocument::uidsOfShapeKey(key);
                return std::find(uids.begin(), uids.end(), uid) == uids.end();
            };
        }
        ArtworkPainter::paint(ctx, geometry, page, originX, originY, scale, effects, dimmed);
    }

    ProxyRenderNode::ProxyRenderNode() : RenderNode(proxyRenderNodeType) {}

    void ProxyRenderNode::paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY,
                                       double scale, const jitnodes::Network*, std::uint32_t) const {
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
        ctx.clip_to_rect(BLRect(originX + page.x * scale, originY + page.y * scale, page.w * scale, page.h * scale));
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
