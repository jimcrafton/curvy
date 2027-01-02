#include "curvy/document/pathpoints.h"

#include <jitnodes/geo/topology.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <memory>

namespace curvy {

    namespace {

        constexpr double kInLine = 0.02;       // sine of the angle between two handles in one line
        constexpr double kEqual = 0.01;
        constexpr double kStraight = 1e-3;     // of a segment's length: how near its thirds the handles of a straight one are
        constexpr double kNearestBend = 0.05;  // a segment is not bent nearer its ends than this

        const std::array<const char*, 3> kTypeNames = {"corner", "smooth", "symmetric"};

        double length(const BLPoint& a, const BLPoint& b) { return std::hypot(b.x - a.x, b.y - a.y); }

        BLPoint between(const BLPoint& a, const BLPoint& b, double t) { return BLPoint(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

        // One anchor halfway between the end of one run and the start of the next: `before` gives its in handle, `after` its out handle.
        PathAnchor merged(const PathAnchor& before, const PathAnchor& after) {
            PathAnchor made = before;
            made.at = between(before.at, after.at, 0.5);
            const auto moved = [&made](const PathAnchor& from, const BLPoint& handle) {
                return BLPoint(handle.x + made.at.x - from.at.x, handle.y + made.at.y - from.at.y);
            };
            made.in = before.hasIn() ? moved(before, before.in) : made.at;
            made.out = after.hasOut() ? moved(after, after.out) : made.at;
            made.outPoint = after.outPoint;
            made.made = before.made || after.made;
            made.type = PathPoints::typeOf(made);
            return made;
        }

        // An anchor the path now ends at has no handle on the far side.
        void endAt(PathAnchor& anchor, bool out) {
            (out ? anchor.out : anchor.in) = anchor.at;
            anchor.type = PointType::Corner;
        }

        bool atThirds(const BLPoint& a, const BLPoint& out, const BLPoint& in, const BLPoint& b) {
            const double reach = std::max(length(a, b) * kStraight, 1e-9);
            return length(out, between(a, b, 1.0 / 3.0)) <= reach && length(in, between(a, b, 2.0 / 3.0)) <= reach;
        }

        // Copies the values of the elements `from` names, in that order.
        void gather(const jitnodes::AttribArray& source, const std::vector<std::uint32_t>& from, jitnodes::AttribArray& target) {
            if (source.type() == jitnodes::AttribType::float32) {
                const auto& values = source.floats();
                auto& made = target.floats();
                for (std::size_t i = 0; i < from.size(); ++i) {
                    made[i] = values[from[i]];
                }
                return;
            }
            const auto& values = source.ints();
            auto& made = target.ints();
            for (std::size_t i = 0; i < from.size(); ++i) {
                made[i] = values[from[i]];
            }
        }

    }

    const char* pointTypeName(PointType type) { return kTypeNames[std::size_t(type)]; }

    std::optional<PointType> pointTypeNamed(const std::string& name) {
        const auto found = std::find(kTypeNames.begin(), kTypeNames.end(), name);
        return found == kTypeNames.end() ? std::nullopt : std::optional<PointType>(PointType(found - kTypeNames.begin()));
    }

    void PathContour::curve(std::size_t segment, BLPoint out[4]) const {
        const PathAnchor& a = anchors[segment];
        const PathAnchor& b = anchors[(segment + 1) % anchors.size()];
        out[0] = a.at;
        out[1] = a.out;
        out[2] = b.in;
        out[3] = b.at;
        if (!a.hasOut() && !b.hasIn()) {
            out[1] = between(a.at, b.at, 1.0 / 3.0);
            out[2] = between(a.at, b.at, 2.0 / 3.0);
        }
    }

    void PathPoints::set(const Place& place, const PathAnchor& anchor) {
        PathAnchor& target = at(place);
        const PathAnchor was = target;
        target = anchor;
        target.point = was.point;
        target.inPoint = was.inPoint;
        target.outPoint = was.outPoint;
        target.made = was.made;
    }

    // ---- Shared points ----

    void PathPoints::findShared() {
        if (!indexed_) {
            return;
        }
        sharedAnchors_.clear();
        sharedHandles_.clear();
        for (std::size_t c = 0; c < contours_.size(); ++c) {
            const PathContour& contour = contours_[c];
            const std::size_t count = contour.anchors.size();
            for (std::size_t i = 0; i < count; ++i) {
                if (!contour.anchors[i].made) {
                    sharedAnchors_[contour.anchors[i].point].push_back(Place(c, i));
                }
            }
            for (std::size_t s = 0; s < contour.segmentCount(); ++s) {
                for (const Handle& handle : {Handle(Place(c, s), true), Handle(Place(c, (s + 1) % count), false)}) {
                    const std::uint32_t point = handlePoint(handle.first, handle.second);
                    if (point != anchor(handle.first).point) {   // a handle the geometry has
                        sharedHandles_[point].push_back(handle);
                    }
                }
            }
        }
        const auto dropSingle = [](auto& shared) {
            for (auto one = shared.begin(); one != shared.end();) {
                one = one->second.size() < 2 ? shared.erase(one) : std::next(one);
            }
        };
        dropSingle(sharedAnchors_);
        dropSingle(sharedHandles_);
    }

    std::vector<PathPoints::Place> PathPoints::samePoint(const Place& place) const {
        const PathAnchor& one = anchor(place);
        const auto shared = one.made ? sharedAnchors_.end() : sharedAnchors_.find(one.point);
        return shared == sharedAnchors_.end() ? std::vector<Place>{place} : shared->second;
    }

    const std::vector<PathPoints::Handle>* PathPoints::sameHandle(const Place& place, bool out) const {
        const std::uint32_t point = handlePoint(place, out);
        const auto shared = point == anchor(place).point ? sharedHandles_.end() : sharedHandles_.find(point);
        return shared == sharedHandles_.end() ? nullptr : &shared->second;
    }

    std::set<std::size_t> PathPoints::withShared(const std::set<std::size_t>& anchors) const {
        std::set<std::size_t> all = anchors;
        if (!sharedAnchors_.empty()) {
            for (const std::size_t number : anchors) {
                if (const std::optional<Place> place = find(number)) {
                    for (const Place& other : samePoint(*place)) {
                        all.insert(numberOf(other));
                    }
                }
            }
        }
        return all;
    }

    std::set<std::size_t> PathPoints::onePerPoint(const std::set<std::size_t>& anchors) const {
        if (sharedAnchors_.empty()) {
            return anchors;
        }
        std::set<std::size_t> first;
        std::set<std::uint32_t> seen;
        for (const std::size_t number : anchors) {
            const std::optional<Place> place = find(number);
            if (!place || anchor(*place).made || seen.insert(anchor(*place).point).second) {
                first.insert(number);
            }
        }
        return first;
    }

    PointType PathPoints::typeOf(const PathAnchor& anchor) {
        const double in = length(anchor.at, anchor.in), out = length(anchor.at, anchor.out);
        if (in <= 0.0 || out <= 0.0) {
            return PointType::Corner;
        }
        const BLPoint a((anchor.in.x - anchor.at.x) / in, (anchor.in.y - anchor.at.y) / in);
        const BLPoint b((anchor.out.x - anchor.at.x) / out, (anchor.out.y - anchor.at.y) / out);
        if (a.x * b.x + a.y * b.y >= 0.0 || std::fabs(a.x * b.y - a.y * b.x) > kInLine) {
            return PointType::Corner;
        }
        return std::fabs(in - out) <= kEqual * std::max(in, out) ? PointType::Symmetric : PointType::Smooth;
    }

    PathPoints::PathPoints(const jitnodes::Geometry& geometry) {
        const float* x = geometry.x();
        const float* y = geometry.y();
        const jitnodes::AttribArray* types = geometry.findAttrib(jitnodes::AttribClass::point, pointTypeAttrib);
        const std::vector<jitnodes::Primitive>& primitives = geometry.primitives();
        contours_.reserve(primitives.size());
        indexed_ = geometry.hasVertices();
        for (std::size_t p = 0; p < primitives.size(); ++p) {
            const jitnodes::Primitive& prim = primitives[p];
            if (jitnodes::cellPoints(prim.kind) != 0) {   // a mesh has no contours
                continue;
            }
            const jitnodes::PrimPoints points = geometry.primPoints(prim);
            const std::uint32_t segments = jitnodes::cubicSegments(prim);
            const auto point = [&](std::uint32_t i) { return BLPoint(double(x[points[i]]), double(y[points[i]])); };
            PathContour contour;
            contour.closed = prim.closed;
            contour.cubic = segments > 0;
            contour.primitive = std::uint32_t(p);
            const std::uint32_t count = segments == 0 ? points.size() : prim.closed ? segments : segments + 1;
            const std::uint32_t step = segments == 0 ? 1 : 3;
            contour.anchors.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                PathAnchor& anchor = contour.anchors[i];
                anchor.point = anchor.inPoint = anchor.outPoint = points[i * step];
                anchor.at = anchor.in = anchor.out = point(i * step);
            }
            for (std::uint32_t s = 0; s < segments; ++s) {
                PathAnchor& a = contour.anchors[s];
                PathAnchor& b = contour.anchors[(s + 1) % count];
                a.outPoint = points[s * 3 + 1];
                b.inPoint = points[s * 3 + 2];
                const BLPoint out = point(s * 3 + 1), in = point(s * 3 + 2);
                if (!atThirds(a.at, out, in, b.at)) {
                    a.out = out;
                    b.in = in;
                }
            }
            for (PathAnchor& anchor : contour.anchors) {
                anchor.type = types != nullptr ? PointType(std::clamp(int(types->at(anchor.point)), 0, 2)) : typeOf(anchor);
            }
            contours_.push_back(std::move(contour));
        }
        findShared();
        // The type stored is the point's; of several contours there, one may have its handles otherwise.
        for (const auto& [point, places] : sharedAnchors_) {
            for (const Place& place : places) {
                PathAnchor& shared = at(place);
                if (shared.hasIn() && shared.hasOut()) {
                    shared.type = std::min(shared.type, typeOf(shared));
                }
            }
        }
    }

