#include "curvy/document/perspectivegizmo.h"

#include <algorithm>
#include <cmath>

namespace curvy {

    namespace {

        constexpr double kHalfWidth = 75.0, kHalfHeight = 55.0;   // the one point box's front, in pixels
        constexpr double kEdgeHalf = 56.0;                         // the two and three point box's near edge is twice this tall
        constexpr double kSideWidth = 95.0;                        // how far each side face reaches along the horizon, in pixels
        constexpr double kEyeOffset = 112.0;                       // two point: how far the horizon sits above or below the box centre
        constexpr double kLeft = 200.0, kRight = 230.0;            // three point start distances from the axis
        constexpr double kTwoLeft = 260.0, kTwoRight = 312.0;      // two point start distances from the axis

        BLPoint lerp(const BLPoint& a, const BLPoint& b, double t) {
            return BLPoint(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
        }

        BLPoint intersect(const BLPoint& p1, const BLPoint& p2, const BLPoint& p3, const BLPoint& p4) {
            const double d1x = p2.x - p1.x, d1y = p2.y - p1.y, d2x = p4.x - p3.x, d2y = p4.y - p3.y;
            const double den = d1x * d2y - d1y * d2x;
            if (std::abs(den) < 1e-9) {
                return p1;
            }
            const double t = ((p3.x - p1.x) * d2y - (p3.y - p1.y) * d2x) / den;
            return BLPoint(p1.x + d1x * t, p1.y + d1y * t);
        }

        // What the two and three point views share: the distances from the axis, the horizon and the box centre.
        struct Frame {
            bool valid = false;
            double axis = 0.0, left = 0.0, right = 0.0, horizon = 0.0;
            double vertical = 0.0;   // signed: the vertical point's y minus the horizon (three point)
            BLPoint centre;
        };

        Frame frameOf(const std::vector<BLPoint>& points, const BLPoint& anchor) {
            Frame frame;
            if (points.size() < 2) {
                return frame;
            }
            const BLPoint& l = points[0];
            const BLPoint& r = points[1];
            frame.horizon = l.y;
            if (points.size() == 3) {
                frame.axis = points[2].x;
                frame.vertical = points[2].y - frame.horizon;
                if (std::abs(frame.vertical) < 1e-9) {
                    return frame;
                }
            } else {
                frame.axis = anchor.x > l.x && anchor.x < r.x ? anchor.x : (l.x + r.x) * 0.5;
            }
            frame.left = frame.axis - l.x;
            frame.right = r.x - frame.axis;
            if (frame.left <= 0.0 || frame.right <= 0.0) {
                return frame;
            }
            frame.centre = points.size() == 3 ? BLPoint(frame.axis, frame.horizon + frame.left * frame.right / frame.vertical) : BLPoint(frame.axis, anchor.y);
            frame.valid = true;
            return frame;
        }

    }

    double PerspectiveGizmo::minVertical(double left, double right) {
        return kAcuteMargin * std::sqrt(left * right);
    }

    const char* PerspectiveGizmo::variantName(int kind, int variant) {
        static const char* const names[3][3] = {
            {"Looking into the box", "Level, point to the side", "Point above, box below"},
            {"Eye above the box", "Eye level with the box", "Eye below the box"},
            {"Looking down", "Slight tilt down", "Looking up"}};
        if (kind < 1 || kind > 3 || variant < 1 || variant > kVariants) {
            return "";
        }
        return names[kind - 1][variant - 1];
    }

    std::vector<BLPoint> PerspectiveGizmo::setup(int kind, int variant, const BLPoint& anchor, double scale) {
        if (kind < 1 || kind > 3 || variant < 1 || variant > kVariants || !(scale > 0.0)) {
            return {};
        }
        const int v = variant - 1;
        if (kind == 1) {
            static const double offsets[3][2] = {{0.0, 0.0}, {335.0, -10.0}, {192.0, -135.0}};
            return {BLPoint(anchor.x + offsets[v][0] * scale, anchor.y + offsets[v][1] * scale)};
        }
        if (kind == 2) {
            static const double eye[3] = {-kEyeOffset, 0.0, kEyeOffset};
            const double horizon = anchor.y + eye[v] * scale;
            return {BLPoint(anchor.x - kTwoLeft * scale, horizon), BLPoint(anchor.x + kTwoRight * scale, horizon)};
        }
        static const double vertical[3] = {330.0, 900.0, 330.0};
        const double left = kLeft * scale, right = kRight * scale, distance = vertical[v] * scale;
        const double offset = left * right / distance;   // how far the centre of vision (the anchor) is from the horizon
        const bool up = variant == 3;
        const double horizon = up ? anchor.y + offset : anchor.y - offset;
        return {BLPoint(anchor.x - left, horizon), BLPoint(anchor.x + right, horizon), BLPoint(anchor.x, up ? horizon - distance : horizon + distance)};
    }

    PerspectiveGizmo::PerspectiveGizmo(const PerspectiveRig& rig, const BLPoint& anchor, double scale) : points_(rig.points()), anchor_(anchor), scale_(scale > 0.0 ? scale : 1.0) {
    }

