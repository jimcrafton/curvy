#include "curvy/document/rendernode.h"

#include "curvy/document/artworkpainter.h"
#include "curvy/document/graphdocument.h"
#include "curvy/document/shapegeometry.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

namespace curvy {

    namespace {

        constexpr int maxRenderSide = 16384;
        constexpr std::uint32_t pasteboardColour = 0xFF535353u;

        std::uint32_t packedColour(float r, float g, float b, float a) {
            const auto byte = [](float v) { return std::uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return (byte(a) << 24) | (byte(r) << 16) | (byte(g) << 8) | byte(b);
        }

        // `geometry` with its points turned by `turn`; its widths, radii and colours stay.
        jitnodes::GeometryHandle turned(const jitnodes::GeometryHandle& geometry, const jitnodes::Matrix2D& turn) {
            if (geometry == nullptr || geometry->pointCount() == 0 || !geometry->hasPointAttrib("x")) {
                return geometry;
            }
            auto copy = std::make_shared<jitnodes::Geometry>(*geometry);
            float* x = copy->x();
            float* y = copy->y();
            for (std::size_t i = 0; i < copy->pointCount(); ++i) {
                const auto at = turn.apply(double(x[i]), double(y[i]));
                x[i] = float(at.first);
                y[i] = float(at.second);
            }
            return copy;
        }

    }

    BLSizeI outputSizeOf(const jitnodes::Node& render, const Artboard& artboard) {
        double width = std::round(double(render.getFloat("outputWidth")));
        double height = std::round(double(render.getFloat("outputHeight")));
        if (width < 1.0 && height < 1.0) {
            const double scale = std::clamp(double(render.getFloat("outputScale")), 0.01, 64.0);
            width = std::ceil(artboard.rect.w * scale - 1e-6);
            height = std::ceil(artboard.rect.h * scale - 1e-6);
        } else if (width < 1.0) {
            width = std::round(height * artboard.rect.w / artboard.rect.h);
        } else if (height < 1.0) {
            height = std::round(width * artboard.rect.h / artboard.rect.w);
        }
        return BLSizeI(int(std::clamp(width, 1.0, 1e6)), int(std::clamp(height, 1.0, 1e6)));
    }

    float HighlightBoost::factorAt(float brightest) const {
        const float start = std::clamp(threshold, 0.0f, 0.99f);
        return std::exp2(gain * std::clamp((brightest - start) / (1.0f - start), 0.0f, 1.0f));
    }

    HighlightBoost highlightBoostOf(jitnodes::Network& network, jitnodes::NodeId render) {
        if (render == jitnodes::invalidNodeId || !network.hasNode(render) || !network.node(render).hasFloat("highlightGain")) {
            return HighlightBoost();
        }
        return {network.paramValue(render, "highlightThreshold"), network.paramValue(render, "highlightGain")};
    }

    bool BlendRenderResult::readFloatPixels(jitnodes::FloatImage& out) const {
        if (!boost_.on()) {
            return RenderResult::readFloatPixels(out);
        }
        jitnodes::Image pixels;
        if (!readPixels(pixels)) {
            return false;
        }
        std::array<float, 256> light{}, raised{};   // of a level of an opaque pixel
        for (std::size_t i = 0; i < light.size(); ++i) {
            light[i] = jitnodes::FloatImage::srgbToLinear(float(i) / 255.0f);
            raised[i] = boost_.factorAt(light[i]);
        }
        out.width = pixels.width;
        out.height = pixels.height;
        out.linear = true;
        out.rgba.assign(pixels.pixels.size() * 4u, 0.0f);
        for (std::size_t i = 0; i < pixels.pixels.size(); ++i) {
            const std::uint32_t px = pixels.pixels[i], alpha = px >> 24;
            const std::array<std::uint32_t, 3> bytes = {(px >> 16) & 255u, (px >> 8) & 255u, px & 255u};
            float* to = out.rgba.data() + i * 4u;
            if (alpha == 0u) {
                continue;
            }
            to[3] = float(alpha) / 255.0f;
            if (alpha == 255u) {
                const float factor = raised[(std::max)({bytes[0], bytes[1], bytes[2]})];
                for (std::size_t c = 0; c < 3; ++c) {
                    to[c] = light[bytes[c]] * factor;
                }
                continue;
            }
            for (std::size_t c = 0; c < 3; ++c) {
                to[c] = jitnodes::FloatImage::srgbToLinear(float(bytes[c]) / float(alpha));
            }
            const float factor = boost_.factorAt((std::max)({to[0], to[1], to[2]})) * to[3];
            for (std::size_t c = 0; c < 3; ++c) {
                to[c] *= factor;
            }
        }
        return true;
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
        declareString("source", "");
        declareFloat("outputScale", 1.0f);
        tagParam("outputScale", "min:0.01");
        tagParam("outputScale", "max:64");
        for (const char* side : {"outputWidth", "outputHeight"}) {
            declareFloat(side, 0.0f);
            tagParam(side, "min:0");
            tagParam(side, "max:" + std::to_string(maxRenderSide));
        }
        const HighlightBoost usual;
        declareFloat("highlightThreshold", usual.threshold);
        tagParam("highlightThreshold", "min:0");
        tagParam("highlightThreshold", "max:0.99");
        tagParam("highlightThreshold", "unit:0.01");
        declareFloat("highlightGain", usual.gain);
        tagParam("highlightGain", "min:0");
        tagParam("highlightGain", "max:10");
        tagParam("highlightGain", "unit:0.01");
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

    void RenderNode::setSheets(const std::string& active, const std::vector<std::string>& all, const std::string& camera) {
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            if (activeArtboard_ == active && artboards_ == all && activeCamera_ == camera) {
                return;
            }
            activeArtboard_ = active;
            artboards_ = all;
            activeCamera_ = camera;
        }
        readNodesChanged();
        invalidateCook();
    }

