#include "curvy/ui/canvas/canvasview.h"

#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"
#include "curvy/base/units.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/rootview.h>

#include <windows.h>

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
        if (document_ == nullptr) {
            return std::nullopt;
        }
        const jitnodes::GeometryHandle artwork = document_->artwork();
        if (artwork == nullptr) {
            return std::nullopt;
        }
        const BLPoint at = toDocument(viewPoint);
        if (at.x < 0.0 || at.y < 0.0 || at.x > double(document_->pageWidth()) || at.y > double(document_->pageHeight())) {
            return std::nullopt;   // the artwork is clipped to the page, so what lies beyond it is not drawn and cannot be clicked
        }
        return ShapeGeometry(*artwork).hitAt(float(at.x), float(at.y), tolerancePx / zoom_);
    }

    ShapePart CanvasView::partAt(const ShapeHit& hit, const Point& viewPoint, float tolerancePx) const {
        const jitnodes::GeometryHandle artwork = document_ != nullptr ? document_->artwork() : nullptr;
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
        centered_ = true;
        if (document_ == nullptr) {
            return;
        }
        constexpr float margin = 40.0f;
        const Rect client = getClientBounds();
        const float availW = client.width() - 2.0f * margin, availH = client.height() - 2.0f * margin;
        if (availW > 0.0f && availH > 0.0f) {
            const float fit = (std::min)(availW / document_->pageWidth(), availH / document_->pageHeight());
            setZoom((std::min)(fit, largest));
        }
        style().markDirty();
    }

    // The page is centred (and pinned near the top when it is taller than the view) until the first pan or zoom by hand.
    void CanvasView::centre(const Rect& client) {
        const float w = document_->pageWidth() * zoom_, h = document_->pageHeight() * zoom_;
        panX_ = (client.width() - w) * 0.5f;
        panY_ = h < client.height() - 40.0f ? (client.height() - h) * 0.5f : 20.0f;
    }

    SyncReturn CanvasView::handleMouseWheel(View&, const Point& pt, float delta) {
        const float notches = delta / 120.0f;   // WM_MOUSEWHEEL: 120 per notch, positive away from the user
        if ((::GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            zoomAt(pt, zoom_ * std::pow(1.15f, notches));
        } else if ((::GetKeyState(VK_SHIFT) & 0x8000) != 0) {
            panBy(notches * 40.0f, 0.0f);
        } else {
            panBy(0.0f, notches * 40.0f);
        }
        return SyncReturn::Handled;
    }

    void CanvasView::setDocument(SketchDocument* document) {
        document_ = document;
        updateRulers();
    }

    void CanvasView::paintPage(BLContext& ctx, const Rect& client) const {
        const double w = double(document_->pageWidth()) * double(zoom_), h = double(document_->pageHeight()) * double(zoom_);
        const double x = double(client.left()) + double(panX_);
        const double y = double(client.top()) + double(panY_);

        ctx.set_fill_style(BLRgba32(0x40000000u));
        ctx.fill_rect(BLRect(x + 3.0, y + 4.0, w, h));

        if (document_->pageTransparent()) {
            constexpr double cell = 8.0;
            ctx.save();
            ctx.clip_to_rect(BLRect(x, y, w, h));
            ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));
            ctx.fill_rect(BLRect(x, y, w, h));
            ctx.set_fill_style(BLRgba32(0xFFD0D0D0u));
            for (double row = 0.0; row * cell < h; row += 1.0) {
                for (double col = std::fmod(row, 2.0); col * cell < w; col += 2.0) {
                    ctx.fill_rect(BLRect(x + col * cell, y + row * cell, cell, cell));
                }
            }
            ctx.restore();
        }
        // An opaque page is the render node's own colour, drawn into its picture; nothing is painted here.
    }

    namespace {

        void drawLabel(BLContext& ctx, const std::string& text, double x, double baseline, float size, BLRgba32 colour) {
            const Font font = uiFont(size);
            const BLFont* blFont = font.blFont();
            if (blFont != nullptr && blFont->is_valid()) {
                ctx.set_fill_style(colour);
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baseline)), *blFont, text.c_str(), text.size());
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

    }

    void CanvasView::paintNoRenderer(BLContext& ctx, const Rect& client) {
        const double x = double(client.left()) + double(panX_), y = double(client.top()) + double(panY_);
        const double w = double(document_->pageWidth()) * double(zoom_), h = double(document_->pageHeight()) * double(zoom_);
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.clip_to_rect(BLRect(double(client.left()), double(client.top()), double(client.width()), double(client.height())));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface)));
        ctx.fill_rect(BLRect(x, y, w, h));
        const double left = x + (std::max)(16.0, (std::min)(w * 0.5 - 150.0, 80.0));
        const double top = y + (std::max)(24.0, (std::min)(h * 0.5 - 40.0, 80.0));
        drawLabel(ctx, "There is no render node, so nothing is displayed.", left, top, 14.0f, BLRgba32(Theme::argb(theme.textPrimary)));
        drawLabel(ctx, "The graph still works. Add one to see and edit the artwork here.", left, top + 20.0, 12.0f, BLRgba32(Theme::argb(theme.textMuted)));
        createRenderButton_ = drawButton(ctx, "Create Render node", left, top + 36.0, 150.0);
        createProxyButton_ = drawButton(ctx, "Create Proxy Renderer", left + 162.0, top + 36.0, 170.0);
        ctx.restore();
    }

    void CanvasView::paintRenderError(BLContext& ctx, const Rect& client, const std::string& message) const {
        const double x = double(client.left()) + double(panX_), y = double(client.top()) + double(panY_);
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.clip_to_rect(BLRect(double(client.left()), double(client.top()), double(client.width()), double(client.height())));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface)));
        ctx.fill_rect(BLRect(x, y, double(document_->pageWidth()) * double(zoom_), double(document_->pageHeight()) * double(zoom_)));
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
            if (document_->network().nodeCount() == 0) {
                // A document with an empty graph has nothing to draw and no reason to complain: the blank page is the page colour. The render node
                // is made with the first layer.
                const double x = double(client.left()) + double(panX_), y = double(client.top()) + double(panY_);
                ctx.set_fill_style(document_->pageColor().toBLRgba32());
                ctx.fill_rect(BLRect(x, y, double(document_->pageWidth()) * double(zoom_), double(document_->pageHeight()) * double(zoom_)));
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
            full->setPreview(geometryShown ? document_->artwork() : nullptr);
        }

        jitnodes::RenderView window;
        window.transform = jitnodes::Matrix2D::scaling(double(zoom_)).then(jitnodes::Matrix2D::translation(double(panX_), double(panY_)));
        window.width = (std::max)(1, int(std::ceil(client.width())));
        window.height = (std::max)(1, int(std::ceil(client.height())));
        renderer->setView(window);

        jitnodes::ImageHandle picture;
        try {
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
        return rulers::regionAt(viewPoint.x - client.left(), viewPoint.y - client.top(), rulersVisible_ && document_ != nullptr);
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

    void CanvasView::updateRulers() {
        const bool show = rulersVisible_ && document_ != nullptr;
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

    void CanvasView::paint(BLContext& ctx) {
        const auto started = std::chrono::steady_clock::now();
        const Rect client = getClientBounds();
        ctx.set_fill_style(newui::UIColorManager::colorFor(newui::UIColorRole::ContentBackground).toBLRgba32());
        ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        if (document_ != nullptr) {
            if (centered_) {
                centre(client);
            }
            paintPage(ctx, client);
            paintRender(ctx, client);
            const TraceLayer& trace = document_->trace();
            if (!trace.empty() || !trace.images().empty() || isTraceSheetActive()) {
                trace.paintSheet(ctx, BLRect(client.left(), client.top(), client.width(), client.height()));
            }
            trace.paintImages(ctx, toView(BLPoint(0.0, 0.0)), double(zoom_));
            bool rigByTool = false;
            traceRigByTool.syncCallFirst(*this, rigByTool);
            trace.paint(ctx, toView(BLPoint(0.0, 0.0)), double(zoom_), !rigByTool);
            paintGuides(ctx, client);
        }
        onPaintTop(*this, ctx);
        if (document_ != nullptr && rulersVisible_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(Theme::current().slot)));
            ctx.fill_rect(BLRect(client.left(), client.top(), rulers::kThickness, rulers::kThickness));
        }
        lastPaintMillis_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    }

}
