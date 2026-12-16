#include "curvy/document/itemtransformsession.h"

#include "curvy/document/objectnode.h"

#include <jitnodes/graph/network.h>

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

    bool SketchDocument::readItemTarget(const NodeRef& item, ItemTarget& out, std::string& why) {
        const double t = network().time();
        out = ItemTarget();
        out.item = item;
        out.xform = itemTransform(item);
        // The space the transform works in: the network it sits in (for a shape object, the one inside it).
        const NodeRef parent = out.xform.valid() && out.xform.scope != 0 ? parentOfScope(out.xform.scope)
                               : !out.xform.valid() && item.scope != 0  ? parentOfScope(item.scope)
                                                                        : kNoNode;
        out.parent = parent.valid() ? contentToDocumentAt(parent, t) : Matrix2D();
        if (!out.parent.invertible()) {
            why = "'" + node(parent).name() + "' around it is scaled to nothing";
            return false;
        }
        if (!out.xform.valid()) {
            out.xform = ensureLocalTransformLive(item);
            const NodeRef inner = out.xform.scope != 0 ? parentOfScope(out.xform.scope) : kNoNode;
            if (inner != parent) {
                out.parent = inner.valid() ? contentToDocumentAt(inner, t) : Matrix2D();
                if (!out.parent.invertible()) {
                    why = "'" + node(inner).name() + "' around it is scaled to nothing";
                    return false;
                }
            }
        }
        centrePivotIfIdentity(item);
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

    void SketchDocument::moveItemBy(const NodeRef& item, float dx, float dy) {
        if (dx == 0.0f && dy == 0.0f) {
            return;
        }
        ItemTarget target;
        std::string why;
        TransformValues values;
        bool changed[kValueCount] = {};
        if (!readItemTarget(item, target, why) || !solveItemTarget(target, Matrix2D::translation(dx, dy), values, changed, why)) {
            throw std::runtime_error(why);
        }
        writeItemTarget(target, values, changed);
    }

    SketchDocument::TransformResult SketchDocument::transformItems(const std::vector<NodeRef>& nodes, const Matrix2D& m, const std::string& description) {
        requireUnlocked();
        ItemTransformSession session(*this);
        TransformResult result;
        if (!session.begin(nodes)) {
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

    std::vector<NodeRef> SketchDocument::transformItemsOf(const std::vector<NodeRef>& nodes) {
        std::vector<NodeRef> items;
        items.reserve(nodes.size());
        for (const NodeRef& node : nodes) {
            const NodeRef item = transformItemOf(node);
            if (item.valid()) {
                items.push_back(item);
            }
        }
        return items;
    }

    bool SketchDocument::itemsBox(const std::vector<NodeRef>& nodes, double& x0, double& y0, double& x1, double& y1) {
        const std::set<NodeRef> top = topItems(transformItemsOf(nodes), false);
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

    bool ItemTransformSession::begin(const std::vector<NodeRef>& nodes) {
        cancel();
        message_.clear();
        skipped_ = 0;
        changed_ = false;
        foundNothing_ = false;
        std::vector<NodeRef> items;
        for (const NodeRef& item : document_.topItems(document_.transformItemsOf(nodes), true)) {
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
        before_ = document_.snapshotGraph();
        try {
            for (const NodeRef& item : items) {
                SketchDocument::ItemTarget target;
                std::string why;
                if (!document_.readItemTarget(item, target, why)) {
                    document_.restoreGraph(*before_);
                    before_.reset();
                    targets_.clear();
                    return refuse(why);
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
        };
        std::vector<Solved> solved(targets_.size());
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            std::string why;
            if (!document_.solveItemTarget(targets_[i], m, solved[i].values, solved[i].changed, why)) {
                return refuse(why);
            }
        }
        bool any = false;
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            document_.writeItemTarget(targets_[i], solved[i].values, solved[i].changed);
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
