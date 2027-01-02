#include "curvy/document/artworksnaps.h"

#include "curvy/document/imagenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/document/textpath.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>
#include <string_view>

namespace curvy {

    namespace {

        constexpr int kMostCells = 256;               // along each side
        constexpr int kCurveSteps = 24;
        constexpr std::uint32_t kManyPoints = 16;     // a polyline with more is a curve drawn as lines (a circle): only where it turns are anchors
        constexpr double kTurn = 0.26;                // radians
        constexpr std::size_t kFewAnchors = 64;
        constexpr double kFar = std::numeric_limits<double>::max();

        bool same(const BLPoint& a, const BLPoint& b) { return a.x == b.x && a.y == b.y; }

        double distance(const BLPoint& a, const BLPoint& b) { return std::hypot(a.x - b.x, a.y - b.y); }

        BLPoint mixed(const BLPoint& a, const BLPoint& b, double t) { return BLPoint(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

        BLPoint onCurve(const BLPoint p[4], double t) {
            const double u = 1.0 - t, a = u * u * u, b = 3.0 * u * u * t, c = 3.0 * u * t * t, d = t * t * t;
            return BLPoint(a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x, a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y);
        }

        BLPoint nearestOnLine(const BLPoint& a, const BLPoint& b, const BLPoint& at) {
            const double dx = b.x - a.x, dy = b.y - a.y, size = dx * dx + dy * dy;
            return size > 0.0 ? mixed(a, b, std::clamp(((at.x - a.x) * dx + (at.y - a.y) * dy) / size, 0.0, 1.0)) : a;
        }

        ArtworkSnaps::Segment lineOf(const BLPoint& a, const BLPoint& b, ArtworkSnaps::Kind kind = ArtworkSnaps::Kind::Path) {
            return ArtworkSnaps::Segment{{a, mixed(a, b, 1.0 / 3.0), mixed(a, b, 2.0 / 3.0), b}, true, kind};
        }

        void include(BLBox& box, const BLPoint& at) {
            box = BLBox(std::min(box.x0, at.x), std::min(box.y0, at.y), std::max(box.x1, at.x), std::max(box.y1, at.y));
        }

        BLBox boxOf(const BLPoint curve[4]) {
            BLBox box(kFar, kFar, -kFar, -kFar);
            for (int i = 0; i < 4; ++i) {
                include(box, curve[i]);
            }
            return box;
        }

        // The object's part of a shape key: without the part of its node's shape and the copy.
        std::string_view ownerOf(std::string_view key) { return key.substr(0, key.find_first_of("#@")); }

        bool turns(const BLPoint& before, const BLPoint& at, const BLPoint& after) {
            const double ax = at.x - before.x, ay = at.y - before.y, bx = after.x - at.x, by = after.y - at.y;
            return std::abs(std::atan2(ax * by - ay * bx, ax * bx + ay * by)) > kTurn;
        }

    }

    void ArtworkSnaps::look(const jitnodes::GeometryHandle& artwork, const std::optional<BLRect>& area, bool locked) {
        if (held_) {
            return;
        }
        const auto sameArea = [this, &area] {
            return area.has_value() == area_.has_value() &&
                   (!area || (area->x == area_->x && area->y == area_->y && area->w == area_->w && area->h == area_->h));
        };
        const std::uint64_t revision = document_.network().touchRevision();
        if (looked_ && artwork == artwork_ && revision == revision_ && locked == withLocked_ && sameArea()) {
            return;
        }
        looked_ = true;
        artwork_ = artwork;
        area_ = area;
        revision_ = revision;
        withLocked_ = locked;
        if (!holding_) {
            build({}, {});
        }
    }

    void ArtworkSnaps::hold(const std::vector<NodeRef>& items, const std::vector<Moving>& paths) {
        held_ = false;
        holding_ = true;
        refresh();
        holding_ = false;
        std::set<std::uint32_t> without;
        const auto leave = [&](const NodeRef& node) {
            if (!node.valid() || !document_.hasNode(node)) {
                return;
            }
            without.insert(document_.node(node).uid());
            if (const NodeRef item = document_.itemOf(node); item.valid()) {
                without.insert(document_.node(item).uid());
            }
        };
        for (const NodeRef& item : items) {
            leave(item);
        }
        for (const Moving& path : paths) {
            leave(path.shape.item);
        }
        build(without, paths);
        held_ = true;
    }

    void ArtworkSnaps::release() {
        held_ = false;
        looked_ = false;
    }

    // ---- Reading the artwork ----

    void ArtworkSnaps::build(const std::set<std::uint32_t>& without, const std::vector<Moving>& paths) {
        targets_.clear();
        segments_.clear();
        locked_.clear();
        if (artwork_) {
            addShapes(without);
        }
        for (const Moving& path : paths) {
            addPath(path);
        }
        index();
    }

    void ArtworkSnaps::addTarget(const BLPoint& at, Kind kind) {
        if (!std::isfinite(at.x) || !std::isfinite(at.y)) {
            return;
        }
        if (area_ && (at.x < area_->x || at.x > area_->x + area_->w || at.y < area_->y || at.y > area_->y + area_->h)) {
            return;
        }
        targets_.push_back(Target{at, kind});
    }

    void ArtworkSnaps::addSegment(const Segment& segment) {
        const BLBox box = boxOf(segment.curve);
        if (!std::isfinite(box.x0 + box.y0 + box.x1 + box.y1)) {
            return;
        }
        if (area_ && (box.x1 < area_->x || box.x0 > area_->x + area_->w || box.y1 < area_->y || box.y0 > area_->y + area_->h)) {
            return;
        }
        segments_.push_back(segment);
    }

    bool ArtworkSnaps::objectLocked(std::uint32_t uid) {
        const auto known = locked_.find(uid);
        if (known != locked_.end()) {
            return known->second;
        }
        const NodeRef ref = document_.nodeOfUid(uid);
        const bool locked = ref.valid() && dynamic_cast<const ObjectNode*>(&document_.node(ref)) != nullptr && document_.node(ref).getFloat("locked") >= 0.5f;
        locked_[uid] = locked;
        return locked;
    }

    void ArtworkSnaps::addShapes(const std::set<std::uint32_t>& without) {
        const jitnodes::Geometry& geometry = *artwork_;
        const float* x = geometry.x();
        const float* y = geometry.y();
        const std::vector<jitnodes::Primitive>& primitives = geometry.primitives();
        const PictureColumns pictures(geometry);
        const auto point = [&](std::uint32_t i) { return BLPoint(double(x[i]), double(y[i])); };
        const std::vector<jitnodes::ShapeRange> shapes = geometry.shapes();
        for (std::size_t first = 0, next = 0; first < shapes.size(); first = next) {
            // The parts of one node's shape (a text's letters) are one shape with one box.
            const std::string_view owner = ownerOf(shapes[first].key);
            const bool copy = shapes[first].key.find('@') != std::string_view::npos;
            next = first + 1;
            while (!owner.empty() && !copy && next < shapes.size() && shapes[next].key.size() > owner.size() && ownerOf(shapes[next].key) == owner &&
                   shapes[next].key.find('@') == std::string_view::npos) {
                ++next;
            }
            const std::uint32_t begin = shapes[first].first, end = shapes[next - 1].first + shapes[next - 1].count;
            BLBox box(kFar, kFar, -kFar, -kFar);
            bool outline = false;
            for (std::uint32_t p = begin; p < end; ++p) {
                const jitnodes::PrimPoints points = geometry.primPoints(primitives[p]);
                outline = outline || points.size() > 1;   // a light has one point
                for (const std::uint32_t i : points) {
                    include(box, point(i));
                }
            }
            if (!outline || (area_ && (box.x1 < area_->x || box.x0 > area_->x + area_->w || box.y1 < area_->y || box.y0 > area_->y + area_->h))) {
                continue;
            }
            const std::vector<std::uint32_t> uids = document_.shownUids(std::string(shapes[first].key));
            const bool left = std::any_of(uids.begin(), uids.end(), [&](std::uint32_t uid) { return without.count(uid) != 0; });
            if (left || (!withLocked_ && std::any_of(uids.begin(), uids.end(), [this](std::uint32_t uid) { return objectLocked(uid); }))) {
                continue;
            }
            const std::size_t anchorsFrom = targets_.size();
            if (shapes[first].key.find('#') != std::string_view::npos && uids.size() > 1) {
                const NodeRef object = document_.nodeOfUid(uids[uids.size() - 2]);
                if (object.valid() && document_.isText(object)) {
                    if (!copy) {
                        addText(object);
                    }
                    addBox(box, anchorsFrom);
                    continue;
                }
            }
            box = BLBox(kFar, kFar, -kFar, -kFar);
            for (std::uint32_t p = begin; p < end; ++p) {
                const jitnodes::Primitive& primitive = primitives[p];
                const jitnodes::PrimPoints points = geometry.primPoints(primitive);
                if (const std::uint32_t cell = jitnodes::cellPoints(primitive.kind); cell != 0) {   // the corners of a mesh, each once
                    std::set<std::uint32_t> corners;
                    for (std::uint32_t i = 0; i < points.size(); ++i) {
                        include(box, point(points[i]));
                        if (cell == 3 || (i % cell < 12 && i % cell % 3 == 0)) {
                            corners.insert(points[i]);
                        }
                    }
                    for (const std::uint32_t corner : corners) {
                        addTarget(point(corner), Kind::Anchor);
                    }
                    continue;
                }
                const std::uint32_t curves = jitnodes::cubicSegments(primitive);
                if (points.size() < 2 || (primitive.kind == jitnodes::PrimKind::cubic && curves == 0)) {
                    continue;
                }
                const std::uint32_t step = curves > 0 ? 3 : 1;
                const std::uint32_t count = curves > 0 ? curves : (primitive.closed ? points.size() : points.size() - 1);
                const std::uint32_t anchors = primitive.closed ? count : count + 1;
                const auto at = [&](std::uint32_t i) { return point(points[i % points.size()]); };
                const Kind kind = pictures.on(p) ? Kind::Corner : Kind::Anchor;
                const bool drawn = curves == 0 && points.size() > kManyPoints;
                for (std::uint32_t a = 0; a < anchors; ++a) {
                    const BLPoint here = at(a * step);
                    include(box, here);
                    if ((a > 0 && same(here, at((a - 1) * step))) || (a > 0 && a + 1 == anchors && primitive.closed && same(here, at(0)))) {
                        continue;   // the second of the two anchors a generator gives a sharp corner
                    }
                    const bool inside = primitive.closed || (a > 0 && a + 1 < anchors);
                    if (drawn && inside && !turns(at((a + anchors - 1) * step), here, at(a * step + step))) {
                        continue;
                    }
                    addTarget(here, kind);
                }
                for (std::uint32_t s = 0; s < count; ++s) {
                    const BLPoint from = at(s * step), to = at(s * step + step);
                    Segment segment = lineOf(from, to);
                    if (curves > 0) {
                        const BLPoint out = at(s * 3 + 1), in = at(s * 3 + 2);
                        if (same(from, to) && same(from, out) && same(to, in)) {
                            continue;
                        }
                        segment = Segment{{from, out, in, to}, false, Kind::Path};
                        // The box of what is drawn, not of its handles.
                        for (int i = 1; i < kCurveSteps; ++i) {
                            include(box, onCurve(segment.curve, double(i) / kCurveSteps));
                        }
                    } else if (same(from, to)) {
                        continue;
                    }
                    if (!drawn) {
                        addTarget(segment.straight ? mixed(from, to, 0.5) : onCurve(segment.curve, 0.5), Kind::Midpoint);
                    }
                    addSegment(segment);
                }
            }
            if (box.x0 <= box.x1) {
                addBox(box, anchorsFrom);
            }
        }
    }

    void ArtworkSnaps::addBox(const BLBox& box, std::size_t anchorsFrom) {
        const std::size_t anchorsTo = targets_.size();
        const auto add = [&](double px, double py, Kind kind) {
            const BLPoint at(px, py);
            if (anchorsTo - anchorsFrom <= kFewAnchors) {
                for (std::size_t i = anchorsFrom; i < anchorsTo; ++i) {
                    if (same(targets_[i].at, at)) {
                        return;
                    }
                }
            }
            addTarget(at, kind);
        };
        const double mx = (box.x0 + box.x1) / 2.0, my = (box.y0 + box.y1) / 2.0;
        add(mx, my, Kind::Center);
        if (box.x0 == box.x1 || box.y0 == box.y1) {
            return;   // an upright or level line: its box is the line
        }
        add(box.x0, box.y0, Kind::Corner);
        add(box.x1, box.y0, Kind::Corner);
        add(box.x1, box.y1, Kind::Corner);
        add(box.x0, box.y1, Kind::Corner);
        add(mx, box.y0, Kind::Midpoint);
        add(box.x1, my, Kind::Midpoint);
        add(mx, box.y1, Kind::Midpoint);
        add(box.x0, my, Kind::Midpoint);
    }

    void ArtworkSnaps::addText(const NodeRef& text) {
        const TextPlace place = document_.textPlace(text);
        if (place.bend || !place.usable()) {
            return;
        }
        const TextLayout layout = textLayoutOf(document_.node(document_.textNodeOf(text)));
        for (std::size_t i = 0; i < std::min(layout.shown, layout.lines.size()); ++i) {
            const LaidLine& line = layout.lines[i];
            if (line.width <= 0.0) {
                continue;
            }
            const BLPoint from = place.apply(line.left, line.baseline), to = place.apply(line.left + line.width, line.baseline);
            addTarget(from, Kind::Baseline);
            addTarget(to, Kind::Baseline);
            addSegment(lineOf(from, to, Kind::Baseline));
        }
    }

    void ArtworkSnaps::addPath(const Moving& path) {
        const PathPoints& points = path.shape.points;
        std::size_t number = 0;
        for (const PathContour& contour : points.contours()) {
            const std::size_t count = contour.anchors.size();
            const auto moves = [&](std::size_t anchor) { return path.anchors.count(number + anchor % count) != 0; };
            const bool drawn = !contour.cubic && count > kManyPoints;
            for (std::size_t a = 0; a < count; ++a) {
                const bool inside = contour.closed || (a > 0 && a + 1 < count);
                const bool plain = drawn && inside && !turns(contour.anchors[(a + count - 1) % count].at, contour.anchors[a].at, contour.anchors[(a + 1) % count].at);
                if (!moves(a) && !plain) {
                    addTarget(path.shape.shown(contour.anchors[a].at), Kind::Anchor);
                }
            }
            for (std::size_t s = 0; s < contour.segmentCount(); ++s) {
                if (moves(s) || moves(s + 1)) {
                    continue;
                }
                Segment segment;
                contour.curve(s, segment.curve);
                for (BLPoint& point : segment.curve) {
                    point = path.shape.shown(point);
                }
                if (!drawn) {
                    addTarget(onCurve(segment.curve, 0.5), Kind::Midpoint);
                }
                addSegment(segment);
            }
            number += count;
        }
    }

    // ---- Finding ----

    void ArtworkSnaps::index() {
        columns_ = rows_ = 0;
        targetCells_ = Buckets();
        segmentCells_ = Buckets();
        byX_.clear();
        byY_.clear();
        if (targets_.empty() && segments_.empty()) {
            return;
        }
        if (area_) {
            bounds_ = BLBox(area_->x, area_->y, area_->x + area_->w, area_->y + area_->h);
        } else {
            bounds_ = BLBox(kFar, kFar, -kFar, -kFar);
            for (const Target& target : targets_) {
                include(bounds_, target.at);
            }
            for (const Segment& segment : segments_) {
                const BLBox box = boxOf(segment.curve);
                include(bounds_, BLPoint(box.x0, box.y0));
                include(bounds_, BLPoint(box.x1, box.y1));
            }
        }
        columns_ = rows_ = std::clamp(int(std::sqrt(double(targets_.size() + segments_.size()) / 4.0)), 1, kMostCells);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> covered;
        covered.reserve(targets_.size());
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            const BLPoint& at = targets_[i].at;
            const Cells cell = cellsOf(BLBox(at.x, at.y, at.x, at.y));
            covered.push_back({std::uint32_t(cell.y0 * columns_ + cell.x0), std::uint32_t(i)});
            if (linesUp(targets_[i].kind)) {
                byX_.push_back(std::uint32_t(i));
            }
        }
        targetCells_ = sorted(covered, std::size_t(columns_ * rows_));
        covered.clear();
        for (std::size_t i = 0; i < segments_.size(); ++i) {
            cover(segments_[i].curve, 0, std::uint32_t(i), covered);
        }
        segmentCells_ = sorted(covered, std::size_t(columns_ * rows_));
        byY_ = byX_;
        std::sort(byX_.begin(), byX_.end(), [this](std::uint32_t a, std::uint32_t b) {
            const BLPoint &p = targets_[a].at, &q = targets_[b].at;
            return p.x != q.x ? p.x < q.x : p.y != q.y ? p.y < q.y : a < b;
        });
        std::sort(byY_.begin(), byY_.end(), [this](std::uint32_t a, std::uint32_t b) {
            const BLPoint &p = targets_[a].at, &q = targets_[b].at;
            return p.y != q.y ? p.y < q.y : p.x != q.x ? p.x < q.x : a < b;
        });
    }