    PathPoints PathPoints::welded(const jitnodes::Geometry& geometry) {
        PathPoints points(geometry);
        for (std::size_t c = 0; c < points.contours_.size(); ++c) {
            PathContour& contour = points.contours_[c];
            if (!contour.cubic) {
                continue;
            }
            const auto together = [](const PathAnchor& a, const PathAnchor& b) {
                return a.at.x == b.at.x && a.at.y == b.at.y && !a.hasOut() && !b.hasIn();
            };
            std::vector<PathAnchor> kept;
            const std::size_t welds = points.welds_.size();
            for (const PathAnchor& anchor : contour.anchors) {
                if (kept.empty() || !together(kept.back(), anchor)) {
                    kept.push_back(anchor);
                    continue;
                }
                PathAnchor& last = kept.back();
                const Place place(c, kept.size() - 1);
                for (const std::uint32_t point : {last.outPoint, anchor.inPoint, anchor.point}) {
                    points.welds_.emplace_back(point, place);
                }
                last.out = anchor.out;
                last.outPoint = anchor.outPoint;
            }
            if (kept.size() < 2) {
                points.welds_.resize(welds);
            } else {
                contour.anchors = std::move(kept);
            }
        }
        points.findShared();
        return points;
    }

    std::shared_ptr<jitnodes::Geometry> PathPoints::moved(const jitnodes::Geometry& source) const {
        auto made = std::make_shared<jitnodes::Geometry>(source);
        float* x = made->x();
        float* y = made->y();
        const float* oldX = source.x();
        const float* oldY = source.y();
        const auto put = [&](std::uint32_t point, const BLPoint& at) {
            // Only what moved: another contour may share the point and still have it where it was.
            if (float(at.x) != oldX[point] || float(at.y) != oldY[point]) {
                x[point] = float(at.x);
                y[point] = float(at.y);
            }
        };
        for (const PathContour& contour : contours_) {
            if (contour.cubic != (jitnodes::cubicSegments(source.primitives()[contour.primitive]) > 0)) {
                return nullptr;
            }
            for (std::size_t i = 0; i < contour.anchors.size(); ++i) {
                put(contour.anchors[i].point, contour.anchors[i].at);
                if (contour.cubic && i < contour.segmentCount()) {
                    BLPoint curve[4];
                    contour.curve(i, curve);
                    put(contour.anchors[i].outPoint, curve[1]);
                    put(contour.anchors[(i + 1) % contour.anchors.size()].inPoint, curve[2]);
                }
            }
        }
        for (const auto& [point, place] : welds_) {
            put(point, anchor(place).at);
        }
        return made;
    }