    PerspectiveGizmo::Layout PerspectiveGizmo::layout() const {
        Layout out;
        if (points_.empty()) {
            return out;
        }
        if (points_.size() == 3) {
            out.triangle = points_;
        }
        const double s = scale_;
        if (points_.size() == 1) {
            const BLPoint v = points_[0];
            const double x0 = anchor_.x - kHalfWidth * s, x1 = anchor_.x + kHalfWidth * s, y0 = anchor_.y - kHalfHeight * s, y1 = anchor_.y + kHalfHeight * s;
            const std::vector<BLPoint> front = {BLPoint(x0, y0), BLPoint(x1, y0), BLPoint(x1, y1), BLPoint(x0, y1)};
            out.aim = anchor_;
            out.valid = true;
            if (v.x > x0 && v.x < x1 && v.y > y0 && v.y < y1) {
                std::vector<BLPoint> back;
                for (const BLPoint& p : front) {
                    back.push_back(lerp(v, p, 0.4));
                }
                out.faces.push_back({front, Side::None, false});
                out.faces.push_back({back, Side::None, false});
                for (std::size_t i = 0; i < front.size(); ++i) {
                    out.rays.emplace_back(front[i], back[i]);
                }
                return out;
            }
            const double t = (std::min)(0.7, 90.0 * s / (std::max)(1e-9, std::hypot(v.x - anchor_.x, v.y - anchor_.y)));
            std::vector<BLPoint> back;
            for (const BLPoint& p : front) {
                back.push_back(lerp(p, v, t));
            }
            const auto quad = [&](std::size_t i, std::size_t j) { return Face{{front[i], front[j], back[j], back[i]}, Side::None, true}; };
            if (v.y < y0) {
                out.faces.push_back(quad(0, 1));
            }
            if (v.y > y1) {
                out.faces.push_back(quad(3, 2));
            }
            if (v.x > x1) {
                out.faces.push_back(quad(1, 2));
            }
            if (v.x < x0) {
                out.faces.push_back(quad(0, 3));
            }
            out.faces.push_back({front, Side::None, true});
            for (const BLPoint& p : front) {
                out.rays.emplace_back(v, p);
            }
            return out;
        }

        const Frame frame = frameOf(points_, anchor_);
        if (!frame.valid) {
            return out;
        }
        const BLPoint& l = points_[0];
        const BLPoint& r = points_[1];
        const bool three = points_.size() == 3;
        const BLPoint vertical = three ? points_[2] : BLPoint();
        const BLPoint n0(frame.axis, frame.centre.y - kEdgeHalf * s), n1(frame.axis, frame.centre.y + kEdgeHalf * s);
        const double sl = (std::min)(0.7, kSideWidth * s / frame.left), sr = (std::min)(0.7, kSideWidth * s / frame.right);
        const BLPoint bl0 = lerp(n0, l, sl), br0 = lerp(n0, r, sr);
        const auto along = [&](const BLPoint& b) { return three ? vertical : BLPoint(b.x, b.y + 100.0); };
        const BLPoint bl1 = intersect(n1, l, bl0, along(bl0)), br1 = intersect(n1, r, br0, along(br0));
        const BLPoint f0 = intersect(bl0, r, br0, l), f1 = intersect(bl1, r, br1, l);
        if (n0.y > frame.horizon) {
            out.faces.push_back({{n0, bl0, f0, br0}, Side::Top, true});
        }
        if (n1.y < frame.horizon) {
            out.faces.push_back({{n1, bl1, f1, br1}, Side::Top, true});
        }
        out.faces.push_back({{n0, n1, bl1, bl0}, Side::Left, true});
        out.faces.push_back({{n0, n1, br1, br0}, Side::Right, true});
        for (const BLPoint& corner : {n0, n1}) {
            out.rays.emplace_back(l, corner);
            out.rays.emplace_back(r, corner);
            if (three) {
                out.rays.emplace_back(vertical, corner);
            }
        }
        if (three) {
            out.centre = frame.centre;
        }
        out.aim = frame.centre;
        out.valid = true;
        return out;
    }

    std::vector<BLPoint> PerspectiveGizmo::moved(const BLPoint& delta) const {
        if (points_.size() != 1) {
            return points_;
        }
        return {BLPoint(points_[0].x + delta.x, points_[0].y + delta.y)};
    }

    std::vector<BLPoint> PerspectiveGizmo::dragged(Side side, bool secondary, double factor) const {
        const Frame frame = frameOf(points_, anchor_);
        if (!frame.valid || !(factor > 0.0) || !std::isfinite(factor)) {
            return points_;
        }
        const double low = kMinDistance * scale_, high = kMaxDistance * scale_;
        const bool three = points_.size() == 3;
        double left = frame.left, right = frame.right, vertical = frame.vertical;
        if (secondary) {
            if (!three) {
                return points_;
            }
            const double lowest = (std::min)((std::max)(low, minVertical(left, right)), high);
            vertical = std::copysign(std::clamp(std::abs(vertical) * factor, lowest, high), vertical);
        } else {
            if (side == Side::None) {
                return points_;
            }
            if (side != Side::Right) {
                left = std::clamp(left * factor, low, high);
            }
            if (side != Side::Left) {
                right = std::clamp(right * factor, low, high);
            }
            if (three) {
                const double room = (std::max)(std::pow(std::abs(vertical) / kAcuteMargin, 2.0), frame.left * frame.right);
                if (left * right > room) {
                    if (side == Side::Left) {
                        left = room / right;
                    } else if (side == Side::Right) {
                        right = room / left;
                    } else {
                        const double k = std::sqrt(room / (left * right));
                        left *= k;
                        right *= k;
                    }
                }
            }
        }
        // The box stays where it is, so a three point horizon moves with the distances (the centre of vision is where the box is).
        const double horizon = three ? frame.centre.y - left * right / vertical : frame.horizon;
        std::vector<BLPoint> out = {BLPoint(frame.axis - left, horizon), BLPoint(frame.axis + right, horizon)};
        if (three) {
            out.push_back(BLPoint(frame.axis, horizon + vertical));
        }
        return out;
    }

}
