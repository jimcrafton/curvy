#include "curvy/ui/canvas/canvasview.h"

#include "curvy/document/cameranode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/ui/canvas/lightglyph.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"
#include "curvy/base/units.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>
#include <newui/utils.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace curvy {

    using namespace newui;

    CanvasView::CanvasView() {
        setName("CanvasView");
        setVisible(true);
        setAcceptsFocus(true);
        setWantsTabKey(true);   // newui keeps Tab for focus navigation otherwise; the canvas uses it for the graph and for stepping through shapes
        style().setFocusRing(false);   // the canvas always has the keys; its ring would show as a line in the dock splitter
        onMouseDown.add(this, &CanvasView::handleMouseDown);
        onMouseDblClick.add(this, &CanvasView::handleMouseDoubleClick);
        onKeyDown.add(this, &CanvasView::handleKeyDown);
        onMouseWheel.add(this, &CanvasView::handleMouseWheel);
        topRuler_ = new RulerView(*this, true);
        leftRuler_ = new RulerView(*this, false);
        addChild(topRuler_);   // the canvas owns them (children are destroyed with it)
        addChild(leftRuler_);
        onSizeChanged += [this](View&, const Size&) {
            updateRulers();
            return SyncReturn::Ignored;
        };
    }

    void CanvasView::setPan(float x, float y) {
        centered_ = false;
        panX_ = x;
        panY_ = y;
        style().markDirty();
    }

    void CanvasView::setZoom(float zoom) {
        zoom_ = std::clamp(zoom, kMinZoom, kMaxZoom);
        style().markDirty();
        onZoomChanged(*this);
    }

    BLPoint CanvasView::toDocument(const Point& viewPoint) const {
        const Rect client = getClientBounds();
        return BLPoint((double(viewPoint.x) - client.left() - double(panX_)) / double(zoom_), (double(viewPoint.y) - client.top() - double(panY_)) / double(zoom_));
    }

    BLPoint CanvasView::toView(const BLPoint& documentPoint) const {
        const Rect client = getClientBounds();
        return BLPoint(client.left() + double(panX_) + documentPoint.x * double(zoom_), client.top() + double(panY_) + documentPoint.y * double(zoom_));
    }

    std::optional<ShapeHit> CanvasView::shapeAt(const Point& viewPoint, float tolerancePx) const {
        if (document_ == nullptr || isParallax()) {
            return std::nullopt;
        }
        const jitnodes::GeometryHandle artwork = this->artwork();
        if (artwork == nullptr) {
            return std::nullopt;
        }
        if (const std::optional<ShownLight> light = isCameraView() ? std::nullopt : lightAt(viewPoint)) {
            const std::vector<jitnodes::ShapeRange> shapes = artwork->shapes();
            for (std::size_t s = 0; s < shapes.size(); ++s) {
                if (shapes[s].key == light->key) {
                    return ShapeHit{s, shapes[s].first, light->key};
                }
            }
        }
        const BLPoint at = toDocument(viewPoint);
        return ShapeGeometry(*artwork).hitAt(float(at.x), float(at.y), tolerancePx / zoom_, pickThroughClear_);
    }

    std::vector<ShownLight> CanvasView::shownLights() const {
        std::vector<ShownLight> shown;
        jitnodes::GeometryHandle artwork = shownArtwork();
        if (artwork == nullptr || !lights::any(*artwork)) {
            return shown;
        }
        const bool throughCamera = isCameraView();
        jitnodes::Matrix2D view;
        const BLRectI box = cameraViewBox();
        if (throughCamera) {
            const Camera camera = document_->camera(document_->activeCamera());
            artwork = cameras::parallax(artwork, camera, true);
            view = cameras::view(camera, double(box.w), double(box.h)).then(jitnodes::Matrix2D::translation(double(box.x), double(box.y)));
        }
        for (const lights::Point& light : lights::of(*artwork)) {
            BLPoint at = toView(BLPoint(light.x, light.y));
            if (throughCamera) {
                const auto seen = view.apply(light.x, light.y);
                at = BLPoint(seen.first, seen.second);
            }
            shown.push_back(ShownLight{light.key, at, light.colour, light.depth});
        }
        return shown;
    }

    std::optional<ShownLight> CanvasView::lightAt(const Point& viewPoint) const {
        std::optional<ShownLight> nearest;
        double distance = lightglyph::kReach;
        for (const ShownLight& light : shownLights()) {
            const double away = std::hypot(light.at.x - double(viewPoint.x), light.at.y - double(viewPoint.y));
            if (away <= distance) {
                distance = away;
                nearest = light;
            }
        }
        return nearest;
    }

    void CanvasView::paintLights(BLContext& ctx) {
        for (const ShownLight& light : shownLights()) {
            bool selected = false;
            shapeSelected.syncCallFirst(*this, light.key, selected);
            lightglyph::paint(ctx, light.at, light.colour, selected);
        }
    }

    void CanvasView::paintMeshes(BLContext& ctx) const {
        const jitnodes::GeometryHandle artwork = shownArtwork();
        if (artwork == nullptr || !artwork->hasVertices()) {
            return;
        }
        const ShapeGeometry shapes(*artwork);
        const BLPoint origin = toView(BLPoint(0.0, 0.0));
        ctx.set_stroke_width(1.0);
        for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
            if (shapes.hasMesh(shape)) {
                ctx.stroke_path(shapes.meshOutline(shape, origin.x, origin.y, double(zoom_)), BLRgba32(Theme::argb(Theme::current().textMuted)));
            }
        }
    }

    ShapePart CanvasView::partAt(const ShapeHit& hit, const Point& viewPoint, float tolerancePx) const {
        const jitnodes::GeometryHandle artwork = this->artwork();
        if (artwork == nullptr) {
            return ShapePart::None;
        }
        const BLPoint at = toDocument(viewPoint);
        return ShapeGeometry(*artwork).partAt(hit.shape, float(at.x), float(at.y), tolerancePx / zoom_);
    }

    void CanvasView::zoomAt(const Point& anchor, float newZoom) {
        const BLPoint before = toDocument(anchor);
        zoom_ = std::clamp(newZoom, kMinZoom, kMaxZoom);
        const BLPoint after = toView(before);
        centered_ = false;
        panX_ += float(double(anchor.x) - after.x);
        panY_ += float(double(anchor.y) - after.y);
        style().markDirty();
        onZoomChanged(*this);
    }

    void CanvasView::zoomToFit(float largest) {
        fittedAll_ = false;
        fitted_ = document_ != nullptr ? document_->activeArtboard() : NodeRef();
        fit(largest);
    }

    void CanvasView::zoomToFitAll(float largest) {
        fittedAll_ = true;
        fit(largest);
    }

    void CanvasView::fit(float largest) {
        centered_ = true;
        if (document_ == nullptr) {
            return;
        }
        fittedBox_ = fittedRect();
        constexpr float margin = 40.0f;
        const Rect client = getClientBounds();
        const float availW = client.width() - 2.0f * margin, availH = client.height() - 2.0f * margin;
        if (availW > 0.0f && availH > 0.0f) {
            const BLRect shown = *fittedBox_;
            setZoom((std::min)((std::min)(availW / float(shown.w), availH / float(shown.h)), largest));
        }
        style().markDirty();
    }

    void CanvasView::showBox(const BLBox& box) {
        const BLRect seen = visibleRect();
        if (box.x0 >= seen.x && box.y0 >= seen.y && box.x1 <= seen.x + seen.w && box.y1 <= seen.y + seen.h) {
            return;
        }
        constexpr double kShare = 0.8;   // of the view, at most
        const Rect client = getClientBounds();
        const double w = (std::max)(box.x1 - box.x0, 1e-3), h = (std::max)(box.y1 - box.y0, 1e-3);
        const double most = (std::min)(double(client.width()) / w, double(client.height()) / h) * kShare;
        if (most > 0.0 && most < double(zoom_)) {
            setZoom(float(most));
        }
        setPan(float(client.width() * 0.5 - (box.x0 + box.x1) * 0.5 * double(zoom_)), float(client.height() * 0.5 - (box.y0 + box.y1) * 0.5 * double(zoom_)));
    }

    BLRect CanvasView::fittedRect() const {
        const std::vector<NodeRef> boards = document_->artboards();
        if (!fittedAll_ || boards.empty()) {
            const bool there = std::find(boards.begin(), boards.end(), fitted_) != boards.end();
            return there ? document_->artboard(fitted_).rect : document_->pageRect();
        }
        BLBox around(1e300, 1e300, -1e300, -1e300);
        for (const NodeRef& board : boards) {
            const BLRect rect = document_->artboard(board).rect;
            around.x0 = (std::min)(around.x0, rect.x);
            around.y0 = (std::min)(around.y0, rect.y);
            around.x1 = (std::max)(around.x1, rect.x + rect.w);
            around.y1 = (std::max)(around.y1, rect.y + rect.h);
        }
        return BLRect(around.x0, around.y0, around.x1 - around.x0, around.y1 - around.y0);
    }

    BLRect CanvasView::visibleRect() const {
        const Rect client = getClientBounds();
        const BLPoint corner = toDocument(Point(client.left(), client.top()));
        return BLRect(corner.x, corner.y, double(client.width()) / double(zoom_), double(client.height()) / double(zoom_));
    }

    jitnodes::GeometryHandle CanvasView::artwork() const {
        if (document_ == nullptr) {
            return nullptr;
        }
        const BLRect seen = visibleRect();
        return document_->artworkIn(BLRect(seen.x - seen.w, seen.y - seen.h, 3.0 * seen.w, 3.0 * seen.h));
    }

    // What was fitted is centred (and pinned near the top when it is taller than the view) until the first pan or zoom by hand.
    void CanvasView::centre(const Rect& client) {
        const BLRect page = fittedBox_.value_or(fittedRect());
        const float w = float(page.w) * zoom_, h = float(page.h) * zoom_;
        panX_ = (client.width() - w) * 0.5f - float(page.x) * zoom_;
        panY_ = (h < client.height() - 40.0f ? (client.height() - h) * 0.5f : 20.0f) - float(page.y) * zoom_;
    }

    BLRect CanvasView::inView(const BLRect& rect) const {
        const BLPoint corner = toView(BLPoint(rect.x, rect.y));
        return BLRect(corner.x, corner.y, rect.w * double(zoom_), rect.h * double(zoom_));
    }

    SyncReturn CanvasView::handleMouseWheel(View&, const Point& pt, float delta) {
        if (isCameraView()) {
            return SyncReturn::Handled;
        }
        const float notches = delta / 120.0f;   // 120 per notch, positive away from the user
        const std::uint32_t keys = currentKeyModifiers();
        if ((keys & kmCtrl) != 0) {
            zoomAt(pt, zoom_ * std::pow(1.15f, notches));
        } else if ((keys & kmShift) != 0) {
            panBy(notches * 40.0f, 0.0f);
        } else {
            panBy(0.0f, notches * 40.0f);
        }
        return SyncReturn::Handled;
    }

    void CanvasView::setDocument(SketchDocument* document) {
        document_ = document;
        fitted_ = NodeRef();
        fittedBox_.reset();
        fittedAll_ = false;
        setCameraView(false);
        setParallax(false);
        updateRulers();
    }

    namespace {

        // What a transparent page or picture lies on.
        void paintChecker(BLContext& ctx, const BLRect& box) {
            constexpr double cell = 8.0;
            ctx.save();
            ctx.clip_to_rect(box);
            ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));
            ctx.fill_rect(box);
            ctx.set_fill_style(BLRgba32(0xFFD0D0D0u));
            for (double row = 0.0; row * cell < box.h; row += 1.0) {
                for (double col = std::fmod(row, 2.0); col * cell < box.w; col += 2.0) {
                    ctx.fill_rect(BLRect(box.x + col * cell, box.y + row * cell, cell, cell));
                }
            }
            ctx.restore();
        }

    }

    void CanvasView::paintSheet(BLContext& ctx, const Artboard& artboard) const {
        const BLRect page = inView(artboard.rect);
        const double x = page.x, y = page.y, w = page.w, h = page.h;

        ctx.set_fill_style(BLRgba32(0x40000000u));
        ctx.fill_rect(BLRect(x + 3.0, y + 4.0, w, h));

        if (artboard.transparent()) {
            paintChecker(ctx, page);
        }
        // An opaque artboard is drawn by the render node, into its picture; nothing is painted here.
    }

    namespace {

        // An artboard's name above its frame, in screen pixels.
        constexpr double kNameHeight = 16.0;
        constexpr double kNarrowestNamed = 24.0;
        constexpr float kNameSize = 11.0f;

        void drawLabel(BLContext& ctx, const std::string& text, double x, double baseline, float size, BLRgba32 colour) {
            const Font font = uiFont(size);
            const BLFont* blFont = font.blFont();
            if (blFont != nullptr && blFont->is_valid()) {
                ctx.set_fill_style(colour);
                newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(x, baseline)), *blFont, text);
            }
        }

        BLRect drawButton(BLContext& ctx, const std::string& text, double x, double y, double width) {
            const Theme& theme = Theme::current();
            const BLRect box(x, y, width, 26.0);
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent)));
            ctx.fill_round_rect(BLRoundRect(box.x, box.y, box.w, box.h, 4.0));
            drawLabel(ctx, text, x + 12.0, y + 17.0, 12.0f, BLRgba32(Theme::argb(theme.onAccent)));
            return box;
        }

        // Blend2D draws no dashes of its own.
        void strokeDashed(BLContext& ctx, const BLRect& box, const BLRect& visible) {
            constexpr double dash = 6.0, step = 10.0;
            const auto along = [&](double from, double to, double low, double high, const auto& piece) {
                for (double at = from + (std::max)(0.0, std::floor((low - from) / step)) * step; at < (std::min)(to, high); at += step) {
                    piece(at, (std::min)(at + dash, to));
                }
            };
            for (const double y : {box.y, box.y + box.h}) {
                along(box.x, box.x + box.w, visible.x, visible.x + visible.w, [&](double a, double b) { ctx.stroke_line(BLPoint(a, y), BLPoint(b, y)); });
            }
            for (const double x : {box.x, box.x + box.w}) {
                along(box.y, box.y + box.h, visible.y, visible.y + visible.h, [&](double a, double b) { ctx.stroke_line(BLPoint(x, a), BLPoint(x, b)); });
            }
        }

    }

    void CanvasView::paintArtboardFrame(BLContext& ctx, const Artboard& artboard, const Rect& client) const {
        const Theme& theme = Theme::current();
        const bool active = NodeRef(artboard.node) == document_->activeArtboard();
        const BLRgba32 line(Theme::argb(active ? theme.accent : theme.border));
        const auto around = [this](const BLRect& rect) {
            const BLRect box = inView(rect);
            const double x = std::floor(box.x) - 0.5, y = std::floor(box.y) - 0.5;
            return BLRect(x, y, std::ceil(box.x + box.w) + 0.5 - x, std::ceil(box.y + box.h) + 0.5 - y);
        };
        const BLRect visible(double(client.left()), double(client.top()), double(client.width()), double(client.height()));
        const BLRect frame = around(artboard.rect);
        ctx.save();
        ctx.clip_to_rect(visible);
        ctx.set_stroke_width(1.0);
        ctx.set_stroke_style(line);
        ctx.stroke_rect(frame);
        if (artboard.bleed > 0.0) {
            const BLRect& rect = artboard.rect;
            const double bleed = artboard.bleed;
            strokeDashed(ctx, around(BLRect(rect.x - bleed, rect.y - bleed, rect.w + 2.0 * bleed, rect.h + 2.0 * bleed)), visible);
        }
        if (frame.w >= kNarrowestNamed) {
            ctx.clip_to_rect(BLRect(frame.x, frame.y - kNameHeight, frame.w, kNameHeight));   // a name does not run over the next artboard's
            drawLabel(ctx, objectLabel(document_->node(NodeRef(artboard.node))), frame.x, frame.y - 5.0, kNameSize,
                      BLRgba32(Theme::argb(active ? theme.accent : theme.textMuted)));
        }
        ctx.restore();
    }

    std::optional<NodeRef> CanvasView::artboardNameAt(const Point& viewPoint) const {
        if (document_ == nullptr) {
            return std::nullopt;
        }
        const Font font = uiFont(kNameSize);
        std::vector<NodeRef> boards = document_->artboards();
        std::reverse(boards.begin(), boards.end());
        for (const NodeRef& board : boards) {
            const BLRect frame = inView(document_->artboard(board).rect);
            if (frame.w < kNarrowestNamed || double(viewPoint.y) < frame.y - kNameHeight || double(viewPoint.y) >= frame.y) {
                continue;
            }
            const double width = (std::min)(double(font.measureText(objectLabel(document_->node(board))).width), frame.w);
            if (double(viewPoint.x) >= frame.x && double(viewPoint.x) <= frame.x + width) {
                return board;
            }
        }
        return std::nullopt;
    }

    std::vector<CameraFrame> CanvasView::cameraFrames() const {
        std::vector<CameraFrame> frames;
        if (document_ == nullptr) {
            return frames;
        }
        std::vector<NodeRef> cameras = document_->cameras();
        const auto active = std::find(cameras.begin(), cameras.end(), document_->activeCamera());
        if (active != cameras.end()) {
            std::rotate(cameras.begin(), active, active + 1);
        }
        if (cameras.empty()) {
            return frames;
        }
        // Names that would cover one another are stacked; the artboards' stay where they are.
        std::vector<BLRect> names;
        const Font font = uiFont(kNameSize);
        for (const NodeRef& board : document_->artboards()) {
            const BLRect box = inView(document_->artboard(board).rect);
            const double width = (std::min)(double(font.measureText(objectLabel(document_->node(board))).width), box.w);
            names.push_back(BLRect(box.x, box.y - kNameHeight, width, kNameHeight));
        }
        for (const NodeRef& camera : cameras) {
            std::array<BLPoint, 4> corners = document_->cameraFrame(camera);
            for (BLPoint& corner : corners) {
                corner = toView(corner);
            }
            CameraFrame frame = cameraframe::place(camera, corners, objectLabel(document_->node(camera)));
            BLRect name(frame.corner.x, frame.corner.y - cameraframe::kNameHeight, frame.nameWidth, cameraframe::kNameHeight);
            const auto covers = [&name](const BLRect& other) {
                return name.x < other.x + other.w && other.x < name.x + name.w && name.y < other.y + other.h - 0.5 && other.y < name.y + name.h - 0.5;
            };
            for (std::size_t tries = names.size(); tries > 0 && std::any_of(names.begin(), names.end(), covers); --tries) {
                name.y -= cameraframe::kNameHeight;
                frame.lift += cameraframe::kNameHeight;
            }
            names.push_back(name);
            frames.push_back(std::move(frame));
        }
        return frames;
    }

    std::optional<CameraFrame> CanvasView::cameraAt(const Point& viewPoint) const {
        const BLPoint at(double(viewPoint.x), double(viewPoint.y));
        for (const CameraFrame& frame : cameraFrames()) {
            const CameraPart part = cameraframe::partAt(frame, at, false);
            if (part == CameraPart::Name || (part == CameraPart::Edge && !artboardNameAt(viewPoint).has_value())) {
                return frame;
            }
        }
        return std::nullopt;
    }

    void CanvasView::setCameraView(bool shown) {
        if (cameraView_ == shown) {
            return;
        }
        cameraView_ = shown;
        updateRulers();
        onCameraViewChanged(*this);
    }

    void CanvasView::setEffectsShown(bool shown) {
        if (effectsShown_ == shown) {
            return;
        }
        effectsShown_ = shown;
        style().markDirty();
        onEffectsShownChanged(*this);
    }

    bool CanvasView::isSlowPicture() const {
        return isCameraView() &&
               ((effectsShown_ && !document_->imageEffects().empty()) || document_->camera(document_->activeCamera()).focus.on());
    }

    void CanvasView::setEffectsDraft(bool draft) {
        if (effectsDraft_ != draft) {
            effectsDraft_ = draft;
            style().markDirty();
        }
    }

    void CanvasView::setCameraPixels(RenderPixels pixels) {
        if (cameraPixels_ == pixels) {
            return;
        }
        cameraPixels_ = pixels;
        if (isCameraView()) {
            style().markDirty();
        }
    }

    void CanvasView::setExposure(const jitnodes::ImageHandle& picture, std::uint32_t isolated) {
        if (exposure_ != picture) {
            exposure_ = picture;
            exposureIsolated_ = isolated;
            style().markDirty();
            onExposureChanged(*this);
        }
    }

    void CanvasView::setParallax(bool shown) {
        if (parallax_ == shown) {
            return;
        }
        parallax_ = shown;
        parallaxArtwork_ = nullptr;
        parallaxOf_ = nullptr;
        style().markDirty();
        onParallaxChanged(*this);
    }

    jitnodes::GeometryHandle CanvasView::shownArtwork() const {
        if (document_ == nullptr) {
            return nullptr;
        }
        // A parallax moves what is far from the view into it.
        const jitnodes::GeometryHandle artwork = isParallax() || isCameraView() ? document_->artwork() : this->artwork();
        if (artwork == nullptr || !isParallax()) {
            return artwork;
        }
        // The render node draws again whenever it is handed other geometry, so the same picture has to stay the same handle.
        const Camera camera = document_->camera(document_->activeCamera());
        if (parallaxArtwork_ == nullptr || parallaxOf_ != artwork || parallaxCamera_ != camera) {
            parallaxArtwork_ = cameras::parallax(artwork, camera);
            parallaxOf_ = artwork;
            parallaxCamera_ = camera;
        }
        return parallaxArtwork_;
    }

    BLRectI CanvasView::cameraViewBox() const {
        constexpr double margin = 20.0;
        const Rect client = getClientBounds();
        if (document_ == nullptr || !document_->activeCamera().valid()) {
            return BLRectI(0, 0, 0, 0);
        }
        const BLSizeI size = document_->outputSize(document_->activeCamera());
        const double fit = (std::min)((double(client.width()) - 2.0 * margin) / double(size.w), (double(client.height()) - 2.0 * margin) / double(size.h));
        const int w = (std::max)(1, int(std::lround(double(size.w) * fit))), h = (std::max)(1, int(std::lround(double(size.h) * fit)));
        return BLRectI(int(std::lround(double(client.left()) + (double(client.width()) - w) * 0.5)),
                       int(std::lround(double(client.top()) + (double(client.height()) - h) * 0.5)), w, h);
    }

    void CanvasView::paintCameraView(BLContext& ctx) {
        const NodeRef ref = document_->activeCamera();
        const Camera camera = document_->camera(ref);
        const BLRectI box = cameraViewBox();
        const BLRect area(box.x, box.y, box.w, box.h);
        if (camera.artboard.transparent() || camera.outside == CameraOutside::Transparent) {
            paintChecker(ctx, area);
        }
        std::uint32_t isolated = 0u;
        isolatedUid.syncCallFirst(*this, isolated);
        const bool half = effectsDraft_ && isSlowPicture();
        const int width = half ? (std::max)(1, box.w / 2) : box.w, height = half ? (std::max)(1, box.h / 2) : box.h;
        const BLImage& picture = exposure_ != nullptr && exposureIsolated_ == isolated
                                     ? cameraPicture_.finished(*document_, exposure_, effectsShown_)
                                     : cameraPicture_.at(*document_, ref, width, height, isolated, effectsShown_, cameraPixels_);
        if (picture.is_empty()) {
            ctx.set_fill_style(camera.artboard.background.toBLRgba32());
            ctx.fill_rect(area);
        } else {
            ctx.blit_image(area, picture);
        }
        const std::uint32_t tone = Theme::current().objectMode;
        ctx.set_stroke_width(1.0);
        ctx.set_stroke_style(BLRgba32(Theme::argb(tone)));
        ctx.stroke_rect(BLRect(area.x - 0.5, area.y - 0.5, area.w + 1.0, area.h + 1.0));
        drawLabel(ctx, objectLabel(document_->node(ref)), area.x, area.y - 5.0, kNameSize, BLRgba32(Theme::argb(tone)));
    }

    void CanvasView::paintNoRenderer(BLContext& ctx, const Rect& client) {
        const BLRect page = inView(document_->pageRect());
        const double x = page.x, y = page.y, w = page.w, h = page.h;
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.clip_to_rect(BLRect(double(client.left()), double(client.top()), double(client.width()), double(client.height())));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface)));
        for (const NodeRef& board : document_->artboards()) {
            ctx.fill_rect(inView(document_->artboard(board).rect));
        }
        ctx.fill_rect(page);
        const double left = x + (std::max)(16.0, (std::min)(w * 0.5 - 150.0, 80.0));
        const double top = y + (std::max)(24.0, (std::min)(h * 0.5 - 40.0, 80.0));
        drawLabel(ctx, "There is no render node, so nothing is displayed.", left, top, 14.0f, BLRgba32(Theme::argb(theme.textPrimary)));
        drawLabel(ctx, "The graph still works. Add one to see and edit the artwork here.", left, top + 20.0, 12.0f, BLRgba32(Theme::argb(theme.textMuted)));
        createRenderButton_ = drawButton(ctx, "Create Render node", left, top + 36.0, 150.0);
        createProxyButton_ = drawButton(ctx, "Create Proxy Renderer", left + 162.0, top + 36.0, 170.0);
        ctx.restore();
    }

    void CanvasView::paintRenderError(BLContext& ctx, const Rect& client, const std::string& message) const {
        const BLRect page = inView(document_->pageRect());
        const double x = page.x, y = page.y;
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.clip_to_rect(BLRect(double(client.left()), double(client.top()), double(client.width()), double(client.height())));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface)));
        ctx.fill_rect(page);
        drawLabel(ctx, "The render node could not draw:", x + 16.0, y + 28.0, 13.0f, BLRgba32(Theme::argb(theme.textPrimary)));
        drawLabel(ctx, message.substr(0, message.find('\n')), x + 16.0, y + 48.0, 12.0f, BLRgba32(Theme::argb(theme.textMuted)));
        ctx.restore();
    }

    void CanvasView::paintRender(BLContext& ctx, const Rect& client) {
        createRenderButton_.reset();
        createProxyButton_.reset();
        const jitnodes::NodeId id = document_->rendererNode();
        auto* renderer = id != jitnodes::invalidNodeId ? dynamic_cast<jitnodes::RendererNode*>(&document_->network().node(id)) : nullptr;
        if (renderer == nullptr) {
            if (document_->graphIsEmpty()) {
                // A document with only artboards has nothing to draw and no reason to complain: each blank one is its background colour. The
                // render node is made with the first layer.
                for (const NodeRef& board : document_->artboards()) {
                    const Artboard artboard = document_->artboard(board);
                    ctx.set_fill_style(artboard.background.toBLRgba32());
                    ctx.fill_rect(inView(artboard.rect));
                }
                return;
            }
            paintNoRenderer(ctx, client);
            return;
        }

        if (auto* full = dynamic_cast<RenderNode*>(renderer)) {
            std::uint32_t isolated = 0u;
            isolatedUid.syncCallFirst(*this, isolated);
            full->setIsolated(isolated);
            // A node shown on purpose (Display Node on a layer) goes through the document's renderer as if it were wired in.
            const jitnodes::NodeId shown = document_->network().displayNode();
            const bool geometryShown = shown != jitnodes::invalidNodeId && document_->network().hasNode(shown) &&
                                       document_->network().node(shown).outputType() == jitnodes::PortType::geometry;
            full->setPreview(geometryShown || isParallax() ? shownArtwork() : nullptr);
        }

        jitnodes::RenderView window;
        window.transform = jitnodes::Matrix2D::scaling(double(zoom_)).then(jitnodes::Matrix2D::translation(double(panX_), double(panY_)));
        window.width = (std::max)(1, int(std::ceil(client.width())));
        window.height = (std::max)(1, int(std::ceil(client.height())));
        renderer->setView(window);

        jitnodes::ImageHandle picture;
        try {
            shownArtwork();   // the texts that came into view get their outlines
            picture = document_->network().cookImage(id);
        } catch (const std::exception& problem) {
            paintRenderError(ctx, client, problem.what());
            return;
        }
        const auto* blend = dynamic_cast<const BlendRenderResult*>(picture.get());
        if (blend == nullptr) {
            return;
        }
        // The picture was drawn at its own transform; the window's differs by a move and a small zoom, so it is placed with the inverse of that.
        const jitnodes::Matrix2D place = picture->drawnAt().fromWindow(window).inverse();
        ctx.save();
        ctx.clip_to_rect(BLRect(double(client.left()), double(client.top()), double(client.width()), double(client.height())));
        ctx.translate(double(client.left()), double(client.top()));
        ctx.apply_transform(BLMatrix2D(place.a, place.b, place.c, place.d, place.e, place.f));
        ctx.set_pattern_quality(BL_PATTERN_QUALITY_BILINEAR);
        ctx.blit_image(BLPointI(0, 0), blend->image());
        ctx.restore();
    }

    SyncReturn CanvasView::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        if (RootView* root = rootView()) {
            root->setFocusedSubView(this);
        }
        if (document_ != nullptr && (createRenderButton_ || createProxyButton_)) {
            const auto inside = [&](const std::optional<BLRect>& box) {
                return box && double(pt.x) >= box->x && double(pt.x) <= box->x + box->w && double(pt.y) >= box->y && double(pt.y) <= box->y + box->h;
            };
            const bool full = inside(createRenderButton_), proxy = inside(createProxyButton_);
            if (full || proxy) {
                try {
                    document_->createRenderNode(proxy);
                } catch (const std::exception&) {
                }
                style().markDirty();
                return SyncReturn::Handled;
            }
        }
        return filterPress(pt, buttons, keys) ? SyncReturn::Handled : SyncReturn::Ignored;
    }

    SyncReturn CanvasView::handleMouseDoubleClick(View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        return filterDoubleClick(pt, buttons, keys) ? SyncReturn::Handled : SyncReturn::Ignored;
    }

    bool CanvasView::filterPress(const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        return onPressFilter.syncCallFirst(*this, pt, buttons, keys).handled();
    }

    bool CanvasView::filterDoubleClick(const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        return onDoubleClickFilter.syncCallFirst(*this, pt, buttons, keys).handled();
    }

    bool CanvasView::isTraceSheetActive() {
        bool active = false;
        traceSheetActive.syncCallFirst(*this, active);
        return active;
    }

    SyncReturn CanvasView::handleKeyDown(View&, std::uint32_t keyMask, int, int, std::uint32_t vkCode) {
        return filterKey(keyMask, vkCode) ? SyncReturn::Handled : SyncReturn::Ignored;
    }

    bool CanvasView::filterKey(std::uint32_t keyMask, std::uint32_t vkCode) {
        return onKeyFilter.syncCallFirst(*this, keyMask, vkCode).handled();
    }

    void CanvasView::setRulersVisible(bool visible) {
        if (visible != rulersVisible_) {
            rulersVisible_ = visible;
            updateRulers();
        }
    }

    void CanvasView::setGuidePreview(const std::optional<GuidePreview>& preview) {
        guidePreview_ = preview;
        style().markDirty();
    }

    void CanvasView::setOriginPreview(const std::optional<BLPoint>& at) {
        originPreview_ = at;
        style().markDirty();
    }

    rulers::Region CanvasView::rulerAt(const Point& viewPoint) const {
        const Rect client = getClientBounds();
        return rulers::regionAt(viewPoint.x - client.left(), viewPoint.y - client.top(), rulersVisible_ && !isCameraView() && document_ != nullptr);
    }

    std::optional<std::size_t> CanvasView::guideAt(const Point& viewPoint, float tolerancePx) const {
        if (document_ == nullptr || !document_->guidesVisible() || rulerAt(viewPoint) != rulers::Region::None) {
            return std::nullopt;
        }
        const BLPoint at = toDocument(viewPoint);
        std::optional<std::size_t> best;
        double bestDistance = double(tolerancePx);
        const std::vector<Guide>& guides = document_->guides();
        for (std::size_t i = 0; i < guides.size(); ++i) {
            const double distance = std::abs((guides[i].vertical ? at.x : at.y) - guides[i].position) * double(zoom_);
            if (distance <= bestDistance) {
                bestDistance = distance;
                best = i;
            }
        }
        return best;
    }

    double CanvasView::snap(double value, bool vertical, float tolerancePx) const {
        if (document_ == nullptr || !document_->guidesVisible()) {
            return value;
        }
        double result = value;
        double bestDistance = double(tolerancePx);
        for (const Guide& guide : document_->guides()) {
            const double distance = std::abs(value - guide.position) * double(zoom_);
            if (guide.vertical == vertical && distance <= bestDistance) {
                bestDistance = distance;
                result = guide.position;
            }
        }
        return result;
    }

    void CanvasView::paintGuides(BLContext& ctx, const Rect& client) const {
        if (!document_->guidesVisible() && !guidePreview_ && !originPreview_) {
            return;
        }
        const double left = double(client.left()), top = double(client.top());
        const double right = left + double(client.width()), bottom = top + double(client.height());
        const auto line = [&](const Guide& guide, bool locked) {
            const BLPoint at = toView(guide.vertical ? BLPoint(guide.position, 0.0) : BLPoint(0.0, guide.position));
            ctx.set_stroke_width(1.0);
            ctx.set_stroke_style(BLRgba32(locked ? 0x9000B7EBu : 0xFF00B7EBu));
            if (guide.vertical) {
                ctx.stroke_line(BLPoint(std::floor(at.x) + 0.5, top), BLPoint(std::floor(at.x) + 0.5, bottom));
            } else {
                ctx.stroke_line(BLPoint(left, std::floor(at.y) + 0.5), BLPoint(right, std::floor(at.y) + 0.5));
            }
        };
        ctx.save();
        ctx.clip_to_rect(BLRect(left, top, right - left, bottom - top));
        if (document_->guidesVisible()) {
            const std::vector<Guide>& guides = document_->guides();
            for (std::size_t i = 0; i < guides.size(); ++i) {
                if (!guidePreview_ || guidePreview_->replaces != i) {
                    line(guides[i], document_->guidesLocked());
                }
            }
        }
        if (guidePreview_) {
            line(guidePreview_->guide, false);
        }
        if (originPreview_) {
            ctx.set_stroke_style(BLRgba32(Theme::argb(Theme::current().accent)));
            const BLPoint at = toView(*originPreview_);
            ctx.stroke_line(BLPoint(std::floor(at.x) + 0.5, top), BLPoint(std::floor(at.x) + 0.5, bottom));
            ctx.stroke_line(BLPoint(left, std::floor(at.y) + 0.5), BLPoint(right, std::floor(at.y) + 0.5));
        }
        ctx.restore();
    }

    void CanvasView::paintGrid(BLContext& ctx, const Rect& client) {
        double step = 0.0;
        gridStep.syncCallFirst(*this, step);
        const double zoom = double(zoom_);
        if (!std::isfinite(step) || !(step > 0.0) || !(zoom > 0.0)) {
            return;
        }
        // Lines too close to tell apart: every 5th, 10th, 50th ... of them.
        constexpr double kClosest = 8.0;
        for (bool five = true; step * zoom < kClosest; five = !five) {
            step *= five ? 5.0 : 2.0;
        }
        const double left = double(client.left()), top = double(client.top());
        const double width = double(client.width()), height = double(client.height());
        const BLPoint zero = toView(document_->rulerZero());
        const double apart = step * zoom;
        const BLRgba32 colour(Theme::argb(Theme::current().textMuted, 80));
        for (double x = zero.x + std::ceil((left - zero.x) / apart) * apart; x < left + width; x += apart) {
            ctx.fill_rect(BLRect(std::floor(x), top, 1.0, height), colour);
        }
        for (double y = zero.y + std::ceil((top - zero.y) / apart) * apart; y < top + height; y += apart) {
            ctx.fill_rect(BLRect(left, std::floor(y), width, 1.0), colour);
        }
    }

    void CanvasView::updateRulers() {
        const bool show = rulersVisible_ && !isCameraView() && document_ != nullptr;
        const Size size = bounds().size();
        constexpr float t = rulers::kThickness;
        topRuler_->setBounds(Rect(t, 0.0f, (std::max)(0.0f, size.width - t), t));
        leftRuler_->setBounds(Rect(0.0f, t, t, (std::max)(0.0f, size.height - t)));
        topRuler_->setVisible(show);
        leftRuler_->setVisible(show);
        style().markDirty();
    }

    void CanvasView::setPointer(const Point& viewPoint, std::optional<CursorKind> toolCursor) {
        pointer_ = viewPoint;
        topRuler_->setMarker(viewPoint.x);
        leftRuler_->setMarker(viewPoint.y);
        CursorKind kind = toolCursor.value_or(CursorKind::Arrow);
        if (!toolCursor.has_value() && document_ != nullptr && !document_->guidesLocked()) {
            if (const std::optional<std::size_t> hit = guideAt(viewPoint)) {
                kind = document_->guides()[*hit].vertical ? CursorKind::SizeWE : CursorKind::SizeNS;
            }
        }
        if (cursor().kind() != kind) {
            cursor().setCursorKind(kind);
        }
    }

    void CanvasView::paintDocument(BLContext& ctx, const Rect& client) {
        if (centered_) {
            centre(client);
        }
        std::vector<Artboard> boards;
        for (const NodeRef& board : document_->artboards()) {
            boards.push_back(document_->artboard(board));
        }
        for (const Artboard& board : boards) {
            paintSheet(ctx, board);
        }
        paintRender(ctx, client);
        paintMeshes(ctx);
        for (const Artboard& board : boards) {
            paintArtboardFrame(ctx, board, client);
        }
        const std::vector<CameraFrame> frames = cameraFrames();
        for (auto frame = frames.rbegin(); frame != frames.rend(); ++frame) {
            const bool active = frame->camera == document_->activeCamera();
            cameraframe::paint(ctx, *frame, active ? Theme::current().textMuted : Theme::current().border, false);
        }
        const TraceLayer& trace = document_->trace();
        if (!trace.empty() || !trace.images().empty() || isTraceSheetActive()) {
            trace.paintSheet(ctx, BLRect(client.left(), client.top(), client.width(), client.height()));
        }
        trace.paintImages(ctx, toView(BLPoint(0.0, 0.0)), double(zoom_));
        bool rigByTool = false;
        traceRigByTool.syncCallFirst(*this, rigByTool);
        trace.paint(ctx, toView(BLPoint(0.0, 0.0)), double(zoom_), !rigByTool);
        paintGrid(ctx, client);
        paintGuides(ctx, client);
    }

    void CanvasView::paint(BLContext& ctx) {
        const auto started = std::chrono::steady_clock::now();
        const Rect client = getClientBounds();
        ctx.set_fill_style(newui::UIColorManager::colorFor(newui::UIColorRole::ContentBackground).toBLRgba32());
        ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        const bool throughCamera = isCameraView();
        if (throughCamera) {
            createRenderButton_.reset();
            createProxyButton_.reset();
            paintCameraView(ctx);
            paintLights(ctx);
        } else {
            if (document_ != nullptr) {
                paintDocument(ctx, client);
                paintLights(ctx);
            }
            onPaintTop(*this, ctx);
        }
        if (document_ != nullptr && rulersVisible_ && !throughCamera) {
            ctx.set_fill_style(BLRgba32(Theme::argb(Theme::current().slot)));
            ctx.fill_rect(BLRect(client.left(), client.top(), rulers::kThickness, rulers::kThickness));
        }
        lastPaintMillis_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    }

}