    std::string RenderNode::activeArtboardName() const {
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        return activeArtboard_;
    }

    std::string RenderNode::activeCameraName() const {
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        return activeCamera_;
    }

    void RenderNode::readNodes(std::set<std::string>& names) const {
        for (const std::string& name : {activeArtboardName(), activeCameraName(), getString("source")}) {
            if (!name.empty()) {
                names.insert(name);
            }
        }
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        names.insert(artboards_.begin(), artboards_.end());
    }

    void RenderNode::readNodeRenamed(const std::string& from, const std::string& to) {
        std::string active;
        std::string camera;
        std::vector<std::string> all;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            active = activeArtboard_ == from ? to : activeArtboard_;
            camera = activeCamera_ == from ? to : activeCamera_;
            all = artboards_;
        }
        std::replace(all.begin(), all.end(), from, to);
        setSheets(active, all, camera);
        if (getString("source") == from) {
            setString("source", to);
        }
    }

    void RenderNode::stringChanged(const std::string& name) {
        if (name == "source") {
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
            const std::string& wanted = getString("source");
            const jitnodes::NodeId source = root != nullptr ? root->findNode(wanted.empty() ? activeCameraName() : wanted) : jitnodes::invalidNodeId;
            if (root != nullptr && cameras::isCamera(*root, source)) {
                const Camera camera = cameras::read(*root, source);
                const BLSizeI size = outputSizeOf(*this, camera.artboard);
                value.image = renderCamera(geometry, camera, size.w, size.h, root, isolated());
                setResult(value.image);
                return value;
            }
            Artboard page = activeArtboardIn(root);
            if (!wanted.empty()) {
                if (root == nullptr || !artboards::isArtboard(*root, source)) {
                    throw std::runtime_error(name() + ": there is no artboard or camera named '" + wanted + "'");
                }
                page = artboards::read(*root, source);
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

    void RenderNode::checkSize(int width, int height) const {
        if (width <= 0 || height <= 0 || width > maxRenderSide || height > maxRenderSide) {
            throw std::runtime_error(name() + ": cannot render a " + std::to_string(width) + " x " + std::to_string(height) + " picture");
        }
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::renderCamera(const jitnodes::GeometryHandle& geometry, const Camera& camera, int width,
                                                                      int height, const jitnodes::Network* root, std::uint32_t isolated) const {
        checkSize(width, height);
        jitnodes::RenderView view;
        view.transform = cameras::view(camera, double(width), double(height));
        view.width = width;
        view.height = height;
        view.transparentPage = camera.artboard.transparent() || camera.outside == CameraOutside::Transparent;

        const Artboard& board = camera.artboard;
        const BLRgba32 background(packedColour(board.background.r, board.background.g, board.background.b, board.background.a));
        BLImage image(width, height, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        if (camera.outside == CameraOutside::Background) {
            ctx.fill_all(background);
        } else {
            const jitnodes::Matrix2D& m = view.transform;
            const auto corner = [&](double x, double y) {
                const auto at = m.apply(x, y);
                return BLPoint(at.first, at.second);
            };
            const BLRect& r = board.rect;
            const BLPoint sheet[4] = {corner(r.x, r.y), corner(r.x + r.w, r.y), corner(r.x + r.w, r.y + r.h), corner(r.x, r.y + r.h)};
            if (camera.outside == CameraOutside::Pasteboard) {
                ctx.fill_all(BLRgba32(pasteboardColour));
            }
            ctx.fill_polygon(sheet, 4, background);
        }
        if (geometry != nullptr) {
            // The painters only move and scale, so a turn goes into the points and the rest of the view into the origin and the scale.
            const double scale = view.transform.scaleX();
            const jitnodes::Matrix2D& m = view.transform;
            const jitnodes::Matrix2D turn{m.a / scale, m.b / scale, m.c / scale, m.d / scale, 0.0, 0.0};
            const jitnodes::GeometryHandle placed = cameras::parallax(geometry, camera);
            const jitnodes::GeometryHandle drawn = turn.isTranslateScale(1e-12) ? placed : turned(placed, turn);
            const BLRect whole(-m.e / scale, -m.f / scale, double(width) / scale, double(height) / scale);
            paintArtwork(ctx, *drawn, whole, m.e, m.f, scale, root, isolated);
        }
        ctx.end();
        return std::make_shared<BlendRenderResult>(view, std::move(image), boost());
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::draw(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                              const std::vector<Artboard>& pages, const BLRect* clip, const jitnodes::Network* root,
                                                              std::uint32_t isolated) const {
        checkSize(view.width, view.height);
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
        return std::make_shared<BlendRenderResult>(view, std::move(image), boost());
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
