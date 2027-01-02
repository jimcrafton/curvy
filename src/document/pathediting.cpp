#include "curvy/document/pathediting.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/topology.h>

#include <newui/undostack.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curvy {

    namespace {

        constexpr const char* kGeometryNode = "geometry";
        constexpr const char* kGeometryParam = "geometry";
        constexpr const char* kTransformNode = "transform";
        constexpr int kCurveSteps = 32;

        // What may follow a path's geometry node with its points still the shape's own.
        bool keepsPoints(const std::string& type) {
            static const std::array<std::string, 5> types = {kTransformNode, fillNodeType, strokeNodeType, "calligraphy", "strokeScatter"};
            return std::find(types.begin(), types.end(), type) != types.end();
        }

        bool isEdit(const jitnodes::Node& node) { return dynamic_cast<const jitnodes::EditNode*>(&node) != nullptr; }

        jitnodes::EditNode& editNode(SketchDocument& document, const NodeRef& node) { return dynamic_cast<jitnodes::EditNode&>(document.node(node)); }

        jitnodes::GeometryHandle cookNow(SketchDocument& document, const NodeRef& node) {
            jitnodes::Network& network = document.networkOf(node.scope);
            const double time = document.network().time();
            if (network.time() != time) {
                network.setTime(time);
            }
            return document.cook(node);
        }

        const jitnodes::GeometryHandle& geometryOf(SketchDocument& document, const NodeRef& node) {
            return document.node(node).geometryParam(kGeometryParam);
        }

        BLPoint onCurve(const BLPoint p[4], double t) {
            const double u = 1.0 - t;
            const double a = u * u * u, b = 3.0 * u * u * t, c = 3.0 * u * t * t, d = t * t * t;
            return BLPoint(a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x, a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y);
        }

        // The point of a curve nearest `at` when it is nearer than `reach`, which becomes its distance.
        std::optional<double> nearestOn(const BLPoint curve[4], const BLPoint& at, double& reach) {
            const auto [left, right] = std::minmax({curve[0].x, curve[1].x, curve[2].x, curve[3].x});
            const auto [top, bottom] = std::minmax({curve[0].y, curve[1].y, curve[2].y, curve[3].y});
            if (at.x < left - reach || at.x > right + reach || at.y < top - reach || at.y > bottom + reach) {
                return std::nullopt;
            }
            std::optional<double> found;
            BLPoint from = curve[0];
            for (int step = 1; step <= kCurveSteps; ++step) {
                const BLPoint to = onCurve(curve, double(step) / kCurveSteps);
                const double dx = to.x - from.x, dy = to.y - from.y, size = dx * dx + dy * dy;
                const double along = size > 0.0 ? std::clamp(((at.x - from.x) * dx + (at.y - from.y) * dy) / size, 0.0, 1.0) : 0.0;
                const double distance = std::hypot(at.x - from.x - dx * along, at.y - from.y - dy * along);
                if (distance <= reach) {
                    reach = distance;
                    found = (step - 1 + along) / kCurveSteps;
                }
                from = to;
            }
            return found;
        }

        bool samePoints(const PathPoints& a, const PathPoints& b) {
            const auto same = [](const BLPoint& p, const BLPoint& q) { return p.x == q.x && p.y == q.y; };
            return a.contours().size() == b.contours().size() &&
                   std::equal(a.contours().begin(), a.contours().end(), b.contours().begin(), [&](const PathContour& p, const PathContour& q) {
                       return p.closed == q.closed && p.anchors.size() == q.anchors.size() &&
                              std::equal(p.anchors.begin(), p.anchors.end(), q.anchors.begin(), [&](const PathAnchor& m, const PathAnchor& n) {
                                  return m.type == n.type && same(m.at, n.at) && same(m.in, n.in) && same(m.out, n.out);
                              });
                   });
        }

    }

    BLPoint PathShape::shown(const BLPoint& at) const {
        const auto [x, y] = toDocument.apply(at.x, at.y);
        return BLPoint(x, y);
    }

    BLPoint PathShape::pointInside(const BLPoint& at) const {
        const auto [x, y] = toDocument.inverse().apply(at.x, at.y);
        return BLPoint(x, y);
    }

    BLPoint PathShape::inside(double dx, double dy) const {
        const BLPoint zero = pointInside(BLPoint(0.0, 0.0)), moved = pointInside(BLPoint(dx, dy));
        return BLPoint(moved.x - zero.x, moved.y - zero.y);
    }

    std::optional<BLBox> PathShape::boxOf(const std::set<std::size_t>& anchors) const {
        std::optional<BLBox> box;
        for (const std::size_t number : anchors) {
            const std::optional<PathPoints::Place> place = points.find(number);
            if (!place) {
                break;
            }
            const BLPoint at = shown(points.anchor(*place).at);
            box = box ? BLBox(std::min(box->x0, at.x), std::min(box->y0, at.y), std::max(box->x1, at.x), std::max(box->y1, at.y))
                      : BLBox(at.x, at.y, at.x, at.y);
        }
        return box;
    }

    NodeRef storedPathOf(SketchDocument& document, const NodeRef& node) {
        if (!node.valid() || !document.hasNode(node)) {
            return kNoNode;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, node);
        if (chain.empty() || document.node(chain.front()).typeName() != kGeometryNode || !geometryOf(document, chain.front())) {
            return kNoNode;
        }
        const bool own = std::all_of(chain.begin() + 1, chain.end(), [&](const NodeRef& link) { return isEdit(document.node(link)) || keepsPoints(document.node(link).typeName()); });
        return own ? chain.front() : kNoNode;
    }

    NodeRef pointsNodeOf(SketchDocument& document, const NodeRef& node) {
        if (!node.valid() || !document.hasNode(node)) {
            return kNoNode;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, node);
        for (auto link = chain.rbegin(); link != chain.rend(); ++link) {
            if (isEdit(document.node(*link))) {
                return *link;
            }
            if (!keepsPoints(document.node(*link).typeName())) {
                break;
            }
        }
        if (const NodeRef path = storedPathOf(document, node); path.valid()) {
            return path;
        }
        NodeRef found = kNoNode;
        for (const NodeRef& link : chain) {
            if (keepsPoints(document.node(link).typeName())) {
                break;
            }
            found = link;
        }
        return found;
    }

    bool isFreshStroke(SketchDocument& document, const NodeRef& node) {
        const NodeRef last = pointsNodeOf(document, node);
        if (!last.valid() || storedPathOf(document, node).valid()) {
            return false;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, node);
        if (document.node(chain.front()).typeName() != kGeometryNode) {
            return false;
        }
        for (const NodeRef& link : chain) {
            if (document.node(link).isAssetInstance()) {
                return true;
            }
            if (link == last) {
                break;
            }
        }
        return false;
    }

    static std::optional<PathShape> shapeAt(SketchDocument& document, const NodeRef& node, bool rest) {
        if (!node.valid() || !document.hasNode(node)) {
            return std::nullopt;
        }
        PathShape shape;
        shape.node = shapeOf(document, node);
        shape.item = shape.node.valid() ? document.itemOf(shape.node) : kNoNode;
        if (!shape.item.valid() || document.isImage(shape.item) || document.isLight(shape.item) || document.isInstance(shape.item)) {
            return std::nullopt;
        }
        const double time = document.network().time();
        const std::vector<NodeRef> chain = shapeChainOf(document, shape.node);
        shape.stored = storedPathOf(document, shape.node).valid();
        jitnodes::GeometryHandle geometry;
        const NodeRef outline = shape.stored && rest ? shape.node : pointsNodeOf(document, shape.node);
        shape.source = outline;
        if (outline == shape.node && shape.stored) {
            geometry = geometryOf(document, shape.node);
        } else {
            try {
                geometry = cookNow(document, outline);
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }
        if (!geometry || geometry->primitiveCount() == 0) {
            return std::nullopt;
        }
        bool after = false;
        for (const NodeRef& link : chain) {
            if (after && document.node(link).typeName() == kTransformNode) {
                shape.toDocument = shape.toDocument.then(document.transformMatrixAt(link, time));
            }
            after = after || link == outline;
        }
        shape.toDocument = shape.toDocument.then(document.contentToDocument(document.parentOfScope(shape.node.scope)));
        if (!shape.toDocument.invertible()) {
            return std::nullopt;
        }
        shape.points = shape.stored ? PathPoints(*geometry) : PathPoints::welded(*geometry);
        return shape;
    }

    std::optional<PathShape> pathShapeOf(SketchDocument& document, const NodeRef& node) { return shapeAt(document, node, false); }

    std::optional<PathShape> restShapeOf(SketchDocument& document, const NodeRef& node) { return shapeAt(document, node, true); }

    const std::set<std::size_t>* selectedOn(const std::vector<PointSelection>& points, const NodeRef& node) {
        const auto found = std::find_if(points.begin(), points.end(), [&](const PointSelection& part) { return part.node == node; });
        return found == points.end() ? nullptr : &found->anchors;
    }

    std::set<std::size_t> PathHit::anchors() const {
        if (kind == Kind::Segment) {
            const auto [first, second] = shape->points.ends(place.first, segment);
            return shape->points.withShared({first, second});
        }
        return kind == Kind::None ? std::set<std::size_t>() : shape->points.withShared({shape->points.numberOf(place)});
    }

    // ---- What is under the pointer ----

    void PathPicker::look(const jitnodes::GeometryHandle& artwork) {
        if (artwork == artwork_) {
            return;
        }
        artwork_ = artwork;
        entries_.clear();
        shapes_.clear();
        if (!artwork_) {
            return;
        }
        const float* x = artwork_->x();
        const float* y = artwork_->y();
        const std::vector<jitnodes::Primitive>& primitives = artwork_->primitives();
        for (const jitnodes::ShapeRange& range : artwork_->shapes()) {
            if (range.key.empty()) {
                continue;
            }
            constexpr double kFar = std::numeric_limits<double>::max();
            Entry entry{std::string(range.key), BLBox(kFar, kFar, -kFar, -kFar)};
            for (std::uint32_t p = range.first; p < range.first + range.count; ++p) {
                for (const std::uint32_t i : artwork_->primPoints(primitives[p])) {
                    entry.box = BLBox(std::min(entry.box.x0, double(x[i])), std::min(entry.box.y0, double(y[i])),
                                      std::max(entry.box.x1, double(x[i])), std::max(entry.box.y1, double(y[i])));
                }
            }
            entries_.push_back(std::move(entry));
        }
    }

    std::shared_ptr<const PathShape> PathPicker::shape(const NodeRef& node) {
        const auto known = shapes_.find(node);
        if (known != shapes_.end()) {
            return known->second;
        }
        std::shared_ptr<const PathShape> made;
        if (std::optional<PathShape> found = pathShapeOf(document_, node)) {
            const auto same = shapes_.find(found->node);
            made = same != shapes_.end() && same->second ? same->second : std::make_shared<const PathShape>(std::move(*found));
            shapes_[made->node] = made;
        }
        shapes_[node] = made;
        return made;
    }

    const std::set<std::size_t>* PathPicker::selected(const PathShape& shape) const { return selectedOn(selection_.points(), shape.node); }

    bool PathPicker::pickable(const PathShape& shape) const {
        const std::string key = document_.shapeKeyOf(shape.node);
        return document_.shownWithin(shape.item) && !selection_.isShapeKeyDimmed(key) && !selection_.isShapeKeyLocked(key);
    }

    std::vector<std::shared_ptr<const PathShape>> PathPicker::active() {
        std::vector<std::shared_ptr<const PathShape>> shapes;
        const auto add = [&](const NodeRef& node) {
            const std::shared_ptr<const PathShape> found = shape(node);
            if (found && std::find(shapes.begin(), shapes.end(), found) == shapes.end() && pickable(*found)) {
                shapes.push_back(found);
            }
        };
        for (const PointSelection& part : selection_.points()) {
            add(part.node);
        }
        for (const NodeRef& item : selection_.items()) {
            add(item);
        }
        return shapes;
    }

    std::vector<std::pair<PathPoints::Place, bool>> PathPicker::handles(const PathShape& shape, bool all) const {
        std::set<std::pair<PathPoints::Place, bool>> shown;
        const std::set<std::size_t>* chosen = selected(shape);
        std::size_t number = 0;
        for (std::size_t c = 0; c < shape.points.contours().size(); ++c) {
            const PathContour& contour = shape.points.contours()[c];
            const std::size_t count = contour.anchors.size();
            for (std::size_t i = 0; i < count; ++i, ++number) {
                if (!all && (chosen == nullptr || chosen->count(number) == 0)) {
                    continue;
                }
                shown.insert({{c, i}, false});
                shown.insert({{c, i}, true});
                if (i + 1 < count || contour.closed) {
                    shown.insert({{c, (i + 1) % count}, false});
                }
                if (i > 0 || contour.closed) {
                    shown.insert({{c, (i + count - 1) % count}, true});
                }
            }
        }
        std::vector<std::pair<PathPoints::Place, bool>> handles;
        for (const auto& [place, out] : shown) {
            const PathAnchor& anchor = shape.points.anchor(place);
            if (out ? anchor.hasOut() : anchor.hasIn()) {
                handles.push_back({place, out});
            }
        }
        return handles;
    }

    PathHit PathPicker::hit(const BLPoint& at, double pointReach, double segmentReach, bool allHandles) {
        PathHit hit;
        double nearest = pointReach;
        for (const std::shared_ptr<const PathShape>& candidate : active()) {
            for (const auto& [place, out] : handles(*candidate, allHandles)) {
                const PathAnchor& anchor = candidate->points.anchor(place);
                const BLPoint shown = candidate->shown(out ? anchor.out : anchor.in);
                const double distance = std::hypot(shown.x - at.x, shown.y - at.y);
                if (distance <= nearest) {
                    nearest = distance;
                    hit = PathHit{PathHit::Kind::Handle, candidate, place, out, 0, 0.0, shown};
                }
            }
        }
        return hit.kind != PathHit::Kind::None ? hit : hitPath(at, pointReach, segmentReach);
    }

    PathHit PathPicker::hitPath(const BLPoint& at, double pointReach, double segmentReach) {
        PathHit hit;
        std::vector<std::shared_ptr<const PathShape>> shapes = active();
        double nearest = pointReach;
        const double reach = std::max(pointReach, segmentReach);
        for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
            const BLBox& box = entry->box;
            if (at.x < box.x0 - reach || at.x > box.x1 + reach || at.y < box.y0 - reach || at.y > box.y1 + reach) {
                continue;
            }
            if (selection_.isShapeKeyDimmed(entry->key) || selection_.isShapeKeyLocked(entry->key)) {
                continue;
            }
            const std::shared_ptr<const PathShape> found = shape(document_.nodeForShapeKey(entry->key));
            if (found && std::find(shapes.begin(), shapes.end(), found) == shapes.end()) {
                shapes.push_back(found);
            }
        }
        for (const std::shared_ptr<const PathShape>& candidate : shapes) {
            nearest = pointReach;
            for (std::size_t c = 0; c < candidate->points.contours().size(); ++c) {
                const std::vector<PathAnchor>& anchors = candidate->points.contours()[c].anchors;
                for (std::size_t i = 0; i < anchors.size(); ++i) {
                    const BLPoint shown = candidate->shown(anchors[i].at);
                    const double distance = std::hypot(shown.x - at.x, shown.y - at.y);
                    if (distance <= nearest) {
                        nearest = distance;
                        hit = PathHit{PathHit::Kind::Anchor, candidate, {c, i}, false, 0, 0.0, shown};
                    }
                }
            }
            if (hit.kind != PathHit::Kind::None) {
                return hit;
            }
        }
        for (const std::shared_ptr<const PathShape>& candidate : shapes) {
            nearest = segmentReach;
            for (std::size_t c = 0; c < candidate->points.contours().size(); ++c) {
                const PathContour& contour = candidate->points.contours()[c];
                for (std::size_t s = 0; s < contour.segmentCount(); ++s) {
                    BLPoint curve[4];
                    contour.curve(s, curve);
                    for (BLPoint& point : curve) {
                        point = candidate->shown(point);
                    }
                    if (const std::optional<double> t = nearestOn(curve, at, nearest)) {
                        hit = PathHit{PathHit::Kind::Segment, candidate, {c, s}, false, s, *t, onCurve(curve, *t)};
                    }
                }
            }
            if (hit.kind != PathHit::Kind::None) {
                return hit;
            }
        }
        return hit;
    }

    std::vector<PointSelection> PathPicker::inside(const BLBox& box) {
        std::vector<PointSelection> taken;
        for (const Entry& entry : entries_) {
            if (entry.box.x1 < box.x0 || entry.box.x0 > box.x1 || entry.box.y1 < box.y0 || entry.box.y0 > box.y1 ||
                selection_.isShapeKeyDimmed(entry.key) || selection_.isShapeKeyLocked(entry.key)) {
                continue;
            }
            const std::shared_ptr<const PathShape> found = shape(document_.nodeForShapeKey(entry.key));
            if (!found || selectedOn(taken, found->node) != nullptr) {
                continue;
            }
            PointSelection part;
            part.node = found->node;
            std::size_t number = 0;
            for (const PathContour& contour : found->points.contours()) {
                for (const PathAnchor& anchor : contour.anchors) {
                    const BLPoint at = found->shown(anchor.at);
                    if (at.x >= box.x0 && at.x <= box.x1 && at.y >= box.y0 && at.y <= box.y1) {
                        part.anchors.insert(number);
                    }
                    ++number;
                }
            }
            if (!part.anchors.empty()) {
                taken.push_back(std::move(part));
            }
        }
        return taken;
    }

    // ---- Edits ----

    bool PathEditSession::begin(const std::vector<PointSelection>& points, PathEdit what) {
        std::vector<NodeRef> nodes;
        for (const PointSelection& part : points) {
            nodes.push_back(part.node);
        }
        return begin(nodes, what);
    }

    bool PathEditSession::begin(const std::vector<NodeRef>& nodes, PathEdit what) {
        cancel();
        paths_.clear();
        baked_.clear();
        refusal_.clear();
        before_ = document_.snapshotGraph();
        try {
            for (const NodeRef& node : nodes) {
                std::optional<PathShape> shape = what == PathEdit::Change ? restShapeOf(document_, node) : pathShapeOf(document_, node);
                const auto known = [&](const Path& path) { return path.shape.item == shape->item; };
                if (!shape || std::any_of(paths_.begin(), paths_.end(), known) || document_.itemLocked(shape->item)) {
                    continue;
                }
                if (what == PathEdit::Change && !shape->stored) {
                    continue;
                }
                if (what != PathEdit::Change && isFreshStroke(document_, shape->node)) {
                    const NodeRef was = shape->node;
                    touched_ = true;
                    baked_[was] = document_.makePathLive(shape->item);
                    shape = pathShapeOf(document_, baked_[was]);
                    if (!shape) {
                        continue;
                    }
                }
                Path path;
                path.edited = shape->points;
                path.shape = std::move(*shape);
                const bool offsets = what == PathEdit::Offset || (what == PathEdit::Move && (!path.shape.stored || animating_ || document_.autoKey()));
                if (offsets) {
                    if (!addOffsets(path)) {
                        continue;
                    }
                } else {
                    path.geometry = geometryOf(document_, path.shape.node);
                    if (path.shape.source != path.shape.node) {
                        path.rest = restShapeOf(document_, path.shape.node);
                        path.geometry = cookNow(document_, path.shape.source);
                    }
                }
                paths_.push_back(std::move(path));
            }
        } catch (...) {
            cancel();
            throw;
        }
        if (paths_.empty()) {
            cancel();
            return false;
        }
        return true;
    }

    bool PathEditSession::addOffsets(Path& path) {
        path.edit = path.shape.source;
        if (!isEdit(document_.node(path.edit))) {
            touched_ = true;
            path.edit = document_.insertEditNodeLive(path.shape.source);
            path.shape.source = path.edit;
        }
        path.weight = document_.networkOf(path.edit.scope).paramValue(path.edit.id, "weight");
        if (path.weight <= 0.0f) {
            refusal_ = "The weight of '" + document_.node(path.edit).name() + "' is 0: point edits do not show";
            return false;
        }
        path.geometry = cookNow(document_, path.edit);
        path.offsets = editNode(document_, path.edit).offsetsAt(document_.network().time());
        return true;
    }

    void PathEditSession::preview(const std::function<void(const PathShape& shape, PathPoints& points)>& edit) {
        if (!active()) {
            return;
        }
        refusal_.clear();
        touched_ = true;
        for (Path& path : paths_) {
            path.edited = path.shape.points;
            edit(path.shape, path.edited);
            if (path.edit.valid()) {
                writeOffsets(path);
                continue;
            }
            try {
                if (path.rest) {
                    writeRest(path, edit);
                } else {
                    document_.node(path.shape.node).setGeometryParam(kGeometryParam, path.edited.written(*path.geometry));
                }
            } catch (const std::runtime_error& problem) {   // points that come or go in a geometry with a mesh
                refusal_ = problem.what();
                path.onRest = false;
                path.edited = path.shape.points;
            }
        }
        document_.graphReplaced();
    }

    void PathEditSession::writeOffsets(Path& path) {
        const jitnodes::GeometryHandle moved = path.edited.moved(*path.geometry);
        const std::size_t count = path.geometry->pointCount();
        if (moved == nullptr) {
            refusal_ = path.shape.stored ? "Straight segments have no handles to animate: give them some with auto-key off, in the Draw workspace"
                                         : "The straight segments of a live shape have no handles: Make path gives it a path's";
            path.edited = path.shape.points;
        }
        std::map<std::uint32_t, jitnodes::PointOffset> offsets;
        for (const jitnodes::PointOffset& one : path.offsets) {
            offsets[one.point] = one;
        }
        if (moved != nullptr) {
            for (std::uint32_t i = 0; i < count; ++i) {
                const float dx = moved->x()[i] - path.geometry->x()[i], dy = moved->y()[i] - path.geometry->y()[i];
                if (dx != 0.0f || dy != 0.0f) {
                    jitnodes::PointOffset& one = offsets[i];
                    one.point = i;
                    one.dx += dx / path.weight;
                    one.dy += dy / path.weight;
                }
            }
        }
        jitnodes::EditNode::Offsets all;
        for (const auto& [point, one] : offsets) {
            all.push_back(one);
        }
        jitnodes::EditNode& node = editNode(document_, path.edit);
        if (animating_ || document_.autoKey() || !node.keyframes(jitnodes::EditNode::poseParam).empty()) {
            node.keyOffsets(document_.network().time(), all, count);
        } else {
            node.setOffsets(all, count);
        }
    }

    void PathEditSession::writeRest(Path& path, const std::function<void(const PathShape& shape, PathPoints& points)>& edit) {
        const jitnodes::GeometryHandle& own = geometryOf(document_, path.rest->node);
        const jitnodes::GeometryHandle written = path.edited.written(*path.geometry);
        if (written->pointCount() != path.geometry->pointCount() || path.rest->points.anchorCount() != path.shape.points.anchorCount()) {
            // Points came: the offsets keep their indices, and the edit is done to the path as it is without them.
            path.onRest = true;
            path.edited = path.rest->points;
            edit(*path.rest, path.edited);
            document_.node(path.rest->node).setGeometryParam(kGeometryParam, path.edited.written(*own));
            return;
        }
        path.onRest = false;
        PathPoints moved = path.rest->points;
        const auto add = [&path](const BLPoint& rest, const BLPoint& was, const BLPoint& now) {
            const BLPoint a = path.shape.shown(was), b = path.shape.shown(now), by = path.rest->inside(b.x - a.x, b.y - a.y);
            return BLPoint(rest.x + by.x, rest.y + by.y);
        };
        for (std::size_t c = 0; c < moved.contours().size(); ++c) {
            for (std::size_t i = 0; i < moved.contours()[c].anchors.size(); ++i) {
                const PathPoints::Place place(c, i);
                const PathAnchor rest = moved.anchor(place), &was = path.shape.points.anchor(place), &now = path.edited.anchor(place);
                PathAnchor made = rest;
                made.at = add(rest.at, was.at, now.at);
                made.in = !now.hasIn() ? made.at : rest.hasIn() ? add(rest.in, was.in, now.in) : add(rest.at, was.at, now.in);
                made.out = !now.hasOut() ? made.at : rest.hasOut() ? add(rest.out, was.out, now.out) : add(rest.at, was.at, now.out);
                made.type = now.type;
                moved.set(place, made);
            }
        }
        document_.node(path.rest->node).setGeometryParam(kGeometryParam, moved.written(*own));
    }

    bool PathEditSession::commit(const std::string& description) {
        if (!active()) {
            return false;
        }
        const bool changed = std::any_of(paths_.begin(), paths_.end(), [](const Path& path) {
            return !samePoints(path.onRest ? path.rest->points : path.shape.points, path.edited);
        });
        if (!changed) {
            const std::string why = refusal_;
            cancel();
            refusal_ = why;
            return false;
        }
        const jitnodes::GraphSnapshot before = std::move(*before_);
        before_.reset();
        paths_.clear();
        touched_ = false;
        document_.commitGraphEdit(before, description);
        return true;
    }

    void PathEditSession::cancel() {
        if (!active()) {
            return;
        }
        const jitnodes::GraphSnapshot before = std::move(*before_);
        before_.reset();
        paths_.clear();
        baked_.clear();
        if (touched_) {
            touched_ = false;
            document_.restoreGraph(before);
        }
    }

    std::vector<PointSelection> PathEditSession::renamed(std::vector<PointSelection> points) const {
        for (PointSelection& part : points) {
            if (const auto found = baked_.find(part.node); found != baked_.end()) {
                part.node = found->second;
            }
        }
        return points;
    }

    bool offsetPathPoints(SketchDocument& document, const NodeRef& node, const std::set<std::size_t>& anchors, double dx, double dy) {
        const std::optional<PathShape> shape = pathShapeOf(document, node);
        if (!shape) {
            throw std::runtime_error("the object has no points to edit");
        }
        if (document.itemLocked(shape->item)) {
            throw std::runtime_error("'" + document.itemLabel(shape->item) + "' is locked");
        }
        PathEditSession session(document);
        if (!session.begin(std::vector<NodeRef>{shape->node}, PathEdit::Offset)) {
            throw std::runtime_error(session.refusal().empty() ? "the object takes no point edits" : session.refusal());
        }
        session.preview([&](const PathShape&, PathPoints& points) { points.move(anchors, dx, dy); });
        return session.commit("Edit Points");
    }

    NodeRef editNodeOf(SketchDocument& document, const NodeRef& node) {
        if (!node.valid() || !document.hasNode(node)) {
            return kNoNode;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, node);
        const auto found = std::find_if(chain.rbegin(), chain.rend(), [&](const NodeRef& link) { return isEdit(document.node(link)); });
        return found == chain.rend() ? kNoNode : *found;
    }

    std::size_t editedAnchorCount(SketchDocument& document, const NodeRef& edit) {
        std::set<std::uint32_t> moved;
        for (const jitnodes::EditNode::Pose& pose : editNode(document, edit).poses()) {
            for (const jitnodes::PointOffset& one : jitnodes::EditNode::readOffsets(pose.offsets)) {
                moved.insert(one.point);
            }
        }
        const std::optional<PathShape> shape = moved.empty() ? std::nullopt : pathShapeOf(document, edit);
        if (!shape) {
            return 0;
        }
        std::set<std::uint32_t> edited;   // by point, which several contours may share
        for (const PathContour& contour : shape->points.contours()) {
            for (const PathAnchor& anchor : contour.anchors) {
                if (moved.count(anchor.point) != 0 || (anchor.hasIn() && moved.count(anchor.inPoint) != 0) ||
                    (anchor.hasOut() && moved.count(anchor.outPoint) != 0)) {
                    edited.insert(anchor.point);
                }
            }
        }
        return edited.size();
    }

    std::string pointEditHint(SketchDocument& document, const NodeRef& node) {
        if (!node.valid() || !document.hasNode(node)) {
            return std::string();
        }
        for (const NodeRef& link : isEdit(document.node(node)) ? std::vector<NodeRef>{node} : shapeChainOf(document, node)) {
            const auto* edit = dynamic_cast<const jitnodes::EditNode*>(&document.node(link));
            const jitnodes::NodeId input = edit != nullptr && edit->edited() ? document.networkOf(link.scope).inputOf(link.id, 0) : jitnodes::invalidNodeId;
            if (input == jitnodes::invalidNodeId) {
                continue;
            }
            std::size_t now = 0;
            try {
                now = cookNow(document, NodeRef(link.scope, input))->pointCount();
            } catch (const std::exception&) {
                continue;   // the node that fails says so itself
            }
            if (now != edit->editedPointCount()) {
                return "The point edits of " + document.itemLabel(link) + " were made on " + std::to_string(edit->editedPointCount()) + " points, it has " +
                       std::to_string(now) + " now: they may sit on other points (Clear is in the Node panel)";
            }
        }
        return std::string();
    }

    void clearPointEdits(SketchDocument& document, const NodeRef& edit) {
        const jitnodes::GraphSnapshot before = document.snapshotGraph();
        editNode(document, edit).clear();
        document.commitGraphEdit(before, "Clear Point Edits");
    }

    std::size_t deletePathPoints(SketchDocument& document, const std::vector<PointSelection>& points) {
        std::size_t removed = 0;
        std::vector<NodeRef> emptied, kept;
        for (const PointSelection& part : points) {
            std::optional<PathShape> shape = restShapeOf(document, part.node);
            if (!shape || !shape->stored || document.itemLocked(shape->item)) {
                continue;
            }
            std::set<std::size_t> there = part.anchors;
            there.erase(there.lower_bound(shape->points.anchorCount()), there.end());
            const std::size_t gone = shape->points.onePerPoint(there).size();
            if (gone == 0) {
                continue;
            }
            removed += gone;
            shape->points.remove(part.anchors);
            const bool nothingLeft = shape->points.contours().empty() && !jitnodes::hasMeshes(*geometryOf(document, shape->node));
            (nothingLeft ? emptied : kept).push_back(shape->node);
        }
        if (removed == 0) {
            return 0;
        }
        const std::string step = "Delete Points";
        const std::size_t mark = document.undoStack().depth();
        PathEditSession session(document);
        if (session.begin(kept)) {
            session.preview([&points](const PathShape& shape, PathPoints& edited) { edited.remove(*selectedOn(points, shape.node)); });
            if (!session.commit(step) && !session.refusal().empty()) {
                throw std::runtime_error(session.refusal());
            }
        }
        if (!emptied.empty()) {
            document.removeItems(emptied);
        }
        document.undoStack().mergeSince(mark, step);
        return removed;
    }

    namespace {

        PathShape openEnd(SketchDocument& document, const PathEnd& end) {
            std::optional<PathShape> shape = restShapeOf(document, end.node);
            if (!shape || !shape->stored || end.contour >= shape->points.contours().size() || shape->points.contours()[end.contour].closed) {
                throw std::runtime_error("the path it was drawn from has changed");
            }
            if (document.itemLocked(shape->item)) {
                throw std::runtime_error("'" + document.itemLabel(shape->item) + "' is locked");
            }
            return std::move(*shape);
        }

        // The geometry of `other` moved into the space of `shape`, after the one of `shape`.
        jitnodes::GeometryHandle withOther(const jitnodes::Geometry& geometry, const PathShape& shape, const jitnodes::Geometry& other, const PathShape& from) {
            jitnodes::Geometry moved = other;
            const std::string& key = geometry.shapeKey(0);
            for (std::size_t p = 0; p < moved.primitiveCount(); ++p) {
                moved.setShapeKey(p, key);
            }
            const jitnodes::Matrix2D matrix = from.toDocument.then(shape.toDocument.inverse());
            float* x = moved.x();
            float* y = moved.y();
            for (std::size_t i = 0; i < moved.pointCount(); ++i) {
                const auto [px, py] = matrix.apply(double(x[i]), double(y[i]));
                x[i] = float(px);
                y[i] = float(py);
            }
            if (!moved.hasAttrib(jitnodes::AttribClass::point, pointTypeAttrib)) {
                PathPoints::writeTypes(moved);
            }
            auto both = std::make_shared<jitnodes::Geometry>(geometry);
            // A path without pen widths is one wide everywhere.
            if (both->hasPointAttrib("w") != moved.hasPointAttrib("w")) {
                jitnodes::Geometry& plain = moved.hasPointAttrib("w") ? *both : moved;
                auto& widths = plain.pointAttrib("w");
                std::fill(widths.begin(), widths.end(), 1.0f);
            }
            both->append(moved);
            return both;
        }

    }

    bool extendPath(SketchDocument& document, const PathExtension& extension, const std::string& description) {
        if (extension.anchors.size() < 2 && !extension.closes && !extension.to) {
            return false;
        }
        const PathShape shape = openEnd(document, extension.from);
        jitnodes::GeometryHandle source = geometryOf(document, shape.node);
        std::optional<PathShape> other;
        std::size_t target = extension.from.contour;
        bool targetLast = !extension.from.last;
        if (extension.to) {
            const PathShape found = openEnd(document, *extension.to);
            target = extension.to->contour;
            targetLast = extension.to->last;
            if (found.node != shape.node) {
                target += shape.points.contours().size();
                source = withOther(*source, shape, *geometryOf(document, found.node), found);
                other = found;
            }
        }
        PathPoints points(*source);
        const std::size_t contour = extension.from.contour;
        const auto endOf = [&points](std::size_t index, bool last) { return PathPoints::Place(index, last ? points.contours()[index].anchors.size() - 1 : 0); };
        std::vector<PathAnchor> drawn;
        for (const PathAnchor& anchor : extension.anchors) {
            PathAnchor inside = anchor;
            inside.at = shape.pointInside(anchor.at);
            inside.in = anchor.hasIn() ? shape.pointInside(anchor.in) : inside.at;
            inside.out = anchor.hasOut() ? shape.pointInside(anchor.out) : inside.at;
            drawn.push_back(inside);
        }
        // The far end first: the anchors drawn change the numbers of a contour drawn on from its first anchor.
        if (extension.toHandle) {
            points.placeHandle(endOf(target, targetLast), targetLast, shape.pointInside(*extension.toHandle));
        }
        if (!drawn.empty()) {
            if (drawn.front().hasOut()) {
                points.placeHandle(endOf(contour, extension.from.last), extension.from.last, drawn.front().out);
            }
            drawn.erase(drawn.begin());
            points.extend(contour, extension.from.last, drawn);
        }
        if (extension.closes) {
            points.close(contour, extension.merge);
        } else if (extension.to) {
            points.join(contour, extension.from.last, target, targetLast, extension.merge);
        }

        const std::size_t mark = document.undoStack().depth();
        const jitnodes::GraphSnapshot before = document.snapshotGraph();
        document.node(shape.node).setGeometryParam(kGeometryParam, points.written(*source));
        document.commitGraphEdit(before, description);
        if (other) {
            document.removeItems({other->item});
            document.undoStack().mergeSince(mark, description);
        }
        return true;
    }

}
