#include "curvy/document/pointdimensions.h"

#include "curvy/document/sketchdocument.h"

#include <array>
#include <cmath>
#include <exception>
#include <optional>

namespace curvy {

    namespace {

        constexpr double kDegrees = 180.0 / 3.14159265358979323846;

        BLPoint pointAt(const BLPoint c[4], double t) {
            const double u = 1.0 - t;
            const double a = u * u * u, b = 3.0 * u * u * t, d = 3.0 * u * t * t, e = t * t * t;
            return BLPoint(a * c[0].x + b * c[1].x + d * c[2].x + e * c[3].x, a * c[0].y + b * c[1].y + d * c[2].y + e * c[3].y);
        }

        void curveOf(const PathShape& shape, const PathPoints::Place& place, BLPoint out[4]) {
            shape.points.contours()[place.first].curve(place.second, out);
            for (int i = 0; i < 4; ++i) {
                out[i] = shape.shown(out[i]);
            }
        }

        // How far along the line between its ends the second end of the curve goes to make it `wanted` long; none when it cannot be that short.
        std::optional<BLPoint> travelFor(const BLPoint curve[4], double wanted) {
            const double now = PointDimensions::lengthOf(curve);
            const double chord = std::hypot(curve[3].x - curve[0].x, curve[3].y - curve[0].y);
            const BLPoint direction = chord > 0.0 ? BLPoint((curve[3].x - curve[0].x) / chord, (curve[3].y - curve[0].y) / chord) : BLPoint(1.0, 0.0);
            const auto lengthAt = [&](double travel) {
                const BLPoint moved[4] = {curve[0], curve[1], BLPoint(curve[2].x + direction.x * travel, curve[2].y + direction.y * travel),
                                          BLPoint(curve[3].x + direction.x * travel, curve[3].y + direction.y * travel)};
                return PointDimensions::lengthOf(moved);
            };
            double near = 0.0, far = 0.0;
            if (wanted > now) {
                far = wanted - now;
                while (lengthAt(far) < wanted) {
                    near = far;
                    far *= 2.0;
                    if (far > 1e12) {
                        return std::nullopt;
                    }
                }
            } else {
                constexpr int kSteps = 64;
                bool found = false;
                for (int i = 1; i <= kSteps && !found; ++i) {
                    far = -chord * double(i) / kSteps;
                    found = lengthAt(far) <= wanted;
                    if (!found) {
                        near = far;
                    }
                }
                if (!found) {
                    return std::nullopt;
                }
            }
            for (int i = 0; i < 60; ++i) {
                const double middle = (near + far) * 0.5;
                if ((lengthAt(middle) < wanted) == (wanted > now)) {
                    near = middle;
                } else {
                    far = middle;
                }
            }
            return BLPoint(direction.x * far, direction.y * far);
        }

        const char* stepOf(PointDimension::Kind kind) {
            switch (kind) {
                case PointDimension::Kind::HandleAngle:
                    return "Handle Angle";
                case PointDimension::Kind::HandleLength:
                    return "Handle Length";
                default:
                    return "Segment Length";
            }
        }

    }

    double PointDimensions::lengthOf(const BLPoint c[4]) {
        // Gauss-Legendre, five points on each of 16 pieces.
        static constexpr std::array<double, 5> kAt = {0.0, -0.5384693101056831, 0.5384693101056831, -0.9061798459386640, 0.9061798459386640};
        static constexpr std::array<double, 5> kWeight = {0.5688888888888889, 0.4786286704993665, 0.4786286704993665, 0.2369268850561891, 0.2369268850561891};
        constexpr int kPieces = 16;
        const double half = 0.5 / kPieces;
        double length = 0.0;
        for (int piece = 0; piece < kPieces; ++piece) {
            const double middle = (piece + 0.5) / kPieces;
            for (std::size_t i = 0; i < kAt.size(); ++i) {
                const double t = middle + half * kAt[i], u = 1.0 - t;
                const double a = 3.0 * u * u, b = 6.0 * u * t, d = 3.0 * t * t;
                const double x = a * (c[1].x - c[0].x) + b * (c[2].x - c[1].x) + d * (c[3].x - c[2].x);
                const double y = a * (c[1].y - c[0].y) + b * (c[2].y - c[1].y) + d * (c[3].y - c[2].y);
                length += half * kWeight[i] * std::hypot(x, y);
            }
        }
        return length;
    }

