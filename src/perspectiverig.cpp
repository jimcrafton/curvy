#include "curvy/perspectiverig.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace curvy {

    namespace {

        constexpr std::uint32_t kRigColor = 0x0000BCD4;   // 0x00RRGGBB, apart from the trace outlines' magenta
    }

    void PerspectiveRig::flattenHorizon() {
        for (std::size_t i = 1; i < points_.size() && i < 2; ++i) {
            points_[i].y = points_[0].y;
        }
    }

    bool PerspectiveRig::add(const BLPoint& point) {
        if (points_.size() >= kMaxPoints || !std::isfinite(point.x) || !std::isfinite(point.y)) {
            return false;
        }
        points_.push_back(point);
        flattenHorizon();
        return true;
    }

    bool PerspectiveRig::setPoints(const std::vector<BLPoint>& points) {
        if (points.size() > kMaxPoints) {
            return false;
        }
        for (const BLPoint& point : points) {
            if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
                return false;
            }
        }
        points_ = points;
        flattenHorizon();
        return true;
    }

    void PerspectiveRig::set(std::size_t index, const BLPoint& point) {
        if (index >= points_.size() || !std::isfinite(point.x) || !std::isfinite(point.y)) {
            return;
        }
        points_[index] = point;
        if (index < 2) {
            const double horizon = point.y;
            points_[0].y = horizon;
            if (points_.size() > 1) {
                points_[1].y = horizon;
            }
        }
    }

    void PerspectiveRig::remove(std::size_t index) {
        if (index < points_.size()) {
            points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(index));
            flattenHorizon();
        }
    }

    std::size_t PerspectiveRig::hitTest(const BLPoint& point, double tolerance) const {
        std::size_t found = kNone;
        double best = tolerance;
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const double d = std::hypot(point.x - points_[i].x, point.y - points_[i].y);
            if (d <= best) {
                best = d;
                found = i;
            }
        }
        return found;
    }

    void PerspectiveRig::setStep(double degrees) {
        step_ = !std::isfinite(degrees) || degrees <= 0.0 ? 0.0 : std::clamp(degrees, 1.0, 90.0);
    }

    bool PerspectiveRig::nearestFanPoint(const BLPoint& point, double reach, BLPoint& out) const {
        if (step_ <= 0.0) {
            return false;
        }
        constexpr double kPi = 3.14159265358979323846;
        const double stepRadians = step_ * kPi / 180.0;
        double best = reach;
        bool found = false;
        for (const BLPoint& vanishing : points_) {
            const double dx = point.x - vanishing.x, dy = point.y - vanishing.y;
            const double length = std::hypot(dx, dy);
            if (length < 1e-6) {
                continue;
            }
            // Lines run both ways through the point, so directions are taken modulo half a turn.
            const double angle = std::atan2(dy, dx);
            const double snappedAngle = std::round(angle / stepRadians) * stepRadians;
            const double off = length * std::abs(std::sin(angle - snappedAngle));
            if (off <= best) {
                const double along = length * std::cos(angle - snappedAngle);
                best = off;
                out = BLPoint(vanishing.x + along * std::cos(snappedAngle), vanishing.y + along * std::sin(snappedAngle));
                found = true;
            }
        }
        return found;
    }

    std::vector<BLPoint> PerspectiveRig::rayDirections(const BLPoint& from) const {
        std::vector<BLPoint> result;
        for (const BLPoint& point : points_) {
            const double dx = point.x - from.x, dy = point.y - from.y;
            const double length = std::hypot(dx, dy);
            if (length > 1e-6) {
                result.push_back(BLPoint(dx / length, dy / length));
            }
        }
        return result;
    }

    std::vector<std::string> PerspectiveRig::guideStyleNames() {
        return {"Active", "+Faint", "Cone", "Fade", "Rays"};
    }

    // A fan of full lines through `from` (view pixels). With `aim` only the half-lines that head within 35 degrees of it are drawn.
    void PerspectiveRig::paintFan(BLContext& ctx, const BLPoint& from, double alpha, const BLPoint* aim) const {
        constexpr double kFar = 100000.0, kPi = 3.14159265358979323846, kCone = 35.0 * kPi / 180.0;
        ctx.set_stroke_width(1.0);
        ctx.set_stroke_style(BLRgba32(kRigColor | (std::uint32_t(std::lround(alpha * 255.0)) << 24)));
        const double toward = aim != nullptr ? std::atan2(aim->y - from.y, aim->x - from.x) : 0.0;
        for (double degrees = 0.0; degrees < 180.0 - 1e-9; degrees += step_) {
            const double angle = degrees * kPi / 180.0;
            const double dx = std::cos(angle), dy = std::sin(angle);
            if (aim == nullptr) {
                ctx.stroke_line(BLPoint(from.x - dx * kFar, from.y - dy * kFar), BLPoint(from.x + dx * kFar, from.y + dy * kFar));
                continue;
            }
            for (const double sign : {1.0, -1.0}) {
                double diff = std::fmod(std::abs(angle + (sign < 0.0 ? kPi : 0.0) - toward), 2.0 * kPi);
                diff = (std::min)(diff, 2.0 * kPi - diff);
                if (diff < kCone) {
                    ctx.stroke_line(from, BLPoint(from.x + sign * dx * kFar, from.y + sign * dy * kFar));
                }
            }
        }
    }

    // The fan, each line fading out along its length from the point nearest the pointer (view pixels): full within reach, gone at kReach.
    void PerspectiveRig::paintFade(BLContext& ctx, const BLPoint& from, const BLPoint& pointer) const {
        constexpr double kPi = 3.14159265358979323846, kReach = 260.0, kFar = 100000.0;
        ctx.set_stroke_width(1.0);
        for (double degrees = 0.0; degrees < 180.0 - 1e-9; degrees += step_) {
            const double angle = degrees * kPi / 180.0;
            const double dx = std::cos(angle), dy = std::sin(angle);
            const double along = (pointer.x - from.x) * dx + (pointer.y - from.y) * dy;
            const double off = std::abs((pointer.x - from.x) * dy - (pointer.y - from.y) * dx);
            if (off >= kReach) {
                continue;
            }
            const double half = std::sqrt(kReach * kReach - off * off);
            const BLPoint start(from.x + dx * (along - half), from.y + dy * (along - half));
            const BLPoint end(from.x + dx * (along + half), from.y + dy * (along + half));
            BLGradient gradient(BLLinearGradientValues(start.x, start.y, end.x, end.y));
            gradient.add_stop(0.0, BLRgba32(kRigColor));
            gradient.add_stop(0.5, BLRgba32(kRigColor | (std::uint32_t(std::lround((1.0 - off / kReach) * 0.9 * 255.0)) << 24)));
            gradient.add_stop(1.0, BLRgba32(kRigColor));
            ctx.set_stroke_style(gradient);
            ctx.stroke_line(BLPoint(from.x - dx * kFar, from.y - dy * kFar), BLPoint(from.x + dx * kFar, from.y + dy * kFar));
        }
    }

    void PerspectiveRig::paint(BLContext& ctx, const BLPoint& origin, double zoom, std::size_t selected, const BLPoint* pointer, const BLPoint* aim) const {
        if (points_.empty()) {
            return;
        }
        constexpr double kFar = 100000.0;
        const auto toView = [&](const BLPoint& p) { return BLPoint(origin.x + p.x * zoom, origin.y + p.y * zoom); };
        const std::size_t act = active();
        if (style_ == GuideStyle::Rays) {
            if (pointer != nullptr) {
                const BLPoint to = toView(*pointer);
                for (std::size_t i = 0; i < points_.size(); ++i) {
                    const BLPoint from = toView(points_[i]);
                    const double dx = to.x - from.x, dy = to.y - from.y, length = std::hypot(dx, dy);
                    if (length < 1e-6) {
                        continue;
                    }
                    ctx.set_stroke_width(i == act ? 1.5 : 1.0);
                    ctx.set_stroke_style(BLRgba32(kRigColor | (i == act ? 0xF2000000u : 0x80000000u)));
                    ctx.stroke_line(from, BLPoint(from.x + dx / length * kFar, from.y + dy / length * kFar));
                }
            }
        } else if (step_ > 0.0) {
            const BLPoint aimView = aim != nullptr ? toView(*aim) : BLPoint();
            for (std::size_t i = 0; i < points_.size(); ++i) {
                const bool isActive = i == act;
                if (!isActive && style_ != GuideStyle::Faint) {
                    continue;
                }
                const BLPoint from = toView(points_[i]);
                if (style_ == GuideStyle::Fade && pointer != nullptr) {
                    if (isActive) {
                        paintFade(ctx, from, toView(*pointer));
                    }
                } else {
                    const double alpha = isActive ? 0.4 : 0.12;
                    paintFan(ctx, from, alpha, style_ == GuideStyle::Cone && isActive && aim != nullptr ? &aimView : nullptr);
                }
            }
        }
        const double y = std::floor(origin.y + horizon() * zoom) + 0.5;
        ctx.set_stroke_width(1.0);
        ctx.set_stroke_style(BLRgba32(kRigColor | 0x99000000u));
        ctx.stroke_line(BLPoint(-kFar, y), BLPoint(kFar, y));
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const double x = origin.x + points_[i].x * zoom, py = origin.y + points_[i].y * zoom;
            const double r = i == selected ? 8.0 : 6.0;
            ctx.set_stroke_width(i == selected ? 2.0 : 1.5);
            ctx.set_stroke_style(BLRgba32(kRigColor | 0xFF000000u));
            ctx.stroke_circle(BLCircle(x, py, r));
            ctx.stroke_line(BLPoint(x - r - 3.0, py), BLPoint(x + r + 3.0, py));
            ctx.stroke_line(BLPoint(x, py - r - 3.0), BLPoint(x, py + r + 3.0));
        }
    }

    bool PerspectiveRig::operator==(const PerspectiveRig& other) const {
        if (points_.size() != other.points_.size() || step_ != other.step_ || style_ != other.style_) {
            return false;
        }
        for (std::size_t i = 0; i < points_.size(); ++i) {
            if (points_[i].x != other.points_[i].x || points_[i].y != other.points_[i].y) {
                return false;
            }
        }
        return true;
    }

}