    ArtworkSnaps::Cells ArtworkSnaps::cellsOf(const BLBox& box) const {
        const double width = std::max(bounds_.x1 - bounds_.x0, 1e-9), height = std::max(bounds_.y1 - bounds_.y0, 1e-9);
        const auto cell = [](double share, int count) { return int(std::clamp(std::floor(share * count), 0.0, double(count - 1))); };
        Cells cells;
        cells.x0 = cell((box.x0 - bounds_.x0) / width, columns_);
        cells.x1 = cell((box.x1 - bounds_.x0) / width, columns_);
        cells.y0 = cell((box.y0 - bounds_.y0) / height, rows_);
        cells.y1 = cell((box.y1 - bounds_.y0) / height, rows_);
        return cells;
    }

    void ArtworkSnaps::cover(const BLPoint curve[4], int depth, std::uint32_t entry, std::vector<std::pair<std::uint32_t, std::uint32_t>>& covered) const {
        const BLBox box = boxOf(curve);
        if (box.x1 < bounds_.x0 || box.x0 > bounds_.x1 || box.y1 < bounds_.y0 || box.y0 > bounds_.y1) {
            return;
        }
        const Cells cells = cellsOf(box);
        if (cells.x0 == cells.x1 || cells.y0 == cells.y1 || depth >= 12) {
            for (int row = cells.y0; row <= cells.y1; ++row) {
                for (int column = cells.x0; column <= cells.x1; ++column) {
                    covered.push_back({std::uint32_t(row * columns_ + column), entry});
                }
            }
            return;
        }
        const BLPoint a = mixed(curve[0], curve[1], 0.5), b = mixed(curve[1], curve[2], 0.5), c = mixed(curve[2], curve[3], 0.5);
        const BLPoint d = mixed(a, b, 0.5), e = mixed(b, c, 0.5), middle = mixed(d, e, 0.5);
        const BLPoint before[4] = {curve[0], a, d, middle}, after[4] = {middle, e, c, curve[3]};
        cover(before, depth + 1, entry, covered);
        cover(after, depth + 1, entry, covered);
    }

