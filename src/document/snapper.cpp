#include "curvy/document/snapper.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/document/tracelook.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace curvy {

    namespace {

        bool excluded(const std::vector<std::size_t>& exclude, std::size_t index) {
            return std::find(exclude.begin(), exclude.end(), index) != exclude.end();
        }

        BLPoint nearestOnSegment(const TraceSegment& segment, const BLPoint& point) {
            const double dx = segment.b.x - segment.a.x, dy = segment.b.y - segment.a.y;
            const double lengthSquared = dx * dx + dy * dy;
            if (lengthSquared == 0.0) {
                return segment.a;
            }
            const double t = std::clamp(((point.x - segment.a.x) * dx + (point.y - segment.a.y) * dy) / lengthSquared, 0.0, 1.0);
            return BLPoint(segment.a.x + t * dx, segment.a.y + t * dy);
        }

        double distance(const BLPoint& a, const BLPoint& b) {
            return std::hypot(a.x - b.x, a.y - b.y);
        }

        // Where two segments cross; false for parallel ones and for segments that miss each other.
        bool crossing(const TraceSegment& p, const TraceSegment& q, BLPoint& at) {
            const double rx = p.b.x - p.a.x, ry = p.b.y - p.a.y, sx = q.b.x - q.a.x, sy = q.b.y - q.a.y;
            const double denominator = rx * sy - ry * sx;
            if (denominator == 0.0) {
                return false;
            }
            const double t = ((q.a.x - p.a.x) * sy - (q.a.y - p.a.y) * sx) / denominator;
            const double u = ((q.a.x - p.a.x) * ry - (q.a.y - p.a.y) * rx) / denominator;
            if (t < 0.0 || t > 1.0 || u < 0.0 || u > 1.0) {
                return false;
            }
            at = BLPoint(p.a.x + t * rx, p.a.y + t * ry);
            return true;
        }

        SnapResult::Kind kindOf(TraceSnapPoint::Kind kind) {
            switch (kind) {
                case TraceSnapPoint::Kind::Midpoint:
                    return SnapResult::Kind::Midpoint;
                case TraceSnapPoint::Kind::Center:
                    return SnapResult::Kind::Center;
                default:
                    return SnapResult::Kind::Corner;
            }
        }

        constexpr std::pair<ArtworkSnaps::Kind, SnapResult::Kind> kArtworkKinds[] = {
            {ArtworkSnaps::Kind::Anchor, SnapResult::Kind::Anchor},     {ArtworkSnaps::Kind::Corner, SnapResult::Kind::Corner},
            {ArtworkSnaps::Kind::Center, SnapResult::Kind::Center},     {ArtworkSnaps::Kind::Baseline, SnapResult::Kind::Baseline},
            {ArtworkSnaps::Kind::Midpoint, SnapResult::Kind::Midpoint}, {ArtworkSnaps::Kind::Path, SnapResult::Kind::Path}};

        void take(SnapResult& result, const ArtworkSnaps::Hit& hit, int strength) {
            result.point = hit.at;
            for (const auto& [from, to] : kArtworkKinds) {
                if (from == hit.kind) {
                    result.kind = to;
                }
            }
            result.heldX = result.heldY = true;
            result.strength = strength;
        }

    }

    const char* SnapResult::kindName(Kind kind) {
        switch (kind) {
            case Kind::Corner:
                return "corner";
            case Kind::Midpoint:
                return "midpoint";
            case Kind::Center:
                return "center";
            case Kind::Intersection:
                return "intersection";
            case Kind::Edge:
                return "edge";
            case Kind::Guide:
                return "guide";
            case Kind::Align:
                return "align";
            case Kind::Anchor:
                return "anchor";
            case Kind::Path:
                return "path";
            case Kind::Baseline:
                return "baseline";
            case Kind::Grid:
                return "grid";
            default:
                return "none";
        }
    }

    std::optional<SnapResult::Kind> SnapResult::kindFromName(const std::string& name) {
        for (const Kind kind : {Kind::Corner, Kind::Midpoint, Kind::Center, Kind::Intersection, Kind::Edge, Kind::Guide, Kind::Align, Kind::Anchor,
                                Kind::Path, Kind::Baseline, Kind::Grid}) {
            if (name == kindName(kind)) {
                return kind;
            }
        }
        return std::nullopt;
    }

    const char* SnapResult::labelOf(Kind kind) {
        switch (kind) {
            case Kind::None:
                return "";
            case Kind::Center:
                return "centre";
            case Kind::Intersection:
                return "crossing";
            case Kind::Align:
                return "aligned";
            case Kind::Path:
                return "on path";
            default:
                return kindName(kind);
        }
    }

    const ArtworkSnaps* Snapper::artworkNow() const {
        if (artwork_ != nullptr) {
            artwork_->refresh();
        }
        return artwork_;
    }

    unsigned Snapper::artworkKinds() const {
        unsigned kinds = 0;
        for (const auto& [from, to] : kArtworkKinds) {
            if (wants(to)) {
                kinds |= ArtworkSnaps::bit(from);
            }
        }
        return kinds;
    }

    double Snapper::gridStep() const {
        const SnapOptions on = this->on();
        return on.grid && std::isfinite(on.gridSize) && on.gridSize > 0.0 && wants(SnapResult::Kind::Grid) ? on.gridSize : 0.0;
    }

    BLPoint Snapper::gridZero() const { return heldZero_ ? *heldZero_ : document_.rulerZero(); }

    void Snapper::leaveOutArtboard(const NodeRef& artboard) {
        leftOut_ = artboard;
        heldZero_ = artboard.valid() ? std::make_optional(document_.rulerZero()) : std::nullopt;
    }

    std::vector<TraceItem> Snapper::artboardOutlines() const {
        std::vector<TraceItem> outlines;
        if (on().artboards) {
            for (const NodeRef& node : document_.artboards()) {
                if (node == leftOut_) {
                    continue;
                }
                const BLRect rect = document_.artboard(node).rect;
                outlines.push_back(TraceItem::rect(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h));
            }
        }
        return outlines;
    }

    SnapResult Snapper::snap(const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude, bool useRig) const {
        return snapTo(point, zoom, exclude, useRig, true);
    }

    SnapResult Snapper::snapTo(const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude, bool useRig, bool paths) const {
        SnapResult result;
        result.point = point;
        if (!(zoom > 0.0)) {
            return result;
        }
        const SnapOptions on = this->on();
        if (!on.enabled) {
            return result;
        }
        useRig = useRig && on.perspective && document_.trace().guidesShown();
        const double reach = kPixels / zoom;
        const TraceLayer& trace = document_.trace();

        double best = reach;
        const auto takePoints = [&](const TraceItem& item) {
            for (const TraceSnapPoint& target : item.snapPoints()) {
                const double d = distance(point, target.point);
                if (d <= best && wants(kindOf(target.kind))) {
                    best = d;
                    result.point = target.point;
                    result.kind = kindOf(target.kind);
                }
            }
        };
        const std::vector<TraceItem> boards = artboardOutlines();
        for (const TraceItem& board : boards) {
            takePoints(board);
        }
        if (trace.visible()) {
            for (std::size_t i = 0; i < trace.items().size() && on.points; ++i) {
                if (!excluded(exclude, i)) {
                    takePoints(trace.items()[i]);
                }
            }
            for (const BLPoint& vanishing : useRig && wants(SnapResult::Kind::Center) ? trace.perspective().points() : std::vector<BLPoint>()) {
                if (distance(point, vanishing) <= best) {
                    best = distance(point, vanishing);
                    result.point = vanishing;
                    result.kind = SnapResult::Kind::Center;
                }
            }
            for (std::size_t i = 0; i < trace.items().size() && on.crossings && wants(SnapResult::Kind::Intersection); ++i) {
                if (excluded(exclude, i)) {
                    continue;
                }
                for (std::size_t j = i + 1; j < trace.items().size(); ++j) {
                    if (excluded(exclude, j)) {
                        continue;
                    }
                    for (const TraceSegment& first : trace.items()[i].segments()) {
                        for (const TraceSegment& second : trace.items()[j].segments()) {
                            BLPoint at;
                            if (crossing(first, second, at) && distance(point, at) <= best) {
                                best = distance(point, at);
                                result.point = at;
                                result.kind = SnapResult::Kind::Intersection;
                            }
                        }
                    }
                }
            }
        }

        const bool horizon = useRig && trace.visible() && trace.perspective().hasHorizon() && wants(SnapResult::Kind::Guide);
        const bool guidesOn = document_.guidesVisible() && on.guides && wants(SnapResult::Kind::Guide);
        std::optional<double> x, y;
        double bestX = reach, bestY = reach;
        if (horizon && std::abs(point.y - trace.perspective().horizon()) <= bestY) {
            bestY = std::abs(point.y - trace.perspective().horizon());
            y = trace.perspective().horizon();
        }
        for (const Guide& guide : document_.guides()) {
            if (!guidesOn) {
                break;
            }
            const double d = std::abs((guide.vertical ? point.x : point.y) - guide.position);
            if (guide.vertical && d <= bestX) {
                bestX = d;
                x = guide.position;
            } else if (!guide.vertical && d <= bestY) {
                bestY = d;
                y = guide.position;
            }
        }
        const bool guided = x || y;
        if (const double step = gridStep(); step > 0.0) {
            const BLPoint zero = gridZero();
            const auto lineNear = [&](double at, double from) {
                const double line = from + std::round((at - from) / step) * step;
                return std::abs(at - line) <= reach ? std::make_optional(line) : std::nullopt;
            };
            x = x ? x : lineNear(point.x, zero.x);
            y = y ? y : lineNear(point.y, zero.y);
        }
        const SnapResult::Kind lineKind = guided ? SnapResult::Kind::Guide : SnapResult::Kind::Grid;

        const ArtworkSnaps* artwork = on.artwork ? artworkNow() : nullptr;
        const std::optional<ArtworkSnaps::Hit> near = artwork != nullptr ? artwork->pointNear(point, reach, artworkKinds()) : std::nullopt;
        const bool midpoint = near && near->kind == ArtworkSnaps::Kind::Midpoint;
        // A guide goes before the artwork, but not before a point of it that is on the guide.
        const bool offGuide = near && ((x && std::abs(near->at.x - *x) > 1e-6) || (y && std::abs(near->at.y - *y) > 1e-6));
        if (result.snapped()) {
            result.heldX = result.heldY = true;
            result.strength = 2;
            if (near && !midpoint && !offGuide && near->distance < best) {
                take(result, *near, 2);
            }
            return result;
        }
        if (near && !offGuide) {
            take(result, *near, midpoint ? 1 : 2);
            return result;
        }

        const bool edges = wants(SnapResult::Kind::Edge);
        for (std::size_t i = 0; i < boards.size() && edges; ++i) {
            for (const TraceSegment& segment : boards[i].segments()) {
                const BLPoint onEdge = nearestOnSegment(segment, point);
                const double d = distance(point, onEdge);
                if (d <= best) {
                    best = d;
                    result.point = onEdge;
                    result.kind = SnapResult::Kind::Edge;
                    result.heldX = segment.a.x == segment.b.x;
                    result.heldY = !result.heldX;
                }
            }
        }
        if (trace.visible()) {
            for (std::size_t i = 0; i < trace.items().size() && on.edges && edges; ++i) {
                if (excluded(exclude, i)) {
                    continue;
                }
                for (const TraceSegment& segment : trace.items()[i].segments()) {
                    const BLPoint onEdge = nearestOnSegment(segment, point);
                    const double d = distance(point, onEdge);
                    if (d <= best) {
                        best = d;
                        result.point = onEdge;
                        result.kind = SnapResult::Kind::Edge;
                        result.heldX = result.heldY = true;
                    }
                }
            }
            BLPoint onFan;
            if (useRig && edges && trace.perspective().nearestFanPoint(point, best, onFan) && distance(point, onFan) <= best) {
                best = distance(point, onFan);
                result.point = onFan;
                result.kind = SnapResult::Kind::Edge;
                result.heldX = result.heldY = true;
            }
        }

        if (paths && artwork != nullptr && !x && !y) {
            if (const std::optional<ArtworkSnaps::Hit> hit = artwork->pathNear(point, best, artworkKinds()); hit && (!result.snapped() || hit->distance < best)) {
                take(result, *hit, 0);
            }
        }
        if (x.has_value()) {
            result.point.x = *x;
            result.heldX = true;
            result.kind = lineKind;
        }
        if (y.has_value()) {
            result.point.y = *y;
            result.heldY = true;
            result.kind = lineKind;
        }
        return result;
    }

    void Snapper::lineUp(SnapResult& result, const Lines& lines) {
        if (!lines.x && !lines.y) {
            return;
        }
        result.references = 0;
        if (lines.x) {
            result.point.x = lines.x->target.x;
            result.reference = lines.x->target;
            result.smart = lines.x->smart;
            result.references = 1;
        }
        if (lines.y) {
            result.point.y = lines.y->target.y;
            (lines.x ? result.reference2 : result.reference) = lines.y->target;
            (lines.x ? result.smart2 : result.smart) = lines.y->smart;
            ++result.references;
        }
        result.end = result.end2 = result.point;
        result.kind = SnapResult::Kind::Align;
    }

    SnapResult Snapper::snapAligned(const BLPoint& point, double zoom, const std::vector<BLPoint>& extra, const std::vector<std::size_t>& exclude) const {
        SnapResult result = snap(point, zoom, exclude);
        if (!result.snapped()) {
            return align(point, zoom, extra, exclude);
        }
        if (result.heldX && result.heldY) {
            return result;
        }
        Lines lines = linesOf(point, zoom, extra, exclude);
        if (result.heldX || (lines.x && lines.x->target.x == point.x)) {
            lines.x.reset();
        }
        if (result.heldY || (lines.y && lines.y->target.y == point.y)) {
            lines.y.reset();
        }
        lineUp(result, lines);
        return result;
    }

    SnapResult Snapper::snapAxis(const BLPoint& point, double zoom, bool vertical) const {
        const SnapResult hit = snap(point, zoom);
        if (hit.snapped() && (vertical ? hit.heldX : hit.heldY)) {
            return hit;
        }
        Lines lines = linesOf(point, zoom, {}, {});
        (vertical ? lines.y : lines.x).reset();
        SnapResult result;
        result.point = point;
        lineUp(result, lines);
        return result;
    }

    SnapResult Snapper::snapHandle(const BLPoint& anchor, const BLPoint& end, bool onRay, double zoom, const std::vector<BLPoint>& extra) const {
        SnapResult result;
        result.point = end;
        const double length = distance(anchor, end);
        if (length <= 0.0) {
            return result;
        }
        const SnapResult hit = onRay ? snapOnRay(anchor, BLPoint((end.x - anchor.x) / length, (end.y - anchor.y) / length), end, zoom)
                                     : snapAligned(end, zoom, extra);
        return distance(hit.point, anchor) > 1e-6 ? hit : result;
    }

    SnapResult Snapper::align(const BLPoint& point, double zoom, const std::vector<BLPoint>& extra, const std::vector<std::size_t>& exclude) const {
        SnapResult result;
        result.point = point;
        lineUp(result, linesOf(point, zoom, extra, exclude));
        return result;
    }

    Snapper::Lines Snapper::linesOf(const BLPoint& point, double zoom, const std::vector<BLPoint>& extra, const std::vector<std::size_t>& exclude) const {
        Lines lines;
        const SnapOptions on = this->on();
        if (!(zoom > 0.0) || !on.enabled || !wants(SnapResult::Kind::Align)) {
            return lines;
        }
        const double reach = kPixels / zoom;
        if (on.lineUp) {
            const auto consider = [&](const BLPoint& target) {
                const double dx = std::abs(point.x - target.x), dy = std::abs(point.y - target.y);
                if (dx <= (lines.x ? lines.x->distance : reach)) {
                    lines.x = Lines::Line{target, dx, false};
                }
                if (dy <= (lines.y ? lines.y->distance : reach)) {
                    lines.y = Lines::Line{target, dy, false};
                }
            };
            for (const TraceItem& board : artboardOutlines()) {
                for (const TraceSnapPoint& target : board.snapPoints()) {
                    consider(target.point);
                }
            }
            const TraceLayer& trace = document_.trace();
            for (std::size_t i = 0; i < trace.items().size() && trace.visible(); ++i) {
                if (excluded(exclude, i)) {
                    continue;
                }
                for (const TraceSnapPoint& target : trace.items()[i].snapPoints()) {
                    consider(target.point);
                }
            }
            for (const BLPoint& target : extra) {
                consider(target);
            }
        }
        if (const ArtworkSnaps* artwork = on.smartGuides ? artworkNow() : nullptr) {
            const std::optional<ArtworkSnaps::Hit> x = artwork->lineNear(point, reach, true), y = artwork->lineNear(point, reach, false);
            if (x && (!lines.x || x->distance < lines.x->distance)) {
                lines.x = Lines::Line{x->at, x->distance, true};
            }
            if (y && (!lines.y || y->distance < lines.y->distance)) {
                lines.y = Lines::Line{y->at, y->distance, true};
            }
        }
        return lines;
    }

    std::optional<Snapper::RayLock> Snapper::perspectiveLock(const BLPoint& origin, const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude) const {
        const SnapOptions snapOn = on();
        const TraceLayer& trace = document_.trace();
        if (!(zoom > 0.0) || !trace.guidesShown() || !snapOn.enabled || !snapOn.perspective) {
            return std::nullopt;
        }
        const BLPoint raw(point.x - origin.x, point.y - origin.y);
        const double length = std::hypot(raw.x, raw.y);
        if (length * zoom < 4.0) {
            return std::nullopt;
        }
        const double limit = std::sin(kRayDegrees * 3.14159265358979323846 / 180.0);
        for (const BLPoint& ray : trace.perspective().rayDirections(origin)) {
            if (std::abs(raw.x * ray.y - raw.y * ray.x) / length >= limit) {
                continue;
            }
            const double sign = raw.x * ray.x + raw.y * ray.y < 0.0 ? -1.0 : 1.0;
            const BLPoint direction(ray.x * sign, ray.y * sign);
            const double along = std::abs(raw.x * ray.x + raw.y * ray.y);
            const BLPoint onRay(origin.x + direction.x * along, origin.y + direction.y * along);
            RayLock lock;
            lock.direction = direction;
            lock.snap = snapOnRay(origin, direction, onRay, zoom, exclude);
            lock.point = lock.snap.snapped() ? lock.snap.point : onRay;
            return lock;
        }
        return std::nullopt;
    }

    SnapResult Snapper::snapOnRay(const BLPoint& origin, const BLPoint& direction, const BLPoint& point, double zoom,
                                  const std::vector<std::size_t>& exclude) const {
        SnapResult result;
        result.point = point;
        if (!(zoom > 0.0)) {
            return result;
        }
        const SnapOptions on = this->on();
        if (!on.enabled) {
            return result;
        }
        double best = kPixels / zoom;
        const auto consider = [&](const BLPoint& at, SnapResult::Kind kind, const BLPoint* lineUp = nullptr, bool smart = false) {
            const bool ahead = (at.x - origin.x) * direction.x + (at.y - origin.y) * direction.y > 1e-3;   // not the origin itself
            const double d = distance(point, at);
            // A line-up only wins when strictly nearer, so a crossing or a guide at the same spot keeps its own mark.
            if (ahead && (lineUp != nullptr ? d < best : d <= best)) {
                best = d;
                result.point = at;
                result.kind = kind;
                result.references = 0;
                if (lineUp != nullptr) {
                    result.reference = *lineUp;
                    result.end = at;
                    result.smart = smart;
                    result.references = 1;
                }
            }
        };
        const TraceLayer& trace = document_.trace();
        const TraceSegment ray{origin, BLPoint(origin.x + direction.x * 1e6, origin.y + direction.y * 1e6)};
        const auto takeCrossings = [&](const TraceItem& item) {
            for (const TraceSegment& segment : item.segments()) {
                BLPoint at;
                if (crossing(ray, segment, at)) {
                    consider(at, SnapResult::Kind::Intersection);
                }
            }
        };
        const auto takeY = [&](const BLPoint& target, bool smart) {
            if (direction.y != 0.0) {
                const double t = (target.y - origin.y) / direction.y;
                consider(BLPoint(origin.x + direction.x * t, target.y), SnapResult::Kind::Align, &target, smart);
            }
        };
        const auto takeX = [&](const BLPoint& target, bool smart) {
            if (direction.x != 0.0) {
                const double t = (target.x - origin.x) / direction.x;
                consider(BLPoint(target.x, origin.y + direction.y * t), SnapResult::Kind::Align, &target, smart);
            }
        };
        const auto takeLineUps = [&](const TraceItem& item) {
            for (const TraceSnapPoint& target : item.snapPoints()) {
                takeY(target.point, false);
                takeX(target.point, false);
            }
        };
        const std::vector<TraceItem> boards = artboardOutlines();
        for (const TraceItem& board : boards) {
            takeCrossings(board);
        }
        for (std::size_t i = 0; i < trace.items().size() && trace.visible() && on.crossings; ++i) {
            if (!excluded(exclude, i)) {
                takeCrossings(trace.items()[i]);
            }
        }
        if (const double step = gridStep(); step > 0.0) {
            const BLPoint zero = gridZero();
            const auto takeLine = [&](double at, double from, double start, double along) {
                if (along == 0.0) {
                    return;
                }
                for (const double line : {std::floor((at - from) / step), std::ceil((at - from) / step)}) {
                    const double t = (from + line * step - start) / along;
                    consider(BLPoint(origin.x + direction.x * t, origin.y + direction.y * t), SnapResult::Kind::Grid);
                }
            };
            takeLine(point.x, zero.x, origin.x, direction.x);
            takeLine(point.y, zero.y, origin.y, direction.y);
        }
        if (document_.guidesVisible() && on.guides) {
            for (const Guide& guide : document_.guides()) {
                const double along = guide.vertical ? direction.x : direction.y;
                if (along == 0.0) {
                    continue;
                }
                const double t = (guide.position - (guide.vertical ? origin.x : origin.y)) / along;
                consider(BLPoint(origin.x + direction.x * t, origin.y + direction.y * t), SnapResult::Kind::Guide);
            }
        }
        for (std::size_t i = 0; i < boards.size() && on.lineUp; ++i) {
            takeLineUps(boards[i]);
        }
        for (std::size_t i = 0; i < trace.items().size() && trace.visible() && on.lineUp; ++i) {
            if (!excluded(exclude, i)) {
                takeLineUps(trace.items()[i]);
            }
        }
        if (const ArtworkSnaps* artwork = on.artwork || on.smartGuides ? artworkNow() : nullptr) {
            const double reach = kPixels / zoom;
            if (on.artwork) {
                for (const BLPoint& at : artwork->crossings(origin, direction, point, reach)) {
                    consider(at, SnapResult::Kind::Intersection);
                }
            }
            if (on.smartGuides) {
                if (const std::optional<ArtworkSnaps::Hit> hit = artwork->lineNear(point, reach, true)) {
                    takeX(hit->at, true);
                }
                if (const std::optional<ArtworkSnaps::Hit> hit = artwork->lineNear(point, reach, false)) {
                    takeY(hit->at, true);
                }
            }
        }
        return result;
    }

    Snapper::MoveResult Snapper::snapMove(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom,
                                          const std::vector<std::size_t>& exclude) const {
        return pull(points, delta, zoom, exclude, true);
    }

    Snapper::MoveResult Snapper::move(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom, const std::vector<std::size_t>& exclude) const {
        MoveResult result = pull(points, delta, zoom, exclude, false);
        if (!result.hit.snapped()) {
            result = alignMove(points, delta, zoom, exclude);
        }
        return result.hit.snapped() ? result : pull(points, delta, zoom, exclude, true);
    }

    Snapper::MoveResult Snapper::pull(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom, const std::vector<std::size_t>& exclude,
                                      bool paths) const {
        MoveResult result;
        result.delta = delta;
        double smallest = 0.0;
        for (const BLPoint& start : points) {
            const BLPoint moved(start.x + delta.x, start.y + delta.y);
            const SnapResult hit = snapTo(moved, zoom, exclude, true, paths);
            if (!hit.snapped()) {
                continue;
            }
            const BLPoint pull(hit.point.x - moved.x, hit.point.y - moved.y);
            const double size = std::hypot(pull.x, pull.y);
            // Landing on a point (corner, midpoint, centre) beats sliding along an edge or a guide, however short that slide is.
            // Two of the grid's lines beat one, or a side near a line would keep the shape's corner off the other.
            const auto gridLines = [](const SnapResult& each) { return each.kind == SnapResult::Kind::Grid ? int(each.heldX) + int(each.heldY) : 0; };
            const bool both = hit.kind == result.hit.kind && gridLines(hit) != gridLines(result.hit);
            const bool better = !result.hit.snapped() || hit.strength > result.hit.strength ||
                                (hit.strength == result.hit.strength && (both ? gridLines(hit) > gridLines(result.hit) : size < smallest));
            if (better) {
                smallest = size;
                result.delta = BLPoint(delta.x + pull.x, delta.y + pull.y);
                result.hit = hit;
            }
        }
        return result;
    }

    Snapper::MoveResult Snapper::alignMove(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom,
                                           const std::vector<std::size_t>& exclude) const {
        MoveResult result;
        result.delta = delta;
        Lines best;
        BLPoint startX, startY;
        for (const BLPoint& start : points) {
            const Lines lines = linesOf(BLPoint(start.x + delta.x, start.y + delta.y), zoom, {}, exclude);
            if (lines.x && (!best.x || lines.x->distance < best.x->distance)) {
                best.x = lines.x;
                startX = start;
            }
            if (lines.y && (!best.y || lines.y->distance < best.y->distance)) {
                best.y = lines.y;
                startY = start;
            }
        }
        if (!best.x && !best.y) {
            return result;
        }
        if (best.x) {
            result.delta.x = best.x->target.x - startX.x;
        }
        if (best.y) {
            result.delta.y = best.y->target.y - startY.y;
        }
        const auto moved = [&result](const BLPoint& start) { return BLPoint(start.x + result.delta.x, start.y + result.delta.y); };
        lineUp(result.hit, best);
        result.hit.point = result.hit.end = moved(best.x ? startX : startY);
        result.hit.end2 = moved(startY);
        return result;
    }

    void Snapper::paintMarker(BLContext& ctx, const SnapResult& result, const BLPoint& origin, double zoom) {
        if (!result.snapped()) {
            return;
        }
        const double x = origin.x + result.point.x * zoom, y = origin.y + result.point.y * zoom;
        const TraceLook& look = TraceLook::current();
        const double r = look.snapSize;
        ctx.set_stroke_width(1.5);
        ctx.set_stroke_style(BLRgba32(look.snapArgb()));
        if (result.kind == SnapResult::Kind::Align) {
            ctx.set_stroke_width(1.0);
            for (int i = 0; i < result.references && i < 2; ++i) {
                const BLPoint& reference = i == 0 ? result.reference : result.reference2;
                const BLPoint& end = i == 0 ? result.end : result.end2;
                const double rx = origin.x + reference.x * zoom, ry = origin.y + reference.y * zoom;
                const double x = origin.x + end.x * zoom, y = origin.y + end.y * zoom;
                const double length = std::hypot(x - rx, y - ry);
                if (i == 0 ? result.smart : result.smart2) {
                    const double over = length > 0.0 ? 12.0 / length : 0.0;   // how far it goes past both
                    const BLPoint past((x - rx) * over, (y - ry) * over);
                    ctx.stroke_line(BLPoint(rx - past.x, ry - past.y), BLPoint(x + past.x, y + past.y));
                    ctx.stroke_line(BLPoint(rx - 3.0, ry - 3.0), BLPoint(rx + 3.0, ry + 3.0));
                    ctx.stroke_line(BLPoint(rx - 3.0, ry + 3.0), BLPoint(rx + 3.0, ry - 3.0));
                    continue;
                }
                for (double at = 0.0; length > 0.0 && at < length; at += 8.0) {
                    const double from = at / length, to = (std::min)(at + 4.0, length) / length;
                    ctx.stroke_line(BLPoint(rx + (x - rx) * from, ry + (y - ry) * from), BLPoint(rx + (x - rx) * to, ry + (y - ry) * to));
                }
            }
            ctx.set_stroke_width(1.5);
        }
        switch (result.kind) {
            case SnapResult::Kind::Corner:
            case SnapResult::Kind::Anchor:
                ctx.stroke_rect(BLRect(x - r, y - r, 2.0 * r, 2.0 * r));
                break;
            case SnapResult::Kind::Midpoint: {
                BLPath diamond;
                diamond.move_to(x, y - r);
                diamond.line_to(x + r, y);
                diamond.line_to(x, y + r);
                diamond.line_to(x - r, y);
                diamond.close();
                ctx.stroke_path(diamond);
                break;
            }
            case SnapResult::Kind::Center:
                ctx.stroke_circle(BLCircle(x, y, r));
                break;
            case SnapResult::Kind::Intersection:
                ctx.stroke_circle(BLCircle(x, y, r));
                ctx.stroke_line(BLPoint(x - r, y - r), BLPoint(x + r, y + r));
                ctx.stroke_line(BLPoint(x - r, y + r), BLPoint(x + r, y - r));
                break;
            default:
                ctx.stroke_line(BLPoint(x - r, y - r), BLPoint(x + r, y + r));
                ctx.stroke_line(BLPoint(x - r, y + r), BLPoint(x + r, y - r));
                break;
        }
    }

}