    std::vector<PointDimension> PointDimensions::compute() {
        std::vector<PointDimension> items;
        const std::vector<PointSelection>& selected = selection_.points();
        std::size_t count = 0;
        for (const PointSelection& part : selected) {
            count += part.anchors.size();
        }
        for (const PointSelection& part : selected) {
            const std::optional<PathShape> shape = pathShapeOf(document_, part.node);
            if (!shape) {
                continue;
            }
            PointDimension item;
            item.node = shape->node;
            for (std::size_t c = 0; c < shape->points.contours().size(); ++c) {
                for (std::size_t s = 0; s < shape->points.contours()[c].segmentCount(); ++s) {
                    const std::pair<std::size_t, std::size_t> ends = shape->points.ends(c, s);
                    if (part.anchors.count(ends.first) == 0 || part.anchors.count(ends.second) == 0) {
                        continue;
                    }
                    BLPoint curve[4];
                    item.kind = PointDimension::Kind::SegmentLength;
                    item.place = {c, s};
                    curveOf(*shape, item.place, curve);
                    item.value = lengthOf(curve);
                    item.anchor = pointAt(curve, 0.5);
                    items.push_back(item);
                }
            }
            if (count > kHandleAnchors) {
                continue;
            }
            for (std::size_t number : part.anchors) {
                const std::optional<PathPoints::Place> place = shape->points.find(number);
                if (!place) {
                    continue;
                }
                const PathAnchor& anchor = shape->points.anchor(*place);
                const BLPoint at = shape->shown(anchor.at);
                for (bool out : {false, true}) {
                    if (out ? !anchor.hasOut() : !anchor.hasIn()) {
                        continue;
                    }
                    item.place = *place;
                    item.out = out;
                    item.anchor = shape->shown(out ? anchor.out : anchor.in);
                    item.kind = PointDimension::Kind::HandleAngle;
                    item.value = std::atan2(at.y - item.anchor.y, item.anchor.x - at.x) * kDegrees;
                    items.push_back(item);
                    item.kind = PointDimension::Kind::HandleLength;
                    item.value = std::hypot(item.anchor.x - at.x, item.anchor.y - at.y);
                    items.push_back(item);
                }
            }
        }
        return items;
    }

    bool PointDimensions::begin(const PointDimension& item) {
        message_.clear();
        item_ = item;
        before_ = selection_.points();
        try {
            if (session_.begin(std::vector<NodeRef>{item.node}, PathEdit::Move)) {
                if (!session_.baked().empty()) {
                    selection_.setPoints(session_.renamed(before_));
                }
                return true;
            }
            message_ = session_.refusal().empty() ? "These points cannot be moved" : session_.refusal();
        } catch (const std::exception& problem) {
            message_ = problem.what();
        }
        return false;
    }

    bool PointDimensions::preview(double value) {
        message_.clear();
        if (!editing()) {
            return false;
        }
        const bool turns = item_.kind == PointDimension::Kind::HandleAngle;
        if (!std::isfinite(value) || (!turns && value <= 0.0)) {
            message_ = turns ? "That is not an angle" : "A length is greater than zero";
            return false;
        }
        session_.preview([&](const PathShape& shape, PathPoints& points) {
            if (item_.kind == PointDimension::Kind::SegmentLength) {
                BLPoint curve[4];
                curveOf(shape, item_.place, curve);
                const std::optional<BLPoint> travel = travelFor(curve, value);
                if (!travel) {
                    message_ = "The curve cannot be that short: its handles are longer";
                    return;
                }
                const BLPoint inside = shape.inside(travel->x, travel->y);
                points.move({points.ends(item_.place.first, item_.place.second).second}, inside.x, inside.y);
                return;
            }
            const PathAnchor& anchor = points.anchor(item_.place);
            const BLPoint at = shape.shown(anchor.at), end = shape.shown(item_.out ? anchor.out : anchor.in);
            const double length = std::hypot(end.x - at.x, end.y - at.y);
            const double angle = turns ? value / kDegrees : std::atan2(at.y - end.y, end.x - at.x);
            const double reach = turns ? length : value;
            points.moveHandle(item_.place, item_.out, shape.pointInside(BLPoint(at.x + reach * std::cos(angle), at.y - reach * std::sin(angle))));
        });
        if (message_.empty()) {
            message_ = session_.refusal();
        }
        return message_.empty();
    }

    bool PointDimensions::commit() {
        const bool baked = !session_.baked().empty();
        if (session_.commit(stepOf(item_.kind))) {
            return true;
        }
        if (baked) {
            selection_.setPoints(before_);
        }
        return false;
    }

    void PointDimensions::cancel() {
        const bool baked = editing() && !session_.baked().empty();
        session_.cancel();
        if (baked) {
            selection_.setPoints(before_);
        }
    }

    bool PointDimensions::apply(const PointDimension& item, double value) {
        if (!begin(item)) {
            return false;
        }
        if (!preview(value)) {
            const std::string why = message_;
            cancel();
            message_ = why;
            return false;
        }
        return commit();
    }

}
