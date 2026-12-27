#include "curvy/document/textpath.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/textnode.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/paramPath.h>
#include <jitnodes/graph/pathLinks.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <set>

namespace curvy {

    using jitnodes::GeometryHandle;
    using jitnodes::Matrix2D;
    using jitnodes::Network;
    using jitnodes::NodeId;

    namespace {

        constexpr int kPiecesPerSegment = 48;
        constexpr double kLeastLength = 1e-6;
        constexpr std::size_t kMostNodes = 64;
        constexpr double kLeastCornerCosine = 0.93;   // about 21 degrees: a polyline that turns less at a point is a drawn curve there

        BLPoint unit(double x, double y) {
            const double length = std::hypot(x, y);
            return length > kLeastLength ? BLPoint(x / length, y / length) : BLPoint(0.0, 0.0);
        }

        bool isLook(const jitnodes::Node& node) {
            const std::string& type = node.typeName();
            return type == fillNodeType || type == strokeNodeType || type == "calligraphy" || type == "strokeScatter" || node.isAssetInstance();
        }

        GeometryHandle transformed(const GeometryHandle& geometry, const Matrix2D& m) {
            auto moved = std::make_shared<jitnodes::Geometry>(*geometry);
            for (std::size_t i = 0; i < moved->pointCount(); ++i) {
                const auto [x, y] = m.apply(moved->x()[i], moved->y()[i]);
                moved->x()[i] = float(x);
                moved->y()[i] = float(y);
            }
            return moved;
        }

        // What a node makes at `time`, from a copy of it outside the graph; null for one that needs the graph around it.
        GeometryHandle cookedCopy(const Network& network, NodeId id, double time, std::size_t& left) {
            if (id == jitnodes::invalidNodeId || left == 0) {
                return nullptr;
            }
            --left;
            const jitnodes::Node& node = network.node(id);
            if (node.frozen() && !node.bypassed()) {
                return node.frozenGeometry();
            }
            if (node.typeName() == textNodeType || node.typeName() == glyphsNodeType || node.childNetwork() != nullptr || node.usesValues()) {
                return nullptr;
            }
            std::vector<GeometryHandle> inputs;
            for (int i = 0; i < node.inputCount(); ++i) {
                const NodeId from = network.inputOf(id, i);
                if (from == jitnodes::invalidNodeId) {
                    if (node.hasVariableInputs()) {
                        continue;
                    }
                    return nullptr;
                }
                inputs.push_back(cookedCopy(network, from, time, left));
                if (inputs.back() == nullptr) {
                    return nullptr;
                }
            }
            if (node.bypassed()) {
                return inputs.empty() ? nullptr : inputs.front();
            }
            if (node.typeName() == "transform") {
                jitnodes::TransformValues v;
                double* const fields[] = {&v.tx, &v.ty, &v.rot, &v.sx, &v.sy, &v.skew, &v.px, &v.py};
                const std::vector<std::string>& names = jitnodes::transformParamNames();
                for (std::size_t i = 0; i < names.size() && i < 8; ++i) {
                    *fields[i] = network.paramValueQuiet(id, names[i], time);
                }
                return transformed(inputs.front(), jitnodes::transformValuesMatrix(v).then(node.transformOffset()));
            }
            const std::unique_ptr<jitnodes::Node> copy = jitnodes::NodeRegistry::instance().create(node.typeName());
            for (const std::string& name : node.stringNames()) {
                if (copy->hasString(name)) {
                    copy->setString(name, node.getString(name));
                }
            }
            for (const std::string& name : node.floatNames()) {
                if (!copy->hasFloat(name)) {
                    copy->addSpareFloat(name, 0.0f);
                }
                copy->setFloat(name, network.paramValueQuiet(id, name, time));
            }
            for (const std::string& name : node.geometryNames()) {
                copy->setGeometryParam(name, node.geometryParam(name));
            }
            jitnodes::CookContext context{const_cast<Network&>(network).compiler()};
            context.time = time;
            return copy->cook(context, inputs);
        }