    std::size_t PathPoints::anchorCount() const {
        std::size_t count = 0;
        for (const PathContour& contour : contours_) {
            count += contour.anchors.size();
        }
        return count;
    }

    std::size_t PathPoints::anchorCount(const jitnodes::Geometry& geometry) {
        std::size_t count = 0;
        for (const jitnodes::Primitive& prim : geometry.primitives()) {
            if (jitnodes::cellPoints(prim.kind) != 0) {
                continue;
            }
            const std::uint32_t segments = jitnodes::cubicSegments(prim);
            count += segments == 0 ? geometry.primPoints(prim).size() : prim.closed ? segments : segments + 1;
        }
        return count;
    }

    std::optional<PathPoints::Place> PathPoints::find(std::size_t number) const {
        for (std::size_t c = 0; c < contours_.size(); ++c) {
            if (number < contours_[c].anchors.size()) {
                return Place(c, number);
            }
            number -= contours_[c].anchors.size();
        }
        return std::nullopt;
    }

    std::size_t PathPoints::numberOf(const Place& place) const {
        std::size_t number = place.second;
        for (std::size_t c = 0; c < place.first; ++c) {
            number += contours_[c].anchors.size();
        }
        return number;
    }

    std::pair<std::size_t, std::size_t> PathPoints::ends(std::size_t contour, std::size_t segment) const {
        const std::size_t first = numberOf(Place(contour, 0));
        return {first + segment, first + (segment + 1) % contours_[contour].anchors.size()};
    }

    void PathPoints::moveTo(const Place& place, const BLPoint& to) {
        const PathAnchor& anchor = at(place);
        const double dx = to.x - anchor.at.x, dy = to.y - anchor.at.y;
        const auto shift = [&](PathAnchor& one) {
            const bool in = one.hasIn(), out = one.hasOut();
            one.at = to;
            one.in = in ? BLPoint(one.in.x + dx, one.in.y + dy) : to;
            one.out = out ? BLPoint(one.out.x + dx, one.out.y + dy) : to;
        };
        if (sharedAnchors_.empty()) {
            shift(at(place));
            return;
        }
        for (const Place& each : samePoint(place)) {
            shift(at(each));
        }
    }