    ArtworkSnaps::Buckets ArtworkSnaps::sorted(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& covered, std::size_t cells) {
        Buckets buckets;
        buckets.starts.assign(cells + 1, 0);
        for (const auto& [cell, entry] : covered) {
            ++buckets.starts[cell + 1];
        }
        for (std::size_t i = 1; i < buckets.starts.size(); ++i) {
            buckets.starts[i] += buckets.starts[i - 1];
        }
        std::vector<std::uint32_t> next(buckets.starts.begin(), buckets.starts.end() - 1);
        buckets.entries.resize(covered.size());
        for (const auto& [cell, entry] : covered) {
            buckets.entries[next[cell]++] = entry;
        }
        return buckets;
    }

    BLPoint ArtworkSnaps::nearestOn(const Segment& segment, const BLPoint& at) {
        const BLPoint* p = segment.curve;
        if (segment.straight) {
            return nearestOnLine(p[0], p[3], at);
        }
        double best = kFar, t = 0.0;
        for (int i = 0; i <= kCurveSteps; ++i) {
            const double here = double(i) / kCurveSteps, d = distance(onCurve(p, here), at);
            if (d < best) {
                best = d;
                t = here;
            }
        }
        double low = std::max(0.0, t - 1.0 / kCurveSteps), high = std::min(1.0, t + 1.0 / kCurveSteps);
        for (int i = 0; i < 40; ++i) {
            const double one = low + (high - low) / 3.0, two = high - (high - low) / 3.0;
            if (distance(onCurve(p, one), at) <= distance(onCurve(p, two), at)) {
                high = two;
            } else {
                low = one;
            }
        }
        return onCurve(p, (low + high) / 2.0);
    }