        // The last node of a shape object's chain before its looks; invalidNodeId when it shows nothing.
        NodeId outlineEnd(const Network& network) {
            NodeId at = network.displayNode();
            if (!network.hasNode(at)) {
                return jitnodes::invalidNodeId;
            }
            NodeId end = at;
            std::set<NodeId> seen;
            while (seen.insert(at).second) {
                const jitnodes::Node& node = network.node(at);
                const NodeId from = node.inputCount() > 0 ? network.inputOf(at, 0) : jitnodes::invalidNodeId;
                if (from == jitnodes::invalidNodeId) {
                    return isLook(node) ? jitnodes::invalidNodeId : end;
                }
                if (isLook(node)) {
                    end = from;
                }
                at = from;
            }
            return jitnodes::invalidNodeId;
        }

    }

    // ---- MeasuredCurve ----

    std::optional<MeasuredCurve> MeasuredCurve::of(const jitnodes::Geometry& geometry, const Matrix2D& m) {
        const auto point = [&](std::uint32_t i) {
            const auto [x, y] = m.apply(geometry.x()[i], geometry.y()[i]);
            return BLPoint(x, y);
        };
        for (const jitnodes::Primitive& contour : geometry.primitives()) {
            MeasuredCurve curve;
            curve.closed_ = contour.closed;
            const auto piece = [&curve](const BLPoint& from, const BLPoint& to, const BLPoint& along, const BLPoint& alongTo) {
                const double length = std::hypot(to.x - from.x, to.y - from.y);
                if (length <= 0.0) {
                    return;
                }
                const BLPoint chord = unit(to.x - from.x, to.y - from.y);
                const auto or_ = [&chord](const BLPoint& way) { return way.x == 0.0 && way.y == 0.0 ? chord : way; };
                curve.samples_.push_back({curve.length_, from, or_(along)});
                curve.length_ += length;
                curve.samples_.push_back({curve.length_, to, or_(alongTo)});
            };
            if (const std::uint32_t segments = jitnodes::cubicSegments(contour); segments > 0) {
                for (std::uint32_t s = 0; s < segments; ++s) {
                    const std::uint32_t first = contour.start + s * 3;
                    const std::uint32_t last = contour.closed && s + 1 == segments ? contour.start : first + 3;
                    const BLPoint a = point(first), b = point(first + 1), c = point(first + 2), d = point(last);
                    const auto place = [&](double t) {
                        const double u = 1.0 - t;
                        const double wa = u * u * u, wb = 3.0 * u * u * t, wc = 3.0 * u * t * t, wd = t * t * t;
                        return BLPoint(wa * a.x + wb * b.x + wc * c.x + wd * d.x, wa * a.y + wb * b.y + wc * c.y + wd * d.y);
                    };
                    const auto way = [&](double t) {
                        const double u = 1.0 - t;
                        const double wa = u * u, wb = 2.0 * u * t, wc = t * t;
                        return unit(wa * (b.x - a.x) + wb * (c.x - b.x) + wc * (d.x - c.x), wa * (b.y - a.y) + wb * (c.y - b.y) + wc * (d.y - c.y));
                    };
                    for (int i = 0; i < kPiecesPerSegment; ++i) {
                        const double t0 = double(i) / kPiecesPerSegment, t1 = double(i + 1) / kPiecesPerSegment;
                        piece(place(t0), i + 1 == kPiecesPerSegment ? d : place(t1), way(t0), way(t1));
                    }
                }
            } else if (contour.kind == jitnodes::PrimKind::polyline && contour.count > 1) {
                const std::uint32_t sides = contour.closed ? contour.count : contour.count - 1;
                const auto side = [&](std::uint32_t i) {
                    const BLPoint a = point(contour.start + i % contour.count), b = point(contour.start + (i + 1) % contour.count);
                    return unit(b.x - a.x, b.y - a.y);
                };
                // The way it runs through the point between two sides; at a corner, each side keeps its own.
                const auto through = [&](std::uint32_t before, std::uint32_t after) {
                    const BLPoint a = side(before), b = side(after);
                    return a.x * b.x + a.y * b.y >= kLeastCornerCosine ? unit(a.x + b.x, a.y + b.y) : BLPoint();
                };
                for (std::uint32_t i = 0; i < sides; ++i) {
                    const BLPoint from = i > 0 || contour.closed ? through((i + sides - 1) % sides, i) : BLPoint();
                    const BLPoint to = i + 1 < sides || contour.closed ? through(i, (i + 1) % sides) : BLPoint();
                    piece(point(contour.start + i), point(contour.start + (i + 1) % contour.count), from, to);
                }
            }
            if (curve.length_ > kLeastLength) {
                return curve;
            }
        }
        return std::nullopt;
    }