    void PathPoints::move(const std::set<std::size_t>& anchors, double dx, double dy) {
        const std::set<std::size_t> ones = sharedAnchors_.empty() ? std::set<std::size_t>() : onePerPoint(anchors);
        const std::set<std::size_t>& moving = sharedAnchors_.empty() ? anchors : ones;   // moveTo takes the others on a point along
        std::size_t number = 0;
        for (std::size_t c = 0; c < contours_.size(); ++c) {
            for (std::size_t i = 0; i < contours_[c].anchors.size(); ++i, ++number) {
                if (moving.count(number) != 0) {
                    const BLPoint from = contours_[c].anchors[i].at;
                    moveTo(Place(c, i), BLPoint(from.x + dx, from.y + dy));
                }
            }
        }
    }

    // The handle opposite the one that moved (`out`) takes the anchor's type into account.
    bool PathPoints::follow(PathAnchor& anchor, bool out) {
        const BLPoint& moved = out ? anchor.out : anchor.in;
        BLPoint& other = out ? anchor.in : anchor.out;
        const double reach = length(anchor.at, moved);
        const double kept = anchor.type == PointType::Symmetric ? reach : length(anchor.at, other);
        if (anchor.type == PointType::Corner || reach <= 0.0 || kept <= 0.0) {
            return false;
        }
        other = BLPoint(anchor.at.x - (moved.x - anchor.at.x) * kept / reach, anchor.at.y - (moved.y - anchor.at.y) * kept / reach);
        return true;
    }

    void PathPoints::followAll(const Place& place, bool out) {
        if (sharedHandles_.empty()) {
            follow(at(place), out);
            return;
        }
        std::vector<Handle> moved = {{place, out}};
        std::set<std::uint32_t> seen;
        if (sameHandle(place, out) != nullptr) {
            seen.insert(handlePoint(place, out));
        }
        while (!moved.empty()) {
            const Handle one = moved.back();
            moved.pop_back();
            const std::vector<Handle>* shared = sameHandle(one.first, one.second);
            for (const Handle& each : shared == nullptr ? std::vector<Handle>{one} : *shared) {
                const bool opposite = sameHandle(each.first, !each.second) != nullptr;
                if ((opposite && seen.count(handlePoint(each.first, !each.second)) != 0) || !follow(at(each.first), each.second) || !opposite) {
                    continue;
                }
                seen.insert(handlePoint(each.first, !each.second));
                setHandle(each.first, !each.second, each.second ? anchor(each.first).in : anchor(each.first).out);
                moved.push_back({each.first, !each.second});
            }
        }
    }

    void PathPoints::setHandle(const Place& place, bool out, const BLPoint& to) {
        (out ? at(place).out : at(place).in) = to;
        contours_[place.first].cubic = true;
        if (const std::vector<Handle>* shared = sameHandle(place, out)) {
            for (const auto& [other, otherOut] : *shared) {
                (otherOut ? at(other).out : at(other).in) = to;
            }
        }
    }

    void PathPoints::moveHandle(const Place& place, bool out, const BLPoint& to, bool breaks) {
        PathAnchor& anchor = at(place);
        if (breaks) {
            anchor.type = PointType::Corner;
        }
        setHandle(place, out, to);
        followAll(place, out);
    }

    void PathPoints::setHandleLength(const Place& place, bool out, double wanted) {
        const PathAnchor& anchor = at(place);
        const BLPoint handle = out ? anchor.out : anchor.in;
        const double now = length(anchor.at, handle);
        if (now > 0.0 && wanted > 0.0) {
            moveHandle(place, out, between(anchor.at, handle, wanted / now));
        }
    }

    void PathPoints::pullHandles(const Place& place, const BLPoint& to) {
        PathAnchor& anchor = at(place);
        anchor.type = PointType::Symmetric;
        setHandle(place, true, to);
        setHandle(place, false, BLPoint(2.0 * anchor.at.x - to.x, 2.0 * anchor.at.y - to.y));
    }

    void PathPoints::bend(std::size_t index, std::size_t segment, double t, double dx, double dy) {
        PathContour& contour = contours_[index];
        BLPoint points[4];
        contour.curve(segment, points);
        t = std::clamp(t, kNearestBend, 1.0 - kNearestBend);
        const double u = 1.0 - t;
        // The nearer handle takes more of it; together they move the point at t by (dx, dy) exactly.
        const double share = t * t / (t * t + u * u);
        const double first = (1.0 - share) / (3.0 * t * u * u), second = share / (3.0 * t * t * u);
        const std::size_t next = (segment + 1) % contour.anchors.size();
        setHandle(Place(index, segment), true, BLPoint(points[1].x + dx * first, points[1].y + dy * first));
        setHandle(Place(index, next), false, BLPoint(points[2].x + dx * second, points[2].y + dy * second));
        // Only a handle the bend is not itself moving follows (a closed contour of one anchor would turn on itself).
        if (next != segment) {
            followAll(Place(index, segment), true);
            followAll(Place(index, next), false);
        }
    }

    void PathPoints::setType(const Place& place, PointType type) {
        for (const Place& each : samePoint(place)) {
            setTypeAt(each, type);
        }
    }

