#include "curvy/ui/panels/sideviewpanel.h"

#include "curvy/base/units.h"
#include "curvy/base/utf8.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/widgets/numberscrubber.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kInset = 8.0;          // from the drawing's edges to the range's ends
        constexpr double kTop = 28.0;           // above it: the picked plane's name
        constexpr double kBottom = 10.0;
        constexpr float kGrabPixels = 6.0f;
        constexpr double kSnapPixels = 5.0;     // a plane this near the artboard's goes onto it
        constexpr float kClickPixels = 3.0f;    // a press that moves less is a click
        constexpr double kMinFocal = 50.0;      // what a drag of the field of view stops at
        constexpr double kMaxFocal = 20000.0;
        constexpr std::size_t kCameraRows = 3;
        constexpr double kMostHazed = 0.85;     // of a plane's colour, so a layer can still be told from the next

        constexpr float kPad = 8.0f;
        constexpr float kGap = 6.0f;
        constexpr float kLine = 24.0f;
        constexpr float kRule = 9.0f;
        constexpr float kChip = 14.0f;
        constexpr float kFieldWidth = 84.0f;
        constexpr float kIndent = 12.0f;

        BLRgba32 colour(std::uint32_t rgb, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(rgb, alpha)); }

        template <typename T>
        T* find(View& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("SideViewPanel: sideViewPanel.newui has no ") + name);
            }
            return found;
        }

        const char* stepName(const std::string& param) {
            return param == "depth" ? "Layer Depth" : param == "distance" ? "Camera Distance" : param == "focus" ? "Focus" : "Focal Length";
        }

        const char* paramOf(SideView::Grab grab) {
            return grab == SideView::Grab::Plane    ? "depth"
                   : grab == SideView::Grab::Camera ? "distance"
                   : grab == SideView::Grab::Focus  ? "focus"
                                                    : "focal";
        }

        double kept(const std::string& param, double points) {
            return param == "depth" ? points : (std::max)(points, 1.0);
        }
    }

    // ---- the drawing ----

    SideView::SideView(SketchDocument& document, SelectionModel& selection) : document_(document), selection_(selection), session_(document) {
        setName("sideDepths");
        setVisible(true);
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0) {
                return SyncReturn(SyncReturn::Ignored);
            }
            press(pt);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseMove, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            if (pressed_ != Grab::None && (buttons & mbmLeftButton) == 0) {
                release();
            }
            if (pressed_ != Grab::None) {
                move(pt, keys);
                return SyncReturn(SyncReturn::Handled);
            }
            const Grab under = grabAt(pt);
            const CursorKind kind = under == Grab::None ? CursorKind::Arrow : under == Grab::Focal ? CursorKind::SizeNS : CursorKind::SizeWE;
            if (cursor().kind() != kind) {
                cursor().setCursorKind(kind);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            if (pressed_ == Grab::None) {
                return SyncReturn(SyncReturn::Ignored);
            }
            release();
            return SyncReturn(SyncReturn::Handled);
        });
    }

    std::optional<Camera> SideView::camera() const {
        const NodeRef active = document_.activeCamera();
        return active.valid() ? std::optional<Camera>(document_.camera(active)) : std::nullopt;
    }

    BLRect SideView::area() const {
        const Rect client = getClientBounds();
        return BLRect(double(client.left()) + kInset, double(client.top()) + kTop, (std::max)(1.0, double(client.width()) - 2.0 * kInset),
                      (std::max)(1.0, double(client.height()) - kTop - kBottom));
    }

    double SideView::middle() const {
        const BLRect box = area();
        return box.y + box.h * 0.5;
    }

    double SideView::halfSeen(const Camera& camera, double depth) const {
        const BLSizeI size = document_.outputSize(document_.activeCamera());
        const double atArtboard = double(size.h) * 0.5 / cameras::view(camera, size.w, size.h).scaleY();
        return atArtboard * (std::max)(0.0, camera.distance + depth) / camera.distance;
    }

    SideView::Range SideView::range() const {
        if (frozen_) {
            return *frozen_;
        }
        Range range;
        const std::optional<Camera> now = camera();
        if (!now) {
            return range;
        }
        double low = -now->distance, high = 0.0;
        for (const DepthPlane& plane : depthPlanes(document_)) {
            low = (std::min)(low, plane.total);
            high = (std::max)(high, plane.total);
        }
        if (now->haze.on) {
            high = (std::max)(high, now->haze.start - now->distance);
        }
        if (now->focus.on()) {
            high = (std::max)(high, now->focus.distance - now->distance);
        }
        const double span = high - low;   // at least the camera's distance, so above 0
        range.low = low - span * 0.08;
        range.high = high + span * 0.12;
        range.rise = area().h * 0.46 / (std::max)(halfSeen(*now, range.high), now->artboard.rect.h * 0.5);
        return range;
    }

    std::uint32_t SideView::toneOf(const DepthPlane& plane) const {
        const std::optional<Camera> now = camera();
        if (!now || !cameras::sees(*now, plane.total)) {
            return Theme::current().border;
        }
        const double amount = now->haze.amountAt(now->distance + plane.total) * kMostHazed;
        const auto mixed = [&](int shift, float haze) {
            const double own = double((plane.colour >> shift) & 255u);
            return std::uint32_t(std::lround(own + (double(haze) * 255.0 - own) * amount)) << shift;
        };
        return mixed(16, now->haze.colour.r) | mixed(8, now->haze.colour.g) | mixed(0, now->haze.colour.b);
    }

    std::optional<std::array<double, 2>> SideView::sharpDepths() const {
        const std::optional<Camera> now = camera();
        if (!now || !now->focus.on()) {
            return std::nullopt;
        }
        const BLSizeI size = document_.outputSize(document_.activeCamera());
        const std::array<double, 2> range = now->focus.sharpRange(0.5 / cameras::view(*now, double(size.w), double(size.h)).scaleX());
        return std::array<double, 2>{range[0] - now->distance, range[1] - now->distance};
    }

    double SideView::xOf(double depth) const {
        const Range now = range();
        const BLRect box = area();
        return box.x + (depth - now.low) / (now.high - now.low) * box.w;
    }

    double SideView::depthAt(double x) const {
        const Range now = range();
        const BLRect box = area();
        return now.low + (x - box.x) / box.w * (now.high - now.low);
    }

    BLPoint SideView::cameraPoint() const {
        const std::optional<Camera> now = camera();
        return BLPoint(xOf(now ? -now->distance : 0.0), middle());
    }

    BLPoint SideView::edgeAt(double depth) const {
        const std::optional<Camera> now = camera();
        return BLPoint(xOf(depth), middle() - (now ? halfSeen(*now, depth) * range().rise : 0.0));
    }

    double SideView::stepped(double value, bool coarse) const {
        const Range now = range();
        const double scale = units::displayScale(Quantity::Length, document_.units(), double(document_.ppi()));
        const double perPixel = (now.high - now.low) / area().w * scale;   // displayed units
        double step = (std::min)(1.0, std::pow(10.0, std::ceil(std::log10((std::max)(perPixel, 1e-6)))));
        step *= coarse ? 10.0 : 1.0;
        return std::round(value * scale / step) * step / scale;
    }

    NodeRef SideView::pickedPlane() const {
        const NodeRef primary = selection_.primary();
        if (!primary.valid() || !document_.hasNode(primary)) {
            return NodeRef();
        }
        return objecttree::asContainer(document_.node(primary)) != nullptr ? primary : selection_.enclosing(primary);
    }

    SideView::Grab SideView::grabAt(const Point& at, NodeRef* plane) const {
        const std::optional<Camera> now = camera();
        if (!now) {
            return Grab::None;
        }
        const double x = double(at.x), y = double(at.y);
        const BLPoint eye = cameraPoint();
        if (x >= eye.x - 20.0 && x <= eye.x + 6.0 && std::fabs(y - eye.y) <= 12.0) {
            return Grab::Camera;
        }
        const BLRect box = area();
        const bool onFocus = now->focus.on() && std::fabs(xOf(now->focus.distance - now->distance) - x) <= double(kGrabPixels);
        if (onFocus && y > box.y + box.h) {
            return Grab::Focus;
        }
        if (y >= box.y - 14.0 && y <= box.y + box.h) {
            const Range placed = range();
            const NodeRef picked = pickedPlane();
            double nearest = double(kGrabPixels);
            NodeRef found;
            for (const DepthPlane& each : depthPlanes(document_)) {
                const double away = std::fabs(box.x + (each.total - placed.low) / (placed.high - placed.low) * box.w - x);
                // Of planes at one depth the picked one, else the topmost layer.
                if (away < nearest - 0.01 || (found.valid() && each.node == picked && away <= nearest + 0.01)) {
                    nearest = away;
                    found = each.node;
                }
            }
            if (found.valid()) {
                if (plane != nullptr) {
                    *plane = found;
                }
                return Grab::Plane;
            }
            if (onFocus) {
                return Grab::Focus;
            }
        }
        const double depth = depthAt(x);
        if (depth > -now->distance && std::fabs(std::fabs(y - middle()) - (middle() - edgeAt(depth).y)) <= double(kGrabPixels)) {
            return Grab::Focal;
        }
        return Grab::None;
    }

    void SideView::press(const Point& at) {
        session_.cancel();
        pressedNode_ = NodeRef();
        pressed_ = document_.isLocked() ? Grab::None : grabAt(at, &pressedNode_);
        pressAt_ = at;
        refused_ = false;
        if (pressed_ == Grab::Plane) {
            selection_.set(pressedNode_);
        } else if (pressed_ != Grab::None) {
            pressedNode_ = document_.activeCamera();
        }
    }

    void SideView::move(const Point& at, std::uint32_t keys) {
        const char* const param = paramOf(pressed_);
        if (refused_) {
            return;
        }
        if (!session_.active()) {
            if (std::fabs(at.x - pressAt_.x) < kClickPixels && std::fabs(at.y - pressAt_.y) < kClickPixels) {
                return;
            }
            const Range placed = range();
            if (!session_.begin(pressedNode_, param)) {
                refused_ = true;
                onMessage(*this, session_.message());
                return;
            }
            frozen_ = placed;
            around_ = 0.0;
            for (const DepthPlane& plane : depthPlanes(document_)) {
                if (plane.node == pressedNode_) {
                    around_ = plane.total - plane.depth;
                }
            }
        }
        const bool coarse = (keys & kmShift) != 0;
        const double moved = depthAt(double(at.x)) - depthAt(double(pressAt_.x));
        double value = session_.start();
        if (pressed_ == Grab::Plane) {
            value = stepped(value + moved, coarse);
            if ((keys & kmCtrl) == 0 && std::fabs(xOf(value + around_) - xOf(0.0)) < kSnapPixels) {
                value = -around_;
            }
        } else if (pressed_ == Grab::Camera) {
            value = (std::max)(1.0, stepped(value - moved, coarse));
        } else if (pressed_ == Grab::Focus) {
            value = (std::max)(1.0, stepped(value + moved, coarse));
            const double distance = camera()->distance;
            double nearest = (keys & kmCtrl) == 0 ? kSnapPixels : 0.0;
            const double wanted = xOf(value - distance);
            const auto snap = [&](double depth) {
                if (distance + depth >= 1.0 && std::fabs(xOf(depth) - wanted) < nearest) {
                    nearest = std::fabs(xOf(depth) - wanted);
                    value = distance + depth;
                }
            };
            snap(0.0);
            for (const DepthPlane& plane : depthPlanes(document_)) {
                snap(plane.total);
            }
        } else {
            const double eye = cameraPoint().x;
            const auto slope = [&](const Point& p) {
                return (std::max)(3.0, std::fabs(double(p.y) - middle())) / (std::max)(4.0, double(p.x) - eye);
            };
            value = std::clamp(stepped(value * slope(pressAt_) / slope(at), coarse), kMinFocal, kMaxFocal);
        }
        if (value != session_.value() && !session_.preview(value)) {
            refused_ = true;
            onMessage(*this, session_.message());
        }
        style().markDirty();
    }

    void SideView::release() {
        const char* const param = paramOf(pressed_);
        pressed_ = Grab::None;
        frozen_.reset();
        session_.commit(stepName(param));
        style().markDirty();
    }

    const std::vector<SideView::Extent>& SideView::extents(const std::vector<DepthPlane>& planes) {
        const jitnodes::GeometryHandle artwork = document_.artwork();
        const bool same = artwork == extentsOf_ && planes.size() == extents_.size() &&
                          std::equal(planes.begin(), planes.end(), extents_.begin(),
                                     [](const DepthPlane& plane, const Extent& extent) { return plane.node == extent.node; });
        if (!same) {
            std::vector<NodeRef> nodes;
            nodes.reserve(planes.size());
            for (const DepthPlane& plane : planes) {
                nodes.push_back(plane.node);
            }
            const std::vector<std::optional<BLBox>> boxes = document_.itemBoxes(nodes);
            extents_.clear();
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                extents_.push_back({nodes[i], boxes[i]});
            }
            extentsOf_ = artwork;
        }
        return extents_;
    }

    void SideView::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        const BLRect all(client.left(), client.top(), client.width(), client.height());
        ctx.clip_to_rect(all);
        ctx.set_fill_style(colour(theme.bgCanvas));
        ctx.fill_rect(all);
        const std::optional<Camera> now = document_.isLocked() ? std::nullopt : camera();
        if (!now || client.width() < 1.0f || client.height() < 1.0f) {
            ctx.restore();
            return;
        }
        const BLRect box = area();
        const double floor = box.y + box.h, mid = middle();
        const Range placed = range();
        const auto across = [&](double depth) { return box.x + (depth - placed.low) / (placed.high - placed.low) * box.w; };
        const BLPoint eye = cameraPoint();
        const BLPoint end = edgeAt(placed.high);
        const double below = 2.0 * mid - end.y;

        BLPath wedge;
        wedge.move_to(eye);
        wedge.line_to(end);
        wedge.line_to(end.x, below);
        wedge.close();
        ctx.fill_path(wedge, colour(theme.objectMode, 31));
        ctx.set_stroke_width(1.0);
        ctx.stroke_line(eye, end, colour(theme.objectMode));
        ctx.stroke_line(eye, BLPoint(end.x, below), colour(theme.objectMode));

        if (now->haze.on) {
            const double start = (std::max)(across(now->haze.start - now->distance), eye.x), right = box.x + box.w;
            const auto part = [](float v) { return std::uint32_t(std::lround(v * 255.0f)); };
            const std::uint32_t haze = (part(now->haze.colour.r) << 16) | (part(now->haze.colour.g) << 8) | part(now->haze.colour.b);
            constexpr int kSteps = 24;
            for (int i = 0; i < kSteps; ++i) {
                const double from = start + (right - start) * i / kSteps, to = start + (right - start) * (i + 1) / kSteps;
                const double amount = now->haze.amountAt(now->distance + placed.low + ((from + to) * 0.5 - box.x) / box.w * (placed.high - placed.low));
                ctx.fill_rect(BLRect(from, box.y, to - from, box.h), colour(haze, std::uint32_t(std::lround(amount * 110.0))));
            }
            ctx.stroke_line(start, box.y, start, floor, colour(haze));
            const Font font = uiFont(*this, 10.0f);
            const BLFont* face = font.blFont();
            if (face != nullptr && face->is_valid()) {
                const std::string text = "Haze";
                const double x = (std::min)(start + 4.0, right - double(font.measureText(text).width));
                ctx.set_fill_style(colour(theme.textMuted));
                ctx.fill_utf8_text(pixelSnappedText(ctx, BLPoint(x, floor - 3.0)), *face, text.c_str(), text.size());
            }
        }

        if (const std::optional<std::array<double, 2>> sharp = sharpDepths()) {
            const double right = box.x + box.w, at = across(now->focus.distance - now->distance);
            const double from = std::clamp(across((*sharp)[0]), eye.x, right);
            const double to = (*sharp)[1] < placed.high ? std::clamp(across((*sharp)[1]), from, right) : right;
            ctx.fill_rect(BLRect(from, box.y, to - from, box.h), colour(theme.textPrimary, 30));
            ctx.stroke_line(at, box.y, at, floor, colour(theme.textPrimary));
            ctx.fill_triangle(at, floor + 1.0, at - 5.0, floor + 9.0, at + 5.0, floor + 9.0, colour(theme.textPrimary));
            const Font font = uiFont(*this, 10.0f);
            const BLFont* face = font.blFont();
            if (face != nullptr && face->is_valid()) {
                const std::string text = "Focus";
                const double x = (std::min)(at + 4.0, right - double(font.measureText(text).width));
                ctx.set_fill_style(colour(theme.textMuted));
                ctx.fill_utf8_text(pixelSnappedText(ctx, BLPoint(x, box.y + 10.0)), *face, text.c_str(), text.size());
            }
        }

        const double artboard = across(0.0);
        for (double y = box.y; y < floor; y += 6.0) {
            ctx.stroke_line(artboard, y, artboard, (std::min)(y + 3.0, floor), colour(theme.accent));
        }

        const std::vector<DepthPlane> planes = depthPlanes(document_);
        const std::vector<Extent>& drawn = extents(planes);
        const NodeRef picked = pickedPlane();
        const double centreY = now->centreInDocument().y;
        const auto paintPlane = [&](std::size_t i) {
            const DepthPlane& plane = planes[i];
            const double x = across(plane.total);
            const std::uint32_t tone = toneOf(plane);
            ctx.set_stroke_width(1.0);
            ctx.stroke_line(x, box.y, x, floor, colour(tone, 140));
            if (drawn[i].box) {
                const double top = std::clamp(mid + (drawn[i].box->y0 - centreY) * placed.rise, box.y, floor - 3.0);
                const double bottom = std::clamp(mid + (drawn[i].box->y1 - centreY) * placed.rise, top + 3.0, floor);
                ctx.set_stroke_width(plane.node == picked ? 6.0 : 4.0);
                ctx.stroke_line(x, top, x, bottom, colour(tone));
            }
        };
        std::optional<std::size_t> last;
        for (std::size_t i = planes.size(); i-- > 0;) {   // the top layer over the others, the picked one over all
            if (planes[i].node == picked) {
                last = i;
            } else {
                paintPlane(i);
            }
        }
        if (last) {
            paintPlane(*last);
            const Font font = uiFont(*this, 10.0f);
            const BLFont* face = font.blFont();
            if (face != nullptr && face->is_valid()) {
                const std::string& name = planes[*last].label;
                const double width = double(font.measureText(name).width);
                const double x = (std::max)(box.x, (std::min)(across(planes[*last].total) - width * 0.5, box.x + box.w - width));
                ctx.set_fill_style(colour(theme.textPrimary));
                ctx.fill_utf8_text(pixelSnappedText(ctx, BLPoint(x, box.y - 10.0)), *face, name.c_str(), name.size());
            }
        }

        BLPath body;
        body.move_to(eye.x - 17.0, eye.y - 7.0);
        body.line_to(eye.x - 5.0, eye.y - 7.0);
        body.line_to(eye.x - 5.0, eye.y - 3.0);
        body.line_to(eye.x + 1.0, eye.y - 7.0);
        body.line_to(eye.x + 1.0, eye.y + 7.0);
        body.line_to(eye.x - 5.0, eye.y + 3.0);
        body.line_to(eye.x - 5.0, eye.y + 7.0);
        body.line_to(eye.x - 17.0, eye.y + 7.0);
        body.close();
        ctx.fill_path(body, colour(theme.objectMode));
        ctx.restore();
    }

    // ---- the panel ----

    SideViewPanel::SideViewPanel(SketchDocument& document, SelectionModel& selection)
        : Panel("sideView", "Side view"), document_(document), selection_(selection), scrub_(document) {
        View* loaded = Bundle::instance().loadView("sideViewPanel");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("SideViewPanel: Resources/sideViewPanel.newui did not load");
        }
        body().addChild(content_);
        box_ = find<SubView>(*content_, "sideViewPanelBox");
        parallax_ = find<Button>(*content_, "sideParallax");
        drawing_ = find<SubView>(*content_, "sideDrawing");
        values_ = find<SubView>(*content_, "sideValues");
        more_ = find<Label>(*content_, "sideMore");
        for (SubView* each : {content_, box_, drawing_, values_}) {
            each->setLayout(nullptr);
        }
        more_->setTextRole("MutedText");
        parallax_->setToggleButton(true);
        view_ = new SideView(document, selection);
        drawing_->addChild(view_);

        connect(parallax_->onClick, [this](Control&) {
            onParallaxAsked(*this, parallax_->isChecked());
            return SyncReturn::Handled;
        });
        connect(view_->onMessage, [this](SideView&, const std::string& message) {
            onMessage(*this, message);
            return SyncReturn::Handled;
        });
        connect(document_.onGraphChanged, [this](GraphDocument&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(document_.onActiveCameraChanged, [this](SketchDocument&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(document_.onTimeMoved, [this](GraphDocument&) {
            if (!collapsed() && !document_.isLocked() && !rows_.empty()) {
                showValues(depthPlanes(document_), true);
                view_->style().markDirty();
            }
            return SyncReturn::Ignored;
        });
        connect(selection_.onChanged, [this](Model&) {
            view_->style().markDirty();
            return SyncReturn::Ignored;
        });
        connect(onCollapsedChanged, [this](Panel&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(body().onSizeChanged, [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        });
        refresh();
        setPreferredBodyHeight((std::min)(kMostHeight, kDrawingHeight + 4.0f * kLine + 2.0f * kPad));
    }

    void SideViewPanel::setParallaxShown(bool shown) {
        parallax_->setChecked(shown);
    }

    void SideViewPanel::refresh() {
        if (collapsed() || document_.isLocked()) {
            return;
        }
        const NodeRef camera = document_.activeCamera();
        const std::vector<DepthPlane> planes = camera.valid() ? depthPlanes(document_) : std::vector<DepthPlane>();
        rebuildRows(camera, planes);
        showValues(planes, false);
        view_->style().markDirty();
    }

    void SideViewPanel::rebuildRows(const NodeRef& camera, const std::vector<DepthPlane>& planes) {
        const std::size_t count = (std::min)(planes.size(), kMostRows);
        const std::size_t before = unlisted_;
        unlisted_ = planes.size() - count;
        bool same = rows_.size() == (camera.valid() ? count + kCameraRows : 0) && before == unlisted_;
        if (same && camera.valid()) {
            same = rows_[0].node == camera;
            for (std::size_t i = 0; same && i < count; ++i) {
                same = rows_[i + kCameraRows].node == planes[i].node && rows_[i + kCameraRows].level == planes[i].level;
            }
        }
        if (same) {
            return;
        }
        for (Row& row : rows_) {
            for (View* view : {static_cast<View*>(row.key), static_cast<View*>(row.chip), static_cast<View*>(row.caption), static_cast<View*>(row.field)}) {
                if (view != nullptr) {
                    view->free();
                }
            }
        }
        rows_.clear();
        if (camera.valid()) {
            makeRow(camera, "distance", "Distance", 0, false);
            makeRow(camera, "focal", "Focal", 0, false);
            makeRow(camera, "focus", "Focus", 0, false);
            for (std::size_t i = 0; i < count; ++i) {
                makeRow(planes[i].node, "depth", "Depth" + std::to_string(i), planes[i].level, true);
            }
        }
        more_->setText(std::to_string(unlisted_) + " more are not listed");
        const float height = 2.0f * kPad + kLine + 2.0f * kGap + kDrawingHeight + valuesHeight();
        setPreferredBodyHeight((std::min)(height, kMostHeight));
        layoutParts();
    }

    void SideViewPanel::makeRow(const NodeRef& node, const std::string& param, const std::string& name, int level, bool chip) {
        Row row;
        row.node = node;
        row.param = param;
        row.level = level;
        row.key = new KeyDiamond();
        row.key->setName("sideKey" + name);
        values_->addChild(row.key);
        if (chip) {
            row.chip = new Label();
            row.chip->setText("\xE2\x96\xA0");   // U+25A0
            row.chip->setTextAlignment(TextAlignment::Left);
            values_->addChild(row.chip);
        }
        row.caption = new Label();
        row.caption->setName("sideCaption" + name);
        row.caption->setTextAlignment(TextAlignment::Left);
        values_->addChild(row.caption);
        row.field = new TextField();
        row.field->setName("side" + name);
        row.field->caret().setColor(Theme::current().textColor());
        values_->addChild(row.field);
        rows_.push_back(row);
        bindRow(rows_.size() - 1);
    }

    void SideViewPanel::bindRow(std::size_t at) {
        Row& row = rows_[at];
        connect(row.key->onClicked, [this, at](KeyDiamond&) {
            const NodeRef node = rows_[at].node;
            const std::string param = rows_[at].param;
            if (document_.hasNode(node) && keyStateOf(document_, node, param).has_value()) {
                try {
                    document_.toggleGraphKey(node, param);
                } catch (const std::exception& problem) {
                    onMessage(*this, problem.what());
                }
            }
            return SyncReturn::Handled;
        });
        connect(row.field->onReturnPressed, [this, at](TextField&) {
            commit(at);
            return SyncReturn::Handled;
        });
        NumberScrubber* scrubber = NumberScrubber::attach(*row.caption, 1.0, -1e9, 1e9);
        connect(scrubber->onBegin, [this, at](NumberScrubber&, double& value) {
            scrubRefused_ = false;
            if (!scrub_.begin(rows_[at].node, rows_[at].param)) {
                onMessage(*this, scrub_.message());
                return SyncReturn(SyncReturn::Ignored);
            }
            value = units::toDisplay(scrub_.start(), Quantity::Length, document_.units(), double(document_.ppi()));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(scrubber->onChange, [this, at](NumberScrubber&, double value) {
            const double points = value / units::displayScale(Quantity::Length, document_.units(), double(document_.ppi()));
            if (!scrubRefused_ && !scrub_.preview(kept(rows_[at].param, points))) {
                scrubRefused_ = true;
                onMessage(*this, scrub_.message());
            }
            return SyncReturn::Handled;
        });
        connect(scrubber->onEnd, [this, at](NumberScrubber&, bool) {
            scrub_.commit(stepName(rows_[at].param));
            return SyncReturn::Handled;
        });
    }

    std::string SideViewPanel::numberText(double points) const {
        return units::number(units::toDisplay(points, Quantity::Length, document_.units(), double(document_.ppi())), 3);
    }

    std::string SideViewPanel::fieldText(const Row& row) {
        return paramFieldText(document_, row.node, row.param, [this](double points) { return numberText(points); });
    }

    void SideViewPanel::showValues(const std::vector<DepthPlane>& planes, bool keepFocused) {
        const NodeRef active = document_.activeCamera();
        if (!active.valid()) {
            return;
        }
        const Camera camera = document_.camera(active);
        const Theme& theme = Theme::current();
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            Row& row = rows_[i];
            if (!document_.hasNode(row.node)) {
                continue;
            }
            if (!keepFocused || !row.field->isFocused()) {
                row.field->setText(utf8ToUtf16(fieldText(row)));
            }
            showKeyState(*row.key, document_, row.node, row.param);
            showEditTarget(*row.key, nullptr, document_, row.node, row.param);
            colourParamField(*row.field, driveOf(document_, row.node, row.param));
            if (row.chip == nullptr) {
                row.caption->setText(row.param == "distance" ? "Camera distance" : row.param == "focus" ? "Focus distance" : "Focal length");
                row.caption->setTextColor(colour(theme.textPrimary));
                continue;
            }
            const DepthPlane& plane = planes[i - kCameraRows];
            const bool seen = cameras::sees(camera, plane.total);
            Font font;
            font.setStrikeThrough(!seen);
            row.caption->style().setFont(font);
            row.caption->setText(plane.label);
            row.caption->setTextColor(colour(seen ? theme.textPrimary : theme.textMuted));
            row.chip->setTextColor(colour(seen ? plane.colour : theme.border));
        }
    }

    float SideViewPanel::valuesHeight() const {
        return rows_.empty() ? 0.0f : float(rows_.size()) * kLine + kRule + (unlisted_ > 0 ? kLine : 0.0f);
    }

    void SideViewPanel::layoutParts() {
        const Rect own = body().bounds();
        const float inner = (std::max)(own.width() - 2.0f * kPad, 60.0f);
        const float button = parallax_->desiredSize().height;
        const float fixed = 2.0f * kPad + button + 2.0f * kGap + valuesHeight();
        const float drawing = (std::max)(kDrawingHeight, own.height() - fixed);
        const float height = fixed + drawing;
        const Rect all(0.0f, 0.0f, own.width(), height);
        content_->setBounds(all);
        box_->setBounds(all);
        body().setContentSize(Size(own.width(), height));
        float y = kPad;
        parallax_->setBounds(Rect(kPad, y, (std::min)(parallax_->desiredSize().width, inner), button));
        y += button + kGap;
        drawing_->setBounds(Rect(kPad, y, inner, drawing));
        view_->setBounds(Rect(0.0f, 0.0f, inner, drawing));
        y += drawing + kGap;
        values_->setBounds(Rect(kPad, y, inner, valuesHeight()));

        y = 0.0f;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            Row& row = rows_[i];
            if (i == kCameraRows) {
                y += kRule;
            }
            row.key->setBounds(Rect(0.0f, y, KeyDiamond::kWidth, kLine - 4.0f));
            float x = KeyDiamond::kWidth + 2.0f + float((std::min)(row.level, 6)) * kIndent;
            if (row.chip != nullptr) {
                row.chip->setBounds(Rect(x, y, kChip, kLine - 4.0f));
                x += kChip;
            }
            row.caption->setBounds(Rect(x, y, (std::max)(inner - kFieldWidth - x - 4.0f, 20.0f), kLine - 4.0f));
            row.field->setBounds(Rect(inner - kFieldWidth, y, kFieldWidth, kLine - 4.0f));
            y += kLine;
        }
        more_->setVisible(unlisted_ > 0);
        more_->setBounds(Rect(KeyDiamond::kWidth + 2.0f, y, inner - KeyDiamond::kWidth - 2.0f, kLine - 4.0f));
    }

    void SideViewPanel::commit(std::size_t at) {
        if (at >= rows_.size() || !document_.hasNode(rows_[at].node)) {
            return;
        }
        const Row row = rows_[at];
        const std::string text = utf16ToUtf8(row.field->text());
        if (text != fieldText(row)) {   // unchanged text: parsing it back would round the stored value
            std::string refused;
            const auto parse = [this, &row](const std::string& typed, double& points) {
                if (!units::parseQuantity(typed, Quantity::Length, document_.units(), double(document_.ppi()), points)) {
                    return false;
                }
                points = kept(row.param, points);
                return true;
            };
            try {
                refused = document_.itemLocked(row.node) ? document_.itemLabel(row.node) + " is locked"
                                                         : applyParamText(document_, row.node, row.param, text, parse);
            } catch (const std::exception& problem) {
                refused = problem.what();
            }
            if (!refused.empty()) {
                onMessage(*this, refused);
            }
        }
        refresh();
    }

    const SideViewPanel::Row* SideViewPanel::rowOf(const NodeRef& node, const std::string& param) const {
        const auto found = std::find_if(rows_.begin(), rows_.end(), [&](const Row& row) { return row.node == node && row.param == param; });
        return found != rows_.end() ? &*found : nullptr;
    }

    std::vector<NodeRef> SideViewPanel::listed() const {
        std::vector<NodeRef> nodes;
        for (const Row& row : rows_) {
            if (row.param == "depth") {
                nodes.push_back(row.node);
            }
        }
        return nodes;
    }

    std::string SideViewPanel::value(const NodeRef& node, const std::string& param) const {
        const Row* row = rowOf(node, param);
        return row != nullptr ? utf16ToUtf8(row->field->text()) : std::string();
    }

    bool SideViewPanel::setValue(const NodeRef& node, const std::string& param, const std::string& text) {
        const Row* row = rowOf(node, param);
        if (row == nullptr) {
            return false;
        }
        row->field->setText(utf8ToUtf16(text));
        commit(std::size_t(row - rows_.data()));
        return true;
    }

    Label* SideViewPanel::caption(const NodeRef& node, const std::string& param) const {
        const Row* row = rowOf(node, param);
        return row != nullptr ? row->caption : nullptr;
    }

    KeyDiamond* SideViewPanel::keyDiamond(const NodeRef& node, const std::string& param) const {
        const Row* row = rowOf(node, param);
        return row != nullptr ? row->key : nullptr;
    }

    void SideViewPanel::themeChanged() {
        Panel::themeChanged();
        refresh();
    }

}