    MeasuredCurve::Place MeasuredCurve::at(double distance) const {
        if (closed_) {
            distance = std::fmod(distance, length_);
            if (distance < 0.0) {
                distance += length_;
            }
        } else if (distance <= 0.0 || distance >= length_) {
            const Sample& end = distance <= 0.0 ? samples_.front() : samples_.back();
            const double past = distance - end.distance;
            return {BLPoint(end.at.x + end.along.x * past, end.at.y + end.along.y * past), end.along};
        }
        const auto after = std::upper_bound(samples_.begin(), samples_.end(), distance, [](double d, const Sample& s) { return d < s.distance; });
        if (after == samples_.end()) {
            return {samples_.back().at, samples_.back().along};
        }
        const Sample& b = *after;
        const Sample& a = *std::prev(after);
        const double t = (distance - a.distance) / (b.distance - a.distance);
        const BLPoint along = unit(a.along.x + (b.along.x - a.along.x) * t, a.along.y + (b.along.y - a.along.y) * t);
        return {BLPoint(a.at.x + (b.at.x - a.at.x) * t, a.at.y + (b.at.y - a.at.y) * t), along.x == 0.0 && along.y == 0.0 ? a.along : along};
    }

    double MeasuredCurve::nearest(const BLPoint& point, bool within) const {
        double best = 0.0, least = HUGE_VAL;
        const auto consider = [&](const BLPoint& at, double distance) {
            const double away = std::hypot(point.x - at.x, point.y - at.y);
            if (away < least) {
                least = away;
                best = distance;
            }
        };
        for (std::size_t i = 0; i + 1 < samples_.size(); i += 2) {
            const Sample& a = samples_[i];
            const Sample& b = samples_[i + 1];
            const double dx = b.at.x - a.at.x, dy = b.at.y - a.at.y;
            const double t = std::clamp(((point.x - a.at.x) * dx + (point.y - a.at.y) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
            consider(BLPoint(a.at.x + dx * t, a.at.y + dy * t), a.distance + (b.distance - a.distance) * t);
        }
        if (!closed_ && !within) {
            for (const Sample* end : {&samples_.front(), &samples_.back()}) {
                const double past = (point.x - end->at.x) * end->along.x + (point.y - end->at.y) * end->along.y;
                if (end == &samples_.front() ? past < 0.0 : past > 0.0) {
                    consider(BLPoint(end->at.x + end->along.x * past, end->at.y + end->along.y * past), end->distance + past);
                }
            }
        }
        return best;
    }

    MeasuredCurve MeasuredCurve::reversed() const {
        MeasuredCurve back;
        back.length_ = length_;
        back.closed_ = closed_;
        back.samples_.reserve(samples_.size());
        for (auto it = samples_.rbegin(); it != samples_.rend(); ++it) {
            back.samples_.push_back({length_ - it->distance, it->at, BLPoint(-it->along.x, -it->along.y)});
        }
        return back;
    }

    void MeasuredCurve::addTo(BLPath& path, const Matrix2D& view) const {
        const auto shown = [&view](const BLPoint& at) {
            const auto [x, y] = view.apply(at.x, at.y);
            return BLPoint(x, y);
        };
        path.move_to(shown(samples_.front().at));
        for (std::size_t i = 1; i < samples_.size(); i += 2) {
            path.line_to(shown(samples_[i].at));
        }
        if (closed_) {
            path.close();
        }
    }

    std::optional<MeasuredCurve> MeasuredCurve::through(const Matrix2D& m) const {
        MeasuredCurve moved;
        moved.closed_ = closed_;
        const auto turned = [&m](const Sample& sample, double distance) {
            const auto [x, y] = m.apply(sample.at.x, sample.at.y);
            const auto [ax, ay] = m.applyVector(sample.along.x, sample.along.y);
            return Sample{distance, BLPoint(x, y), unit(ax, ay)};
        };
        for (std::size_t i = 0; i + 1 < samples_.size(); i += 2) {
            const Sample from = turned(samples_[i], moved.length_);
            Sample to = turned(samples_[i + 1], 0.0);
            const double length = std::hypot(to.at.x - from.at.x, to.at.y - from.at.y);
            if (length > 0.0) {
                moved.length_ += length;
                to.distance = moved.length_;
                moved.samples_.push_back(from);
                moved.samples_.push_back(to);
            }
        }
        return moved.length_ > kLeastLength ? std::optional<MeasuredCurve>(std::move(moved)) : std::nullopt;
    }

    // ---- TextBend, TextPlace ----

    BLPoint TextBend::apply(double x, double y) const {
        const MeasuredCurve::Place place = curve.at(start + x);
        const double across = y + drop;
        return BLPoint(place.at.x - place.along.y * across, place.at.y + place.along.x * across);
    }

    BLPoint TextBend::back(const BLPoint& point) const {
        // The nearest place is across its straight piece; the letters turn evenly from piece to piece, which is evened out here.
        double distance = curve.nearest(point);
        const auto ahead = [&](double at) {
            const MeasuredCurve::Place place = curve.at(at);
            return (point.x - place.at.x) * place.along.x + (point.y - place.at.y) * place.along.y;
        };
        const double step = curve.length() * 1e-4;
        for (int i = 0; i < 6; ++i) {
            const double off = ahead(distance);
            const double slope = (ahead(distance + step) - ahead(distance - step)) / (2.0 * step);
            const double next = distance - off / slope;
            if (!(slope < -0.05) || std::fabs(ahead(next)) >= std::fabs(off)) {
                break;
            }
            distance = next;
        }
        const MeasuredCurve::Place place = curve.at(distance);
        double x = distance - start;
        if (curve.closed()) {
            const double least = -(0.05 + 0.9 * align) * curve.length();   // some of the empty part is before the text
            x = least + std::fmod(x - least, curve.length());
            if (x < least) {
                x += curve.length();
            }
        }
        return BLPoint(x, (point.y - place.at.y) * place.along.x - (point.x - place.at.x) * place.along.y - drop);
    }

    BLPoint TextPlace::apply(double x, double y) const {
        const BLPoint at = bend.has_value() ? bend->apply(x, y) : BLPoint(x, y);
        const auto [px, py] = matrix.apply(at.x, at.y);
        return BLPoint(px, py);
    }

    BLPoint TextPlace::applyRigid(double middle, double x, double y) const {
        if (!bend.has_value()) {
            return apply(x, y);
        }
        const MeasuredCurve::Place place = bend->curve.at(bend->start + middle);
        const double run = x - middle, across = y + bend->drop;
        const auto [px, py] = matrix.apply(place.at.x + place.along.x * run - place.along.y * across, place.at.y + place.along.y * run + place.along.x * across);
        return BLPoint(px, py);
    }

    BLPoint TextPlace::back(const BLPoint& point) const {
        const auto [x, y] = matrix.inverse().apply(point.x, point.y);
        return bend.has_value() ? bend->back(BLPoint(x, y)) : BLPoint(x, y);
    }

    double TextPlace::scale() const {
        return std::sqrt(std::fabs(matrix.determinant()));
    }

    void TextPlace::addLine(BLPath& path, const BLPoint& from, const BLPoint& to, const Matrix2D& view) const {
        const auto shown = [&](double x, double y) {
            const BLPoint at = apply(x, y);
            const auto [vx, vy] = view.apply(at.x, at.y);
            return BLPoint(vx, vy);
        };
        if (path.is_empty()) {
            path.move_to(shown(from.x, from.y));
        } else {
            path.line_to(shown(from.x, from.y));
        }
        const double run = std::fabs(to.x - from.x);
        const int pieces = bend.has_value() && run > 0.0 ? std::clamp(int(std::ceil(run / std::max(bend->curve.length() / 200.0, 0.5))), 1, 400) : 1;
        for (int i = 1; i <= pieces; ++i) {
            const double t = double(i) / pieces;
            path.line_to(shown(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t));
        }
    }

    void TextPlace::addBox(BLPath& path, const BLBox& box, const Matrix2D& view) const {
        BLPath outline;
        addLine(outline, BLPoint(box.x0, box.y0), BLPoint(box.x1, box.y0), view);
        addLine(outline, BLPoint(box.x1, box.y1), BLPoint(box.x0, box.y1), view);
        outline.close();
        path.add_path(outline);
    }

    // ---- What a text follows ----

    Matrix2D textpaths::pageOf(const Network& network, double time) {
        return network.parent() != nullptr ? network.parent()->worldMatrixAt(network.ownerNode(), time) : Matrix2D();
    }

    std::optional<MeasuredCurve> textpaths::onPage(const Network& network, NodeId object, double time) {
        if (!network.hasNode(object)) {
            return std::nullopt;
        }
        const ObjectNode* shape = objecttree::asShapeObject(network.node(object));
        if (shape == nullptr) {
            return std::nullopt;
        }
        const Network& inside = shape->network();
        try {
            std::size_t left = kMostNodes;
            const GeometryHandle outline = cookedCopy(inside, outlineEnd(inside), time, left);
            return outline != nullptr ? MeasuredCurve::of(*outline, pageOf(inside, time)) : std::nullopt;
        } catch (const std::exception&) {
            return std::nullopt;   // a node that only works inside the graph
        }
    }

    void textpaths::follow(Network& network, NodeId text, const Network& around, NodeId curve) {
        jitnodes::Node& node = network.node(text);
        node.setString("path", jitnodes::paramPathText(jitnodes::pathBetween(jitnodes::nodeChain(network, text), jitnodes::nodeChain(around, curve),
                                                                               std::string(), false)));
        node.setFloat("kind", kPathKind);
    }

    std::optional<TextBend> textpaths::bendOf(const Network& network, NodeId text, double ascent, double time) {
        const jitnodes::Node& node = network.node(text);
        if (!isPathKind(node)) {
            return std::nullopt;
        }
        const auto [around, object] = network.linkedNode(text, "path");
        if (around == nullptr) {
            return std::nullopt;
        }
        // Everything around the text is taken off again, so that it is on the curve wherever its own object, group or layer goes.
        const Matrix2D page = pageOf(network, time);
        const std::optional<MeasuredCurve> onPage = page.invertible() ? textpaths::onPage(*around, object, time) : std::nullopt;
        if (!onPage.has_value()) {
            return std::nullopt;
        }
        std::optional<MeasuredCurve> curve = onPage->through(page.inverse());
        if (!curve.has_value()) {
            return std::nullopt;
        }
        const auto value = [&](const char* name) { return double(network.paramValueQuiet(text, name, time)); };
        TextBend bend;
        bend.curve = value("reverse") >= 0.5 ? curve->reversed() : *curve;
        bend.start = value("pathOffset") / 100.0 * bend.curve.length();
        bend.drop = value("side") >= 0.5 ? ascent : 0.0;
        const double align = std::round(value("align"));
        bend.align = align == 1.0 ? 0.5 : align == 2.0 ? 1.0 : 0.0;
        return bend;
    }

}