    void PathPoints::setTypeAt(const Place& place, PointType type) {
        PathContour& contour = contours_[place.first];
        PathAnchor& anchor = at(place);
        anchor.type = type;
        if (type == PointType::Corner) {
            return;
        }
        const std::size_t count = contour.anchors.size();
        const bool hasBefore = contour.closed || place.second > 0, hasAfter = contour.closed || place.second + 1 < count;
        const BLPoint before = hasBefore ? contour.anchors[(place.second + count - 1) % count].at : anchor.at;
        const BLPoint after = hasAfter ? contour.anchors[(place.second + 1) % count].at : anchor.at;
        double in = length(anchor.at, anchor.in), out = length(anchor.at, anchor.out);
        BLPoint along(after.x - before.x, after.y - before.y);
        if (in > 0.0 && out > 0.0) {
            along = BLPoint((anchor.out.x - anchor.at.x) / out - (anchor.in.x - anchor.at.x) / in, (anchor.out.y - anchor.at.y) / out - (anchor.in.y - anchor.at.y) / in);
        } else if (out > 0.0) {
            along = BLPoint(anchor.out.x - anchor.at.x, anchor.out.y - anchor.at.y);
        } else if (in > 0.0) {
            along = BLPoint(anchor.at.x - anchor.in.x, anchor.at.y - anchor.in.y);
        }
        double size = std::hypot(along.x, along.y);
        if (size < 1e-9) {   // the handles point the same way, or the neighbours are in one place: across them
            const BLPoint reach = out > 0.0 ? BLPoint(anchor.out.x - anchor.at.x, anchor.out.y - anchor.at.y) : BLPoint(before.x - anchor.at.x, before.y - anchor.at.y);
            along = BLPoint(-reach.y, reach.x);
            size = std::hypot(along.x, along.y);
        }
        if (size < 1e-9) {
            return;
        }
        in = in > 0.0 ? in : hasBefore ? length(anchor.at, before) / 3.0 : 0.0;
        out = out > 0.0 ? out : hasAfter ? length(anchor.at, after) / 3.0 : 0.0;
        if (type == PointType::Symmetric && in > 0.0 && out > 0.0) {
            in = out = (in + out) * 0.5;
        }
        setHandle(place, true, BLPoint(anchor.at.x + along.x / size * out, anchor.at.y + along.y / size * out));
        setHandle(place, false, BLPoint(anchor.at.x - along.x / size * in, anchor.at.y - along.y / size * in));
    }

    void PathPoints::smoothen(const Place& place) {
        PathAnchor& anchor = at(place);
        anchor.in = anchor.out = anchor.at;
        setTypeAt(place, PointType::Smooth);
    }

    void PathPoints::convert(const Place& place, PointType type) {
        for (const Place& each : samePoint(place)) {
            convertAt(each, type);
        }
    }

    void PathPoints::convertAt(const Place& place, PointType type) {
        PathAnchor& anchor = at(place);
        if (type == PointType::Corner) {
            anchor.in = anchor.out = anchor.at;
            anchor.type = type;
            return;
        }
        const PathContour& contour = contours_[place.first];
        const bool end = !contour.closed && (place.second == 0 || place.second + 1 == contour.anchors.size());
        const bool keeps = end ? anchor.hasIn() || anchor.hasOut() : typeOf(anchor) != PointType::Corner;
        if (!keeps) {
            smoothen(place);
        }
        anchor.type = type;
        const double in = length(anchor.at, anchor.in), out = length(anchor.at, anchor.out);
        if (type == PointType::Symmetric && in > 0.0 && out > 0.0) {
            const double each = (in + out) * 0.5;
            setHandle(place, false, between(anchor.at, anchor.in, each / in));
            setHandle(place, true, between(anchor.at, anchor.out, each / out));
        }
    }

    void PathPoints::placeHandle(const Place& place, bool out, const BLPoint& to) {
        setHandle(place, out, to);
        at(place).type = typeOf(at(place));
    }

    PathPoints::Place PathPoints::insert(std::size_t index, std::size_t segment, double t) {
        PathContour& contour = contours_[index];
        PathAnchor& a = contour.anchors[segment];
        PathAnchor& b = contour.anchors[(segment + 1) % contour.anchors.size()];
        PathAnchor made;
        made.point = made.inPoint = made.outPoint = (t < 0.5 ? a : b).point;
        made.made = true;
        if (!a.hasOut() && !b.hasIn()) {
            made.at = made.in = made.out = between(a.at, b.at, t);
        } else {
            const BLPoint first = between(a.at, a.out, t), middle = between(a.out, b.in, t), last = between(b.in, b.at, t);
            made.in = between(first, middle, t);
            made.out = between(middle, last, t);
            made.at = between(made.in, made.out, t);
            made.type = PointType::Smooth;
            a.out = first;
            b.in = last;
            for (std::uint32_t* handle : {&a.outPoint, &b.inPoint}) {   // the other contours along it keep the longer ones
                if (sharedHandles_.count(*handle) != 0) {
                    *handle = (handle == &a.outPoint ? a : b).point;
                }
            }
            for (PathAnchor* side : {&a, &b}) {
                if (side->type == PointType::Symmetric) {
                    side->type = PointType::Smooth;
                }
            }
        }
        contour.anchors.insert(contour.anchors.begin() + std::ptrdiff_t(segment) + 1, made);
        findShared();
        return Place(index, segment + 1);
    }

