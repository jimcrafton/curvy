#include "curvy/io/instanceshapes.h"

#include "curvy/document/graphdocument.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/paintcolumns.h"

#include <blend2d/blend2d.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using jitnodes::InstanceNode;
    using jitnodes::Matrix2D;
    using jitnodes::Network;

    InstanceShapes::InstanceShapes(const Network& root, const jitnodes::Geometry& geometry)
        : root_(root), geometry_(geometry), paths_(geometry), shapes_(geometry.shapes()) {
        index(root);
    }

    void InstanceShapes::index(const Network& network) {
        for (const jitnodes::NodeId id : network.nodeIds()) {
            const jitnodes::Node& node = network.node(id);
            byUid_[&network][node.uid()] = const_cast<jitnodes::Node*>(&node);
            if (const Network* child = node.childNetwork()) {
                index(*child);
            }
        }
    }

    std::vector<jitnodes::Node*> InstanceShapes::nodesOf(const std::string& key) const {
        std::vector<jitnodes::Node*> nodes;
        const Network* network = &root_;
        for (const std::uint32_t uid : GraphDocument::uidsOfShapeKey(key)) {
            const auto inside = network != nullptr ? byUid_.find(network) : byUid_.end();
            jitnodes::Node* node = nullptr;
            if (inside != byUid_.end()) {
                const auto found = inside->second.find(uid);
                node = found != inside->second.end() ? found->second : nullptr;
            }
            nodes.push_back(node);
            network = node != nullptr ? node->childNetwork() : nullptr;
        }
        return nodes;
    }

    std::optional<InstanceShapes::Place> InstanceShapes::placeAt(std::size_t shape, std::size_t last, std::size_t depth, double frame) {
        if (shapes_[shape].key.empty()) {
            return std::nullopt;
        }
        const std::string key(shapes_[shape].key);
        const std::vector<jitnodes::Node*> nodes = nodesOf(key);
        Place place;
        for (std::size_t k = depth; k < nodes.size() && place.instance == nullptr; ++k) {
            place.instance = dynamic_cast<const InstanceNode*>(nodes[k]);
            place.depth = k;
        }
        const auto [network, id] = place.instance != nullptr ? place.instance->definition() : std::pair<const Network*, jitnodes::NodeId>();
        if (network == nullptr) {
            return std::nullopt;
        }
        place.symbol = &network->node(id);
        const std::vector<std::uint32_t> uids = GraphDocument::uidsOfShapeKey(key);
        place.first = shape;
        place.last = shape + 1;
        for (; place.last < last; ++place.last) {
            const std::vector<std::uint32_t> other = GraphDocument::uidsOfShapeKey(std::string(shapes_[place.last].key));
            if (other.size() <= place.depth || !std::equal(uids.begin(), uids.begin() + std::ptrdiff_t(place.depth) + 1, other.begin())) {
                break;
            }
        }
        for (std::size_t k = place.depth + 1; k > 0; --k) {
            if (const auto* subnet = dynamic_cast<const jitnodes::SubnetNode*>(nodes[k - 1])) {
                place.toPage = place.toPage.then(subnet->objectMatrix());
            }
        }
        place.frame = place.instance->frameAt(frame);
        place.ownValues = place.instance->hasOwnValues();
        if (!place.ownValues) {
            std::vector<Place>& known = drawings_[{place.symbol->uid(), std::llround(place.frame * 1000.0)}];
            for (const Place& each : known) {
                if (sameDrawing(each, place)) {
                    place.drawing = each.drawing;
                    return place;
                }
            }
            place.newDrawing = true;
            place.drawing = drawingCount_++;
            known.push_back(place);
            return place;
        }
        place.newDrawing = true;
        place.drawing = drawingCount_++;
        return place;
    }

    // A symbol may read what differs from one instance to the next (where it is on the page), and a stroke keeps its width in an instance
    // of another size, so what was drawn is compared.
    bool InstanceShapes::sameDrawing(const Place& a, const Place& b) const {
        if (a.last - a.first != b.last - b.first || !a.toPage.invertible() || !b.toPage.invertible()) {
            return false;
        }
        const Matrix2D m = a.toPage.inverse().then(b.toPage);
        const double scale = std::sqrt(std::fabs(m.determinant()));
        const double slack = 1e-5 * (std::max)(scale, 1.0);
        const bool similar = (std::fabs(m.a - m.d) < slack && std::fabs(m.b + m.c) < slack) || (std::fabs(m.a + m.d) < slack && std::fabs(m.b - m.c) < slack);
        const auto column = [this](const char* name) -> const float* {
            const jitnodes::AttribArray* found = geometry_.findAttrib(jitnodes::AttribClass::primitive, name);
            return found != nullptr ? found->floats().data() : nullptr;
        };
        std::vector<const float*> looks;
        for (const char* name : {"fill.r", "fill.g", "fill.b", "fill.a", "fill.evenOdd", "fill.intensity", "stroke.r", "stroke.g", "stroke.b", "stroke.a", "stroke.intensity"}) {
            if (const float* values = column(name)) {
                looks.push_back(values);
            }
        }
        const float* strokeAlpha = column("stroke.a");
        const float* width = column("stroke.width");
        const PictureColumns pictures(geometry_);
        PaintColumns fills(geometry_, "fill"), strokes(geometry_, "stroke");
        const auto near = [](const BLPoint& p, const BLPoint& q) {
            const double tolerance = 0.01 + 1e-5 * (std::max)(std::fabs(q.x), std::fabs(q.y));
            return std::fabs(p.x - q.x) <= tolerance && std::fabs(p.y - q.y) <= tolerance;
        };
        const auto moved = [&m](const BLPoint& p) {
            const auto [x, y] = m.apply(p.x, p.y);
            return BLPoint(x, y);
        };
        for (std::size_t s = 0; s < a.last - a.first; ++s) {
            const jitnodes::ShapeRange& one = shapes_[a.first + s];
            const jitnodes::ShapeRange& other = shapes_[b.first + s];
            const std::uint32_t i = one.first, j = other.first;
            if (std::any_of(looks.begin(), looks.end(), [i, j](const float* values) { return values[i] != values[j]; })) {
                return false;
            }
            if (width != nullptr && strokeAlpha != nullptr && strokeAlpha[i] > 0.0f && width[i] > 0.0f &&
                (!similar || std::fabs(double(width[i]) * scale - double(width[j])) > 1e-3 * double(width[j]))) {
                return false;
            }
            for (PaintColumns* paints : {&fills, &strokes}) {
                if (paints->id(i) != paints->id(j)) {
                    return false;
                }
                if (paints->on(i)) {
                    const PaintColumns::Placed& p = paints->at(one);
                    const PaintColumns::Placed& q = paints->at(other);
                    for (const BLPoint corner : {p.start, p.end, BLPoint(p.start.x - p.end.y + p.start.y, p.start.y + p.end.x - p.start.x)}) {
                        if (!near(moved(p.place().map_point(corner)), q.place().map_point(corner))) {
                            return false;
                        }
                    }
                }
            }
            if (pictures.on(i) != pictures.on(j)) {
                return false;
            }
            if (pictures.on(i)) {
                const PictureColumns::Fill p = pictures.at(i), q = pictures.at(j);
                const std::optional<BLMatrix2D> from = pictures.placeOf(i, 1.0, 1.0), to = pictures.placeOf(j, 1.0, 1.0);
                if (p.key != q.key || p.opacity != q.opacity || p.smooth != q.smooth || p.part.x0 != q.part.x0 || p.part.y0 != q.part.y0 || p.part.x1 != q.part.x1 ||
                    p.part.y1 != q.part.y1 || from.has_value() != to.has_value()) {
                    return false;
                }
                for (const BLPoint corner : {BLPoint(0.0, 0.0), BLPoint(1.0, 0.0), BLPoint(0.0, 1.0)}) {
                    if (from && !near(moved(from->map_point(corner)), to->map_point(corner))) {
                        return false;
                    }
                }
            }
            const BLPath from = paths_.path(one, 0.0, 0.0, 1.0), to = paths_.path(other, 0.0, 0.0, 1.0);
            const BLPathView p = from.view(), q = to.view();
            if (p.size != q.size) {
                return false;
            }
            for (std::size_t point = 0; point < p.size; ++point) {
                if (p.command_data[point] != q.command_data[point] ||
                    (p.command_data[point] != BL_PATH_CMD_CLOSE && !near(moved(p.vertex_data[point]), q.vertex_data[point]))) {
                    return false;
                }
            }
        }
        return true;
    }

}
