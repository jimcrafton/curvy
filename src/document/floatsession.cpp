#include "curvy/document/floatsession.h"

#include "curvy/document/objectnode.h"

namespace curvy {

    bool FloatSession::refuse(const std::string& text) {
        message_ = text;
        return false;
    }

    bool FloatSession::begin(const NodeRef& node, const std::string& param) {
        cancel();
        message_.clear();
        if (document_.isLocked()) {
            return refuse("the document is busy");
        }
        if (!document_.hasNode(node) || !document_.node(node).hasFloat(param)) {
            return refuse("there is nothing to change");
        }
        const std::string label = objectLabel(document_.node(node));
        if (!document_.node(node).expression(param).empty()) {
            return refuse("the " + param + " of " + label + " is driven by an expression");
        }
        if (document_.itemLocked(node)) {
            return refuse(label + " is locked");
        }
        node_ = node;
        param_ = param;
        start_ = value_ = double(document_.networkOf(node.scope).paramValue(node.id, param));
        before_ = document_.snapshotGraph();
        return true;
    }

    bool FloatSession::preview(double value) {
        if (!active()) {
            return refuse("no edit has begun");
        }
        if (!document_.hasNode(node_)) {
            before_.reset();
            return refuse("what was being changed is gone");
        }
        if (const std::string why = document_.refuseGraphFloat(node_, param_, float(value)); !why.empty()) {
            return refuse(why);
        }
        if (!document_.setGraphFloatLive(node_, param_, float(value))) {
            return refuse("the active animation layer cannot take it");
        }
        value_ = value;
        return true;
    }

    bool FloatSession::commit(const std::string& description) {
        if (!active()) {
            return false;
        }
        if (float(value_) == float(start_)) {
            cancel();
            return false;
        }
        const jitnodes::GraphSnapshot before = *before_;
        before_.reset();
        document_.commitGraphEdit(before, description);
        return true;
    }

    void FloatSession::cancel() {
        if (!active()) {
            return;
        }
        const jitnodes::GraphSnapshot before = *before_;
        before_.reset();
        document_.restoreGraph(before);
    }

}