    void PathPoints::reverse(std::vector<PathAnchor>& anchors) {
        std::reverse(anchors.begin(), anchors.end());
        for (PathAnchor& anchor : anchors) {
            std::swap(anchor.in, anchor.out);
            std::swap(anchor.inPoint, anchor.outPoint);
        }
    }

    void PathPoints::extend(std::size_t index, bool last, const std::vector<PathAnchor>& anchors) {
        PathContour& contour = contours_[index];
        std::vector<PathAnchor> added = anchors;
        const std::uint32_t source = (last ? contour.anchors.back() : contour.anchors.front()).point;
        for (PathAnchor& anchor : added) {
            anchor.point = anchor.inPoint = anchor.outPoint = source;
            anchor.made = true;
            contour.cubic = contour.cubic || anchor.hasIn() || anchor.hasOut();
        }
        if (!last) {
            reverse(added);
        }
        contour.anchors.insert(last ? contour.anchors.end() : contour.anchors.begin(), added.begin(), added.end());
        findShared();
    }

    void PathPoints::close(std::size_t index, bool merge) {
        PathContour& contour = contours_[index];
        contour.closed = true;
        if (merge && contour.anchors.size() > 2) {
            contour.anchors.front() = merged(contour.anchors.back(), contour.anchors.front());
            contour.anchors.pop_back();
        }
        findShared();
    }

    void PathPoints::open(std::size_t index, std::size_t anchor) {
        PathContour& contour = contours_[index];
        std::rotate(contour.anchors.begin(), contour.anchors.begin() + std::ptrdiff_t(anchor), contour.anchors.end());
        contour.closed = false;
        endAt(contour.anchors.front(), false);
        endAt(contour.anchors.back(), true);
        findShared();
    }

    std::vector<PathContour> PathPoints::cut(std::size_t index, const std::set<std::size_t>& anchors) {
        PathContour& contour = contours_[index];
        std::set<std::size_t> cuts = anchors;
        if (contour.closed && !cuts.empty()) {
            const std::size_t first = *cuts.begin();
            std::rotate(contour.anchors.begin(), contour.anchors.begin() + std::ptrdiff_t(first), contour.anchors.end());
            contour.anchors.push_back(contour.anchors.front());
            contour.anchors.back().made = true;
            contour.closed = false;
            endAt(contour.anchors.front(), false);
            endAt(contour.anchors.back(), true);
            std::set<std::size_t> moved;
            for (const std::size_t cut : cuts) {
                moved.insert(cut - first);
            }
            cuts = std::move(moved);
        }
        std::vector<PathContour> pieces;
        const std::vector<PathAnchor> all = contour.anchors;
        std::size_t from = 0;
        const auto piece = [&](std::size_t to) {
            PathContour made;
            made.cubic = contour.cubic;
            made.primitive = contour.primitive;
            made.anchors.assign(all.begin() + std::ptrdiff_t(from), all.begin() + std::ptrdiff_t(to) + 1);
            if (from > 0) {
                endAt(made.anchors.front(), false);
                made.anchors.front().made = true;
            }
            if (to + 1 < all.size()) {
                endAt(made.anchors.back(), true);
            }
            pieces.push_back(std::move(made));
            from = to;
        };
        for (const std::size_t cut : cuts) {
            if (cut > 0 && cut + 1 < all.size()) {
                piece(cut);
            }
        }
        if (pieces.empty()) {
            findShared();
            return {};
        }
        piece(all.size() - 1);
        contour = std::move(pieces.front());
        pieces.erase(pieces.begin());
        findShared();
        return pieces;
    }

    void PathPoints::reverse(std::size_t index) {
        reverse(contours_[index].anchors);
        findShared();
    }

    void PathPoints::join(std::size_t index, bool last, std::size_t other, bool otherLast, bool merge) {
        PathContour& contour = contours_[index];
        std::vector<PathAnchor> added = contours_[other].anchors;
        contour.cubic = contour.cubic || contours_[other].cubic;
        if (last == otherLast) {
            reverse(added);
        }
        if (merge && last) {
            contour.anchors.back() = merged(contour.anchors.back(), added.front());
            added.erase(added.begin());
        } else if (merge) {
            contour.anchors.front() = merged(added.back(), contour.anchors.front());
            added.pop_back();
        }
        contour.anchors.insert(last ? contour.anchors.end() : contour.anchors.begin(), added.begin(), added.end());
        contours_.erase(contours_.begin() + std::ptrdiff_t(other));
        findShared();
    }

    void PathPoints::remove(const std::set<std::size_t>& chosen) {
        const std::set<std::size_t> anchors = withShared(chosen);
        std::size_t number = 0;
        for (PathContour& contour : contours_) {
            std::vector<PathAnchor> kept;
            for (const PathAnchor& anchor : contour.anchors) {
                if (anchors.count(number++) == 0) {
                    kept.push_back(anchor);
                }
            }
            contour.anchors = std::move(kept);
        }
        contours_.erase(std::remove_if(contours_.begin(), contours_.end(), [](const PathContour& contour) { return contour.anchors.size() < 2; }), contours_.end());
        findShared();
    }