    std::optional<ArtworkSnaps::Hit> ArtworkSnaps::pointNear(const BLPoint& at, double reach, unsigned kinds) const {
        if (columns_ == 0) {
            return std::nullopt;
        }
        std::optional<Hit> point, midpoint;
        std::uint32_t pointEntry = 0, midpointEntry = 0;
        const Cells cells = cellsOf(BLBox(at.x - reach, at.y - reach, at.x + reach, at.y + reach));
        for (int row = cells.y0; row <= cells.y1; ++row) {
            for (int column = cells.x0; column <= cells.x1; ++column) {
                const std::size_t cell = std::size_t(row * columns_ + column);
                for (std::uint32_t i = targetCells_.starts[cell]; i < targetCells_.starts[cell + 1]; ++i) {
                    const std::uint32_t entry = targetCells_.entries[i];
                    const Target& target = targets_[entry];
                    const double d = distance(target.at, at);
                    if (d > reach || (kinds & bit(target.kind)) == 0) {
                        continue;
                    }
                    std::optional<Hit>& best = target.kind == Kind::Midpoint ? midpoint : point;
                    std::uint32_t& bestEntry = target.kind == Kind::Midpoint ? midpointEntry : pointEntry;
                    if (!best || d < best->distance || (d == best->distance && entry < bestEntry)) {
                        best = Hit{target.at, target.kind, d};
                        bestEntry = entry;
                    }
                }
            }
        }
        return point ? point : midpoint;
    }

