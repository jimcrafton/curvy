#include "curvy/document/itemtransformsession.h"

#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace curvy {

    using jitnodes::Matrix2D;
    using jitnodes::TransformValues;

    namespace {

        const char* const valueNames[] = {"tx", "ty", "rot", "sx", "sy", "skew"};
        const char* const valueCaptions[] = {"move X", "move Y", "rotation", "scale X", "scale Y", "skew"};
        constexpr int kValueCount = 6;

        double valueAt(const TransformValues& v, int index) {
            switch (index) {
                case 0: return v.tx;
                case 1: return v.ty;
                case 2: return v.rot;
                case 3: return v.sx;
                case 4: return v.sy;
                default: return v.skew;
            }
        }

        // How far a value may move and still count as unchanged: lengths are in points, the rest in degrees or scale.
        double changeTolerance(int index) {
            return index < 2 ? 1e-4 : 1e-6;
        }

        std::string captionFor(SketchDocument& document, const std::vector<NodeRef>& items, const std::string& description) {
            if (items.size() <= 1) {
                return description;
            }
            std::size_t shapes = 0, groups = 0, layers = 0;
            for (const NodeRef& item : items) {
                if (objecttree::asContainer(document.node(item)) == nullptr) {
                    ++shapes;
                } else if (document.node(item).hasTag(layerTag)) {
                    ++layers;
                } else {
                    ++groups;
                }
            }
            const std::size_t count = items.size();
            const char* kind = shapes == count ? " shapes" : groups == count ? " groups" : layers == count ? " layers" : " items";
            return description + " " + std::to_string(count) + kind;
        }

    }

    bool SketchDocument::readItemTarget(const NodeRef& item, ItemTarget& out, std::string& why, TransformMode mode) {
        const double t = network().time();
        out = ItemTarget();
        out.item = item;
        const NodeRef light = lightNodeOf(itemOf(item));
        const bool plainLight = light.valid() && networkOf(light.scope).displayNode() == light.id;
        if (plainLight) {
            mode = TransformMode::Object;   // so that no transform is made for it: its x and y change
            out.generator = light;
            for (const char* name : {"x", "y"}) {
                out.sizeStart[name] = networkOf(light.scope).paramValueAt(light.id, name, t);
            }
        }
        const TransformTarget resolved = resolveTransformTarget(*this, item, mode);
        if (resolved.kind == TransformTarget::Kind::Refused) {
            why = resolved.message;
            return false;
        }
        // The space the transform works in: the network it sits in (for a shape object, the one inside it).
        const NodeRef home = resolved.kind == TransformTarget::Kind::MakeLocal ? resolved.after : resolved.transform;
        const NodeRef parent = home.scope != 0 ? parentOfScope(home.scope) : kNoNode;
        out.parent = parent.valid() ? contentToDocumentAt(parent, t) : Matrix2D();
        if (!out.parent.invertible()) {
            why = "'" + node(parent).name() + "' around it is scaled to nothing";
            return false;
        }
        out.xform = resolved.kind == TransformTarget::Kind::MakeLocal ? transformTargetLive(item, mode) : resolved.transform;
        if (!plainLight) {
            centrePivotIfIdentity(item, mode);
        }
        jitnodes::Network& net = networkOf(out.xform.scope);
        TransformValues& v = out.start;
        v.tx = net.paramValueAt(out.xform.id, "tx", t);
        v.ty = net.paramValueAt(out.xform.id, "ty", t);
        v.rot = net.paramValueAt(out.xform.id, "rot", t);
        v.sx = net.paramValueAt(out.xform.id, "sx", t);
        v.sy = net.paramValueAt(out.xform.id, "sy", t);
        v.skew = net.paramValueAt(out.xform.id, "skew", t);
        v.px = net.paramValueAt(out.xform.id, "px", t);
        v.py = net.paramValueAt(out.xform.id, "py", t);
        out.values = jitnodes::transformValuesMatrix(v);
        out.offset = net.node(out.xform.id).transformOffset();
        return true;
    }

    bool SketchDocument::solveItemTarget(const ItemTarget& target, const Matrix2D& m, TransformValues& out, bool changed[6], std::string& why) {
        const std::string name = node(target.item).name();
        if (!target.offset.invertible()) {
            why = "'" + name + "' has an offset scaled to nothing";
            return false;
        }
        const Matrix2D wanted = target.values.then(target.offset).then(target.parent).then(m).then(target.parent.inverse()).then(target.offset.inverse());
        if (!jitnodes::decomposeTransform(wanted, target.start.px, target.start.py, target.start.rot, out)) {
            why = "'" + name + "' would be scaled to nothing";
            return false;
        }
        const jitnodes::Node& found = node(target.xform);
        for (int i = 0; i < kValueCount; ++i) {
            changed[i] = std::fabs(valueAt(out, i) - valueAt(target.start, i)) > changeTolerance(i);
            if (changed[i] && !found.expression(valueNames[i]).empty()) {
                why = "'" + name + "': its " + valueCaptions[i] + " is driven by an expression";
                return false;
            }
        }
        // What writeItemTarget will write must all go into the active animation layer, or nothing is written.
        for (int i = 0; i < kValueCount; ++i) {
            if (changed[i] || target.written[i]) {
                const float value = float(changed[i] ? valueAt(out, i) : valueAt(target.start, i));
                why = refuseGraphFloat(target.xform, valueNames[i], value);
                if (!why.empty()) {
                    onLayerRefused(*this, why);
                    return false;
                }
            }
        }
        return true;
    }

    void SketchDocument::writeItemTarget(ItemTarget& target, const TransformValues& values, const bool changed[6]) {
        for (int i = 0; i < kValueCount; ++i) {
            if (changed[i]) {
                writeGraphFloat(target.xform, valueNames[i], float(valueAt(values, i)));
                target.written[i] = true;
            } else if (target.written[i]) {
                writeGraphFloat(target.xform, valueNames[i], float(valueAt(target.start, i)));
            }
        }
    }

    namespace {

        // The parameters of each sizeable generator a scale may write: its place and size, and the rotation that must be 0 for a rect or ellipse.
        const std::map<std::string, std::vector<std::string>>& sizeParams() {
            static const std::map<std::string, std::vector<std::string>> params = {
                {"rect", {"x", "y", "width", "height", "rotation"}},
                {"ellipse", {"cx", "cy", "rx", "ry", "rotation"}},
                {"polygon", {"cx", "cy", "radius"}},
                {"star", {"cx", "cy", "outer", "inner"}}};
            return params;
        }

    }

    bool SketchDocument::solveShapeSize(const ItemTarget& target, const Matrix2D& m, std::map<std::string, float>& out) {
        out.clear();
        if (!target.generator.valid() || !hasNode(target.generator)) {
            return false;
        }
        const Matrix2D toDocument = target.values.then(target.offset).then(target.parent);
        if (!toDocument.invertible()) {
            return false;
        }
        const Matrix2D g = toDocument.then(m).then(toDocument.inverse());
        const bool light = node(target.generator).typeName() == lightNodeType;
        const double size = (std::max)(std::fabs(g.a), std::fabs(g.d));
        if (!light && (size <= 0.0 || std::fabs(g.b) > 1e-6 * size || std::fabs(g.c) > 1e-6 * size)) {
            return false;   // turned or skewed in the shape's own space
        }
        if (!light && std::fabs(g.a - 1.0) < 1e-9 && std::fabs(g.d - 1.0) < 1e-9) {
            return false;   // a move: the transform takes it
        }
        const std::map<std::string, float>& s = target.sizeStart;
        const auto at = [&s](const char* name) { return double(s.at(name)); };
        const std::string& type = node(target.generator).typeName();
        if (light) {
            const auto [x, y] = g.apply(at("x"), at("y"));
            out = {{"x", float(x)}, {"y", float(y)}};
        } else if (type == "rect" || type == "ellipse") {
            if (std::fabs(at("rotation")) > 1e-6) {
                return false;
            }
        } else if (g.a <= 0.0 || g.d <= 0.0 || std::fabs(g.a - g.d) > 1e-4 * size) {
            return false;   // a polygon or star stays one only when scaled the same both ways
        }
        if (type == "rect") {
            const auto [x0, y0] = g.apply(at("x"), at("y"));
            const auto [x1, y1] = g.apply(at("x") + at("width"), at("y") + at("height"));
            out = {{"x", float((std::min)(x0, x1))}, {"y", float((std::min)(y0, y1))}, {"width", float(std::fabs(x1 - x0))},
                   {"height", float(std::fabs(y1 - y0))}};
        } else if (!light) {
            const auto [cx, cy] = g.apply(at("cx"), at("cy"));
            out = {{"cx", float(cx)}, {"cy", float(cy)}};
            if (type == "ellipse") {
                out["rx"] = float(at("rx") * std::fabs(g.a));
                out["ry"] = float(at("ry") * std::fabs(g.d));
            } else if (type == "polygon") {
                out["radius"] = float(at("radius") * g.a);
            } else {
                out["outer"] = float(at("outer") * g.a);
                out["inner"] = float(at("inner") * g.a);
            }
        }
        const jitnodes::Node& generator = node(target.generator);
        for (const auto& [name, value] : out) {
            if (std::fabs(double(value) - at(name.c_str())) > 1e-5 && (!generator.expression(name).empty() || !refuseGraphFloat(target.generator, name, value).empty())) {
                out.clear();
                return false;
            }
        }
        return true;
    }

    void SketchDocument::writeShapeSize(ItemTarget& target, const std::map<std::string, float>* values) {
        if (values != nullptr) {
            for (const auto& [name, value] : *values) {
                writeGraphFloat(target.generator, name, value);
            }
            target.sizeWritten = true;
            return;
        }
        if (target.sizeWritten) {
            for (const auto& [name, value] : target.sizeStart) {
                if (name != "rotation") {
                    writeGraphFloat(target.generator, name, value);
                }
            }
            target.sizeWritten = false;
        }
    }

    bool SketchDocument::isWithin(const NodeRef& item, const std::vector<NodeRef>& items) const {
        for (NodeRef up = item; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
            if (std::find(items.begin(), items.end(), up) != items.end()) {
                return true;
            }
        }
        return false;
    }

    void SketchDocument::moveCopiesBy(const std::vector<NodeRef>& copies, float dx, float dy) {
        std::vector<NodeRef> items;
        for (const NodeRef& copy : copies) {
            items.push_back(itemOf(copy));
        }
        std::vector<NodeRef> moving;
        for (std::size_t i = 0; i < copies.size(); ++i) {
            const NodeRef curve = textCurveOf(items[i]);
            if (!curve.valid() || !isWithin(curve, items)) {
                moving.push_back(copies[i]);
            }
        }
        for (const NodeRef& copy : moving) {
            moveItemBy(copy, dx, dy);
        }
    }

    void SketchDocument::moveItemBy(const NodeRef& item, float dx, float dy) {
        if (dx == 0.0f && dy == 0.0f) {
            return;
        }
        ItemTarget target;
        std::string why;
        TransformValues values;
        bool changed[kValueCount] = {};
        if (!readItemTarget(item, target, why)) {
            throw std::runtime_error(why);
        }
        if (std::map<std::string, float> place; solveShapeSize(target, Matrix2D::translation(dx, dy), place)) {
            writeShapeSize(target, &place);
            return;
        }
        if (!solveItemTarget(target, Matrix2D::translation(dx, dy), values, changed, why)) {
            throw std::runtime_error(why);
        }
        writeItemTarget(target, values, changed);
    }

    SketchDocument::TransformResult SketchDocument::transformItems(const std::vector<NodeRef>& nodes, const Matrix2D& m, const std::string& description,
                                                                   TransformMode mode) {
        requireUnlocked();
        ItemTransformSession session(*this);
        TransformResult result;
        if (!session.begin(nodes, mode)) {
            result.skipped = session.skipped();
            if (session.foundNothing()) {
                return result;
            }
            throw std::runtime_error(session.message());
        }
        result.skipped = session.skipped();
        if (!session.preview(m)) {
            const std::string why = session.message();
            session.cancel();
            throw std::runtime_error(why);
        }
        const std::size_t count = session.items().size();
        if (session.commit(description)) {
            result.changed = count;
        }
        return result;
    }

    bool SketchDocument::itemLocked(const NodeRef& node) {
        const NodeRef item = transformItemOf(node);
        return item.valid() && lockedWithin(item);
    }

    std::vector<NodeRef> SketchDocument::transformItemsOf(const std::vector<NodeRef>& nodes, TransformMode mode) {
        std::vector<NodeRef> items;
        items.reserve(nodes.size());
        for (const NodeRef& node : nodes) {
            const NodeRef item = transformItemOf(node, mode);
            if (item.valid()) {
                items.push_back(item);
            }
        }
        return items;
    }

    bool SketchDocument::itemsBox(const std::vector<NodeRef>& nodes, double& x0, double& y0, double& x1, double& y1, TransformMode mode) {
        const std::set<NodeRef> top = topItems(transformItemsOf(nodes, mode), false);
        return itemsBounds(std::vector<NodeRef>(top.begin(), top.end()), x0, y0, x1, y1);
    }

    bool ItemTransformSession::refuse(const std::string& text) {
        message_ = text;
        return false;
    }

    std::vector<NodeRef> ItemTransformSession::items() const {
        std::vector<NodeRef> result;
        for (const SketchDocument::ItemTarget& target : targets_) {
            result.push_back(target.item);
        }
        return result;
    }

    bool ItemTransformSession::begin(const std::vector<NodeRef>& nodes, TransformMode mode) {
        cancel();
        message_.clear();
        skipped_ = 0;
        changed_ = false;
        foundNothing_ = false;
        std::vector<NodeRef> items;
        for (const NodeRef& item : document_.topItems(document_.transformItemsOf(nodes, mode), true)) {
            if (document_.lockedWithin(item)) {
                ++skipped_;
                continue;
            }
            items.push_back(item);
        }
        if (items.empty()) {
            foundNothing_ = true;
            return refuse(skipped_ > 0 ? "the selection is locked" : "nothing to transform");
        }
        const auto onPath = [this](const NodeRef& item) { return document_.isPathText(document_.itemOf(item)); };
        const NodeRef following = document_.itemOf(items.front());
        items.erase(std::remove_if(items.begin(), items.end(), onPath), items.end());
        if (items.empty()) {
            const NodeRef curve = document_.textCurveOf(following);
            const std::string name = curve.valid() ? "'" + document_.itemLabel(curve) + "'" : std::string("its path");
            return refuse("'" + document_.itemLabel(following) + "' follows " + name + ": slide it by the handle at its start, move the path, or detach the text");
        }
        before_ = document_.snapshotGraph();
        try {
            for (const NodeRef& item : items) {
                SketchDocument::ItemTarget target;
                std::string why;
                if (!document_.readItemTarget(item, target, why, mode)) {
                    document_.restoreGraph(*before_);
                    before_.reset();
                    targets_.clear();
                    return refuse(why);
                }
                const NodeRef generator = scaleShapeSize_ && mode == TransformMode::Local && !target.generator.valid() ? document_.shapeGenerator(item) : NodeRef();
                const auto sizeable = generator.valid() ? sizeParams().find(document_.node(generator).typeName()) : sizeParams().end();
                if (sizeable != sizeParams().end()) {
                    target.generator = generator;
                    jitnodes::Network& net = document_.networkOf(generator.scope);
                    const double t = document_.network().time();
                    for (const std::string& name : sizeable->second) {
                        target.sizeStart[name] = net.paramValueAt(generator.id, name, t);
                    }
                }
                targets_.push_back(target);
            }
        } catch (const std::exception& error) {
            document_.restoreGraph(*before_);
            before_.reset();
            targets_.clear();
            return refuse(error.what());
        }
        return true;
    }

    bool ItemTransformSession::preview(const Matrix2D& m) {
        if (!active()) {
            return refuse("no transform has begun");
        }
        if (!m.invertible() || !std::isfinite(m.a) || !std::isfinite(m.b) || !std::isfinite(m.c) || !std::isfinite(m.d) || !std::isfinite(m.e) ||
            !std::isfinite(m.f)) {
            return refuse("the transform would scale the selection to nothing");
        }
        struct Solved {
            TransformValues values;
            bool changed[6] = {};
            std::map<std::string, float> size;
            bool bySize = false;
        };
        std::vector<Solved> solved(targets_.size());
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            if (document_.solveShapeSize(targets_[i], m, solved[i].size)) {
                solved[i].bySize = true;
                solved[i].values = targets_[i].start;
                continue;
            }
            std::string why;
            if (!document_.solveItemTarget(targets_[i], m, solved[i].values, solved[i].changed, why)) {
                return refuse(why);
            }
        }
        bool any = false;
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            document_.writeShapeSize(targets_[i], solved[i].bySize ? &solved[i].size : nullptr);
            document_.writeItemTarget(targets_[i], solved[i].values, solved[i].changed);   // by size: the transform's values are put back
            any = any || solved[i].bySize;
            for (const bool one : solved[i].changed) {
                any = any || one;
            }
        }
        changed_ = any;
        document_.graphChanged();
        return true;
    }

    bool ItemTransformSession::commit(const std::string& description) {
        if (!active()) {
            return false;
        }
        if (!changed_) {
            cancel();
            return false;
        }
        document_.commitGraphEdit(*before_, captionFor(document_, items(), description));
        before_.reset();
        targets_.clear();
        return true;
    }

    void ItemTransformSession::finish() {
        before_.reset();
        targets_.clear();
        changed_ = false;
    }

    void ItemTransformSession::cancel() {
        if (!active()) {
            return;
        }
        document_.restoreGraph(*before_);
        before_.reset();
        targets_.clear();
        changed_ = false;
    }

}