    std::shared_ptr<jitnodes::Geometry> PathPoints::writtenIndexed(const jitnodes::Geometry& source) const {
        using jitnodes::AttribClass;
        struct Made {
            BLPoint at;
            std::uint32_t from = 0;
            int type = 0;
        };
        struct Line {
            std::uint32_t from = 0;
            bool closed = false;
            jitnodes::PrimKind kind = jitnodes::PrimKind::polyline;
            bool indexed = false;
            std::vector<std::uint32_t> points;
        };
        // A straight segment read from its two ends has its thirds in the last digit apart.
        const auto together = [](double a, double b) { return std::fabs(a - b) <= 1e-6 * std::max(1.0, std::fabs(a)); };
        const std::vector<jitnodes::Primitive>& old = source.primitives();
        std::vector<Made> points;
        std::multimap<std::uint32_t, std::uint32_t> madeFrom;   // the points made of each point read
        std::vector<Line> lines(contours_.size());
        bool cubic = false;
        // Plain primitives first: theirs are points of their own, in a row.
        for (const bool indexed : {false, true}) {
            for (std::size_t c = 0; c < contours_.size(); ++c) {
                const PathContour& contour = contours_[c];
                if (old[contour.primitive].indexed != indexed) {
                    continue;
                }
                Line& line = lines[c];
                line.from = contour.primitive;
                line.closed = contour.closed;
                line.kind = contour.cubic ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline;
                line.indexed = indexed;
                cubic = cubic || contour.cubic;
                const auto add = [&](const BLPoint& at, std::uint32_t from, PointType type, bool fresh) {
                    if (indexed && !fresh) {
                        const auto [first, last] = madeFrom.equal_range(from);
                        for (auto one = first; one != last; ++one) {
                            Made& there = points[one->second];
                            if (together(there.at.x, at.x) && together(there.at.y, at.y)) {
                                there.type = std::max(there.type, int(type));
                                line.points.push_back(one->second);
                                return;
                            }
                        }
                    }
                    line.points.push_back(std::uint32_t(points.size()));
                    if (!fresh) {
                        madeFrom.emplace(from, std::uint32_t(points.size()));
                    }
                    points.push_back(Made{at, from, int(type)});
                };
                for (std::size_t i = 0; i < contour.anchors.size(); ++i) {
                    const PathAnchor& anchor = contour.anchors[i];
                    add(anchor.at, anchor.point, anchor.type, anchor.made);
                    if (contour.cubic && i < contour.segmentCount()) {
                        const PathAnchor& next = contour.anchors[(i + 1) % contour.anchors.size()];
                        BLPoint curve[4];
                        contour.curve(i, curve);
                        add(curve[1], anchor.outPoint, PointType::Corner, anchor.outPoint == anchor.point);
                        add(curve[2], next.inPoint, PointType::Corner, next.inPoint == next.point);
                    }
                }
            }
        }
        // The same lines on the same points: only their places and types are written, so what names the points by number (a point edit, a mesh)
        // goes on naming them.
        bool same = true;
        std::size_t line = 0;
        for (std::size_t p = 0; p < old.size() && same; ++p) {
            if (jitnodes::cellPoints(old[p].kind) != 0) {
                continue;
            }
            same = line < lines.size() && lines[line].from == p && lines[line].closed == old[p].closed && lines[line].kind == old[p].kind;
            if (same) {
                const jitnodes::PrimPoints before = source.primPoints(old[p]);
                same = std::equal(before.begin(), before.end(), lines[line].points.begin(), lines[line].points.end(),
                                  [&points](std::uint32_t was, std::uint32_t now) { return points[now].from == was; });
            }
            ++line;
        }
        same = same && line == lines.size();
        std::set<std::uint32_t> taken;
        for (const Made& point : points) {
            same = same && taken.insert(point.from).second;
        }
        std::vector<std::uint32_t> target(points.size());
        std::shared_ptr<jitnodes::Geometry> made;
        if (same) {
            made = std::make_shared<jitnodes::Geometry>(source);
            for (std::size_t i = 0; i < points.size(); ++i) {
                target[i] = points[i].from;
            }
        } else {
            jitnodes::refuseMeshes(source, "Adding or removing points");
            made = std::make_shared<jitnodes::Geometry>();
            made->resizePoints(points.size());
            std::vector<std::uint32_t> from, fromPrimitive;
            for (std::size_t i = 0; i < points.size(); ++i) {
                target[i] = std::uint32_t(i);
                from.push_back(points[i].from);
            }
            for (const Line& one : lines) {
                fromPrimitive.push_back(one.from);
                if (one.indexed) {
                    made->addIndexedPrimitive(one.kind, one.points, one.closed);
                } else {
                    made->addPrimitive({one.points.front(), std::uint32_t(one.points.size()), one.closed, one.kind});
                }
            }
            for (const auto& [name, values] : source.attribs(AttribClass::point)) {
                gather(values, from, made->attribLike(AttribClass::point, name, values));
            }
            for (const auto& [name, values] : source.attribs(AttribClass::primitive)) {
                gather(values, fromPrimitive, made->attribLike(AttribClass::primitive, name, values));
            }
            for (const auto& [name, value] : source.details()) {
                made->setDetail(name, value);
            }
        }
        float* x = made->x();
        float* y = made->y();
        for (std::size_t i = 0; i < points.size(); ++i) {
            x[target[i]] = float(points[i].at.x);
            y[target[i]] = float(points[i].at.y);
        }
        if (cubic) {
            auto& stored = made->attrib(AttribClass::point, pointTypeAttrib, jitnodes::AttribType::int32).ints();
            for (std::size_t i = 0; i < points.size(); ++i) {
                stored[target[i]] = points[i].type;
            }
        }
        return made;
    }