    std::optional<ArtworkSnaps::Hit> ArtworkSnaps::pathNear(const BLPoint& at, double reach, unsigned kinds) const {
        if (columns_ == 0) {
            return std::nullopt;
        }
        std::optional<Hit> best;
        std::uint32_t bestEntry = 0;
        const Cells cells = cellsOf(BLBox(at.x - reach, at.y - reach, at.x + reach, at.y + reach));
        for (int row = cells.y0; row <= cells.y1; ++row) {
            for (int column = cells.x0; column <= cells.x1; ++column) {
                const std::size_t cell = std::size_t(row * columns_ + column);
                for (std::uint32_t i = segmentCells_.starts[cell]; i < segmentCells_.starts[cell + 1]; ++i) {
                    const std::uint32_t entry = segmentCells_.entries[i];
                    const Segment& segment = segments_[entry];
                    const BLBox box = boxOf(segment.curve);
                    if ((kinds & bit(segment.kind)) == 0 || at.x < box.x0 - reach || at.x > box.x1 + reach || at.y < box.y0 - reach || at.y > box.y1 + reach) {
                        continue;
                    }
                    const BLPoint on = nearestOn(segment, at);
                    const double d = distance(on, at);
                    if (d <= reach && (!best || d < best->distance || (d == best->distance && entry < bestEntry))) {
                        best = Hit{on, segment.kind, d};
                        bestEntry = entry;
                    }
                }
            }
        }
        return best;
    }

