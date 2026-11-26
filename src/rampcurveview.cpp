#include "curvy/rampcurveview.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/uicolormanager.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {

        BLRgba32 roleColor(UIColorRole role) {
            return UIColorManager::colorFor(role).toBLRgba32();
        }

    }

    RampPainter::Frame RampPainter::frameFor(const RampModel& model, double left, double top, double width, double height) {
        Frame frame{left, top, width, height, 0.0, 1.0, 0.0, 1.0};
        for (const jitnodes::RampPoint& point : model.points()) {
            frame.positionLow = std::min(frame.positionLow, double(point.pos));
            frame.positionHigh = std::max(frame.positionHigh, double(point.pos));
            frame.valueLow = std::min(frame.valueLow, double(point.value));
            frame.valueHigh = std::max(frame.valueHigh, double(point.value));
        }
        return frame;
    }

    void RampPainter::paint(BLContext& ctx, const RampModel& model, const Frame& frame, bool showPoints, bool showGrid, double pointRadius) {
        ctx.save();
        ctx.clip_to_rect(BLRect(frame.left - 1.0, frame.top - 1.0, frame.width + 2.0, frame.height + 2.0));
        if (showGrid) {
            ctx.set_stroke_style(roleColor(UIColorRole::TitleBackground));
            ctx.set_stroke_width(1.0);
            for (int i = 1; i < 4; ++i) {
                const double fraction = double(i) / 4.0;
                const double gx = frame.left + frame.width * fraction;
                const double gy = frame.top + frame.height * fraction;
                ctx.stroke_line(BLPoint(gx, frame.top), BLPoint(gx, frame.top + frame.height));
                ctx.stroke_line(BLPoint(frame.left, gy), BLPoint(frame.left + frame.width, gy));
            }
        }
        ctx.set_stroke_style(roleColor(UIColorRole::ControlBorder));
        ctx.set_stroke_width(1.0);
        ctx.stroke_line(BLPoint(frame.x(0.0), frame.y(0.0)), BLPoint(frame.x(1.0), frame.y(1.0)));

        const jitnodes::Ramp ramp = model.ramp();
        BLPath path;
        const int steps = std::max(2, int(frame.width / 2.0));
        for (int i = 0; i <= steps; ++i) {
            const double px = frame.left + frame.width * double(i) / double(steps);
            const double py = frame.y(double(ramp.eval(float(frame.position(px)))));
            if (i == 0) {
                path.move_to(px, py);
            } else {
                path.line_to(px, py);
            }
        }
        ctx.set_stroke_style(roleColor(UIColorRole::HighlightBackground));
        ctx.set_stroke_width(2.0);
        ctx.stroke_path(path);
        ctx.restore();

        if (showPoints) {
            ctx.save();
            for (std::size_t i = 0; i < model.size(); ++i) {
                const jitnodes::RampPoint& point = model.points()[i];
                const double px = frame.x(double(point.pos));
                const double py = frame.y(double(point.value));
                if (i == model.selected()) {
                    ctx.set_fill_style(roleColor(UIColorRole::HighlightBackground));
                    ctx.fill_circle(BLCircle(px, py, pointRadius + 1.0));
                    ctx.set_stroke_style(roleColor(UIColorRole::WindowBackground));
                    ctx.set_stroke_width(1.5);
                    ctx.stroke_circle(BLCircle(px, py, pointRadius + 1.0));
                } else {
                    ctx.set_fill_style(roleColor(UIColorRole::ControlBackground));
                    ctx.fill_circle(BLCircle(px, py, pointRadius));
                    ctx.set_stroke_style(roleColor(UIColorRole::ControlText));
                    ctx.set_stroke_width(1.5);
                    ctx.stroke_circle(BLCircle(px, py, pointRadius));
                }
            }
            ctx.restore();
        }
    }

    void RampPainter::paintGhost(BLContext& ctx, const RampModel& model, const Frame& frame, const std::vector<double>& positions) {
        if (positions.empty()) {
            return;
        }
        const BLRgba32 base = roleColor(UIColorRole::ControlText);
        const auto faint = [&](std::uint32_t alpha) { return BLRgba32((base.value & 0x00FFFFFFu) | (alpha << 24)); };
        const jitnodes::Ramp ramp = model.ramp();
        ctx.save();
        ctx.clip_to_rect(BLRect(frame.left - 1.0, frame.top - 1.0, frame.width + 2.0, frame.height + 2.0));
        ctx.set_fill_style(faint(70));
        for (const double position : positions) {
            ctx.fill_circle(BLCircle(frame.x(position), frame.y(double(ramp.eval(float(position)))), 1.5));
        }
        const double last = positions.back();
        ctx.set_stroke_style(faint(110));
        ctx.set_stroke_width(1.0);
        ctx.stroke_line(BLPoint(frame.x(last), frame.top), BLPoint(frame.x(last), frame.top + frame.height));
        ctx.restore();
    }

    RampThumbView::RampThumbView() {
        setVisible(true);
        setCursor(Cursor(CursorKind::Hand));
        onMouseDown += [this](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0) {
                return SyncReturn(SyncReturn::Ignored);
            }
            onClicked(*this);
            return SyncReturn(SyncReturn::Handled);
        };
    }

    void RampThumbView::setModel(const RampModel* model) {
        model_ = model;
        style().markDirty();
    }

    void RampThumbView::paint(BLContext& ctx) {
        if (model_ == nullptr) {
            return;
        }
        const Rect client = getClientBounds();
        const double inset = 4.0;
        const RampPainter::Frame frame = RampPainter::frameFor(*model_, double(client.left()) + inset, double(client.top()) + inset,
                                                                std::max(1.0, double(client.width()) - 2.0 * inset), std::max(1.0, double(client.height()) - 2.0 * inset));
        RampPainter::paint(ctx, *model_, frame, true, false, 2.5);
    }

    RampCurveView::RampCurveView() {
        setVisible(true);
        onMouseDown.add(this, &RampCurveView::handleMouseDown);
        onMouseMove.add(this, &RampCurveView::handleMouseMove);
        onMouseUp.add(this, &RampCurveView::handleMouseUp);
        onKeyDown += [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            if ((vk != vkDelete && vk != vkBackSpace) || model_ == nullptr || model_->size() <= 2) {
                return SyncReturn(SyncReturn::Ignored);
            }
            onDragStarted(*this);
            model_->removePoint(model_->selected());
            style().markDirty();
            onChanged(*this);
            onSelectionChanged(*this);
            onDragFinished(*this);
            return SyncReturn(SyncReturn::Handled);
        };
    }

    void RampCurveView::setModel(RampModel* model) {
        model_ = model;
        style().markDirty();
    }

    RampPainter::Frame RampCurveView::frame() const {
        if (drag_) {
            return *drag_;
        }
        const Rect client = getClientBounds();
        const double inset = 14.0;
        const RampModel empty;
        return RampPainter::frameFor(model_ != nullptr ? *model_ : empty, double(client.left()) + inset, double(client.top()) + inset,
                                     std::max(1.0, double(client.width()) - 2.0 * inset), std::max(1.0, double(client.height()) - 2.0 * inset));
    }

    Point RampCurveView::pointPosition(std::size_t index) const {
        const RampPainter::Frame f = frame();
        const jitnodes::RampPoint& point = model_->points().at(index);
        return Point(float(f.x(double(point.pos))), float(f.y(double(point.value))));
    }

    std::optional<std::size_t> RampCurveView::pointAt(const Point& pt) const {
        if (model_ == nullptr) {
            return std::nullopt;
        }
        std::optional<std::size_t> best;
        double bestDistance = kGrabRadius;
        for (std::size_t i = 0; i < model_->size(); ++i) {
            const Point at = pointPosition(i);
            const double distance = std::hypot(double(pt.x - at.x), double(pt.y - at.y));
            if (distance <= bestDistance) {
                bestDistance = distance;
                best = i;
            }
        }
        return best;
    }

    void RampCurveView::moveTo(const Point& pt, bool share) {
        const RampPainter::Frame f = frame();
        const float position = float(f.position(double(pt.x)));
        const float value = float(std::clamp(f.value(double(pt.y)), f.valueLow, f.valueHigh));
        model_->movePoint(model_->selected(), std::clamp(position, float(f.positionLow), float(f.positionHigh)), value, share);
        style().markDirty();
        onChanged(*this);
    }

    SyncReturn RampCurveView::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        if (model_ == nullptr) {
            return SyncReturn::Ignored;
        }
        if (RootView* root = rootView()) {
            root->setFocusedSubView(this);
        }
        const std::optional<std::size_t> grabbed = pointAt(pt);
        if ((buttons & mbmRightButton) != 0) {
            if (!grabbed) {
                return SyncReturn::Ignored;
            }
            onDragStarted(*this);
            if (model_->removePoint(*grabbed)) {
                style().markDirty();
                onChanged(*this);
                onSelectionChanged(*this);
            }
            onDragFinished(*this);
            return SyncReturn::Handled;
        }
        if ((buttons & mbmLeftButton) == 0) {
            return SyncReturn::Ignored;
        }
        const RampPainter::Frame f = frame();
        if (grabbed) {
            const bool changed = model_->selected() != *grabbed;
            model_->select(*grabbed);
            drag_ = f;
            if (changed) {
                onSelectionChanged(*this);
            }
            onDragStarted(*this);
            style().markDirty();
            return SyncReturn::Handled;
        }
        const float position = float(f.position(double(pt.x)));
        const double curveY = f.y(double(model_->eval(position)));
        if (std::abs(double(pt.y) - curveY) > kGrabRadius) {
            return SyncReturn::Ignored;
        }
        onDragStarted(*this);
        drag_ = f;
        model_->addPoint(position);
        onSelectionChanged(*this);
        style().markDirty();
        onChanged(*this);
        return SyncReturn::Handled;
    }

    SyncReturn RampCurveView::handleMouseMove(View&, const Point& pt, std::uint32_t, std::uint32_t keys) {
        if (!drag_ || model_ == nullptr) {
            return SyncReturn::Ignored;
        }
        moveTo(pt, (keys & kmShift) != 0);
        return SyncReturn::Handled;
    }

    SyncReturn RampCurveView::handleMouseUp(View&, const Point&, std::uint32_t, std::uint32_t) {
        if (!drag_) {
            return SyncReturn::Ignored;
        }
        drag_.reset();
        style().markDirty();
        onDragFinished(*this);
        return SyncReturn::Handled;
    }

    void RampCurveView::paint(BLContext& ctx) {
        if (model_ == nullptr) {
            return;
        }
        const RampPainter::Frame f = frame();
        RampPainter::paint(ctx, *model_, f, true, true, kPointRadius);
        RampPainter::paintGhost(ctx, *model_, f, ghost_);
    }

    void RampCurveView::setGhost(std::vector<double> positions) {
        if (positions == ghost_) {
            return;
        }
        ghost_ = std::move(positions);
        style().markDirty();
    }

}