    jitnodes::GeometryHandle PathPoints::written(const jitnodes::Geometry& source) const {
        using jitnodes::AttribClass;
        if (source.hasVertices()) {
            return writtenIndexed(source);
        }
        std::vector<BLPoint> positions;
        std::vector<std::uint32_t> from, fromPrimitive;
        std::vector<int> types;
        std::vector<jitnodes::Primitive> primitives;
        bool cubic = false;
        const auto add = [&](const BLPoint& point, std::uint32_t index, PointType type) {
            positions.push_back(point);
            from.push_back(index);
            types.push_back(int(type));
        };
        for (const PathContour& contour : contours_) {
            const std::uint32_t start = std::uint32_t(positions.size());
            for (std::size_t i = 0; i < contour.anchors.size(); ++i) {
                const PathAnchor& anchor = contour.anchors[i];
                add(anchor.at, anchor.point, anchor.type);
                if (contour.cubic && i < contour.segmentCount()) {
                    BLPoint curve[4];
                    contour.curve(i, curve);
                    add(curve[1], anchor.outPoint, PointType::Corner);
                    add(curve[2], contour.anchors[(i + 1) % contour.anchors.size()].inPoint, PointType::Corner);
                }
            }
            cubic = cubic || contour.cubic;
            primitives.push_back({start, std::uint32_t(positions.size()) - start, contour.closed, contour.cubic ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline});
            fromPrimitive.push_back(contour.primitive);
        }
        const std::vector<jitnodes::Primitive>& old = source.primitives();
        const bool sameLayout = positions.size() == source.pointCount() && primitives.size() == old.size() &&
                                std::equal(primitives.begin(), primitives.end(), old.begin(), [&](const jitnodes::Primitive& a, const jitnodes::Primitive& b) {
                                    const jitnodes::PrimPoints now = source.primPoints(a), before = source.primPoints(b);
                                    return now.front() == before.front() && now.size() == before.size() && a.closed == b.closed && a.kind == b.kind;
                                });
        std::shared_ptr<jitnodes::Geometry> made;
        if (sameLayout) {
            made = std::make_shared<jitnodes::Geometry>(source);
        } else {
            made = std::make_shared<jitnodes::Geometry>();
            made->resizePoints(positions.size());
            for (const jitnodes::Primitive& prim : primitives) {
                made->addPrimitive(prim);
            }
            if (source.pointCount() > 0) {
                for (const auto& [name, values] : source.attribs(AttribClass::point)) {
                    gather(values, from, made->attribLike(AttribClass::point, name, values));
                }
                for (const auto& [name, values] : source.attribs(AttribClass::primitive)) {
                    gather(values, fromPrimitive, made->attribLike(AttribClass::primitive, name, values));
                }
            }
            for (const auto& [name, value] : source.details()) {
                made->setDetail(name, value);
            }
        }
        float* x = made->x();
        float* y = made->y();
        for (std::size_t i = 0; i < positions.size(); ++i) {
            x[i] = float(positions[i].x);
            y[i] = float(positions[i].y);
        }
        if (cubic) {
            auto& stored = made->attrib(AttribClass::point, pointTypeAttrib, jitnodes::AttribType::int32).ints();
            for (std::size_t i = 0; i < types.size(); ++i) {
                stored[i] = types[i];
            }
        }
        return made;
    }

    void PathPoints::writeTypes(jitnodes::Geometry& geometry) {
        const std::vector<jitnodes::Primitive>& primitives = geometry.primitives();
        if (std::none_of(primitives.begin(), primitives.end(), [](const jitnodes::Primitive& prim) { return jitnodes::cubicSegments(prim) > 0; })) {
            return;
        }
        geometry.removeAttrib(jitnodes::AttribClass::point, pointTypeAttrib);
        const PathPoints points(geometry);
        auto& stored = geometry.attrib(jitnodes::AttribClass::point, pointTypeAttrib, jitnodes::AttribType::int32).ints();
        for (const PathContour& contour : points.contours()) {
            for (const PathAnchor& anchor : contour.anchors) {
                stored[anchor.point] = std::max(stored[anchor.point], int(anchor.type));
            }
        }
    }

}