    std::optional<ArtworkSnaps::Hit> ArtworkSnaps::lineNear(const BLPoint& at, double reach, bool vertical, unsigned kinds) const {
        const std::vector<std::uint32_t>& order = vertical ? byX_ : byY_;
        const auto along = [&](std::uint32_t i) { return vertical ? targets_[i].at.x : targets_[i].at.y; };
        const auto across = [&](std::uint32_t i) { return vertical ? targets_[i].at.y : targets_[i].at.x; };
        const auto wanted = [&](std::uint32_t i) { return (kinds & bit(targets_[i].kind)) != 0; };
        const double value = vertical ? at.x : at.y, beside = vertical ? at.y : at.x;
        const auto from = std::lower_bound(order.begin(), order.end(), value, [&](std::uint32_t i, double v) { return along(i) < v; });
        auto up = from;
        while (up != order.end() && along(*up) - value <= reach && !wanted(*up)) {
            ++up;
        }
        auto down = from;
        while (down != order.begin() && value - along(*(down - 1)) <= reach && !wanted(*(down - 1))) {
            --down;
        }
        std::optional<double> nearest;
        if (up != order.end() && along(*up) - value <= reach) {
            nearest = along(*up);
        }
        if (down != order.begin() && value - along(*(down - 1)) <= reach && (!nearest || value - along(*(down - 1)) < *nearest - value)) {
            nearest = along(*(down - 1));
        }
        if (!nearest) {
            return std::nullopt;
        }
        const auto group = std::lower_bound(order.begin(), order.end(), *nearest, [&](std::uint32_t i, double v) { return along(i) < v; });
        const auto groupEnd = std::upper_bound(group, order.end(), *nearest, [&](double v, std::uint32_t i) { return v < along(i); });
        const auto middle = std::lower_bound(group, groupEnd, beside, [&](std::uint32_t i, double v) { return across(i) < v; });
        std::optional<std::uint32_t> best;
        for (auto i = middle; i != groupEnd; ++i) {
            if (wanted(*i)) {
                best = *i;
                break;
            }
        }
        for (auto i = middle; i != group; --i) {
            if (wanted(*(i - 1))) {
                if (!best || beside - across(*(i - 1)) < across(*best) - beside) {
                    best = *(i - 1);
                }
                break;
            }
        }
        return best ? std::make_optional(Hit{targets_[*best].at, targets_[*best].kind, std::abs(*nearest - value)}) : std::nullopt;
    }

    std::vector<BLPoint> ArtworkSnaps::crossings(const BLPoint& from, const BLPoint& direction, const BLPoint& at, double reach) const {
        std::vector<BLPoint> found;
        if (columns_ == 0) {
            return found;
        }
        const auto side = [&](const BLPoint& p) { return (p.x - from.x) * direction.y - (p.y - from.y) * direction.x; };
        const Cells cells = cellsOf(BLBox(at.x - reach, at.y - reach, at.x + reach, at.y + reach));
        std::set<std::uint32_t> seen;
        for (int row = cells.y0; row <= cells.y1; ++row) {
            for (int column = cells.x0; column <= cells.x1; ++column) {
                const std::size_t cell = std::size_t(row * columns_ + column);
                for (std::uint32_t i = segmentCells_.starts[cell]; i < segmentCells_.starts[cell + 1]; ++i) {
                    const std::uint32_t entry = segmentCells_.entries[i];
                    if (!seen.insert(entry).second) {
                        continue;
                    }
                    const Segment& segment = segments_[entry];
                    const int steps = segment.straight ? 1 : kCurveSteps;
                    for (int s = 0; s < steps; ++s) {
                        double low = double(s) / steps, high = double(s + 1) / steps;
                        const double before = side(onCurve(segment.curve, low)), after = side(onCurve(segment.curve, high));
                        if ((before < 0.0) == (after < 0.0)) {
                            continue;
                        }
                        for (int halving = 0; halving < 50; ++halving) {
                            const double middle = (low + high) / 2.0;
                            ((side(onCurve(segment.curve, middle)) < 0.0) == (before < 0.0) ? low : high) = middle;
                        }
                        const BLPoint cross = onCurve(segment.curve, (low + high) / 2.0);
                        if (distance(cross, at) <= reach) {
                            found.push_back(cross);
                        }
                    }
                }
            }
        }
        return found;
    }

}
