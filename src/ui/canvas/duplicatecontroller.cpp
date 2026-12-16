#include "curvy/ui/canvas/duplicatecontroller.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using newui::SyncReturn;

    namespace {
        constexpr float kTolerance = 1e-4f;

        bool same(float a, float b) { return std::abs(a - b) <= kTolerance * std::max(1.0f, std::max(std::abs(a), std::abs(b))); }

        // The items a selection stands for: a shape object picked whole or by a node inside it is the same item.
        std::vector<NodeRef> itemsOf(SketchDocument& document, const std::vector<NodeRef>& refs) {
            std::vector<NodeRef> items;
            for (const NodeRef& ref : refs) {
                const NodeRef item = document.hasNode(ref) ? document.itemOf(ref) : NodeRef();
                items.push_back(item.valid() ? item : ref);
            }
            std::sort(items.begin(), items.end());
            items.erase(std::unique(items.begin(), items.end()), items.end());
            return items;
        }
    }

    DuplicateController::DuplicateController(SketchDocument& document, SelectionModel& selection) : document_(document), selection_(selection) {
        connect(document_.afterEdit, [this](GraphDocument&, const std::string&) {
            stepRecorded();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(document_.onGraphChanged, [this](GraphDocument&) {
            if (tracking_ && document_.undoStack().depth() < depth_) {
                forget();   // an undo (or a new document)
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(selection_.onChanged, [this](newui::Model&) {
            if (tracking_ && !selecting_ && itemsOf(document_, selection_.items()) != selected_) {
                forget();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    std::optional<std::pair<float, float>> DuplicateController::repeatOffset() const {
        if (!tracking_ || document_.undoStack().depth() != depth_ || itemsOf(document_, selection_.items()) != selected_) {
            return std::nullopt;
        }
        return std::make_pair(dx_, dy_);
    }

    SketchDocument::DuplicateResult DuplicateController::duplicateSelection(float dx, float dy) {
        if (const auto repeat = repeatOffset()) {
            dx = repeat->first;
            dy = repeat->second;
        }
        forget();
        SketchDocument::DuplicateResult result = document_.duplicateItems(selection_.items(), dx, dy);
        if (result.copies.empty()) {
            return result;
        }
        selecting_ = true;
        selection_.selectNodes(result.copies, SelectionModel::Combine::Replace);
        selecting_ = false;
        copies_ = result.copies;
        selected_ = itemsOf(document_, selection_.items());
        dx_ = dx;
        dy_ = dy;
        depth_ = document_.undoStack().depth();
        tracking_ = readTransforms(transforms_);
        return result;
    }

    void DuplicateController::remember(const std::vector<NodeRef>& copies, float dx, float dy) {
        forget();
        if (copies.empty()) {
            return;
        }
        copies_ = copies;
        selected_ = itemsOf(document_, selection_.items());
        dx_ = dx;
        dy_ = dy;
        depth_ = document_.undoStack().depth();
        tracking_ = readTransforms(transforms_);
    }

    bool DuplicateController::readTransforms(std::vector<std::map<std::string, float>>& out) {
        out.clear();
        for (const NodeRef& copy : copies_) {
            if (!document_.hasNode(copy)) {
                return false;
            }
            // Read at the current time: a keyed transform's stored value is only brought up to date by the next cook.
            NodeRef xform;
            if (objecttree::asContainer(document_.node(copy)) != nullptr) {
                xform = copy;   // a layer's or group's transform is its own (a shape object moves by its local one)
            } else {
                xform = document_.localTransformOf(copy);
            }
            std::map<std::string, float> values{{"tx", 0.0f}, {"ty", 0.0f}, {"rot", 0.0f}, {"sx", 1.0f}, {"sy", 1.0f}, {"skew", 0.0f}, {"px", 0.0f}, {"py", 0.0f}};
            if (xform.valid()) {
                jitnodes::Network& network = document_.networkOf(xform.scope);
                for (auto& [name, value] : values) {
                    value = network.paramValue(xform.id, name);
                }
            }
            out.push_back(std::move(values));
        }
        return true;
    }

    void DuplicateController::stepRecorded() {
        if (!tracking_) {
            return;
        }
        std::vector<std::map<std::string, float>> now;
        if (document_.undoStack().depth() != depth_ + 1 || !readTransforms(now) || now.size() != transforms_.size()) {
            forget();
            return;
        }
        // A move of exactly the copies: every copy's translation changed by the same amount, and nothing else of their transforms.
        std::optional<std::pair<float, float>> moved;
        for (std::size_t i = 0; i < now.size(); ++i) {
            for (const auto& [name, value] : now[i]) {
                const auto was = transforms_[i].find(name);
                if (name != "tx" && name != "ty" && (was == transforms_[i].end() || !same(was->second, value))) {
                    forget();
                    return;
                }
            }
            const std::pair<float, float> delta(now[i]["tx"] - transforms_[i]["tx"], now[i]["ty"] - transforms_[i]["ty"]);
            if (moved && (!same(moved->first, delta.first) || !same(moved->second, delta.second))) {
                forget();
                return;
            }
            moved = delta;
        }
        if (!moved || (same(moved->first, 0.0f) && same(moved->second, 0.0f))) {
            forget();   // a step that did not move them
            return;
        }
        dx_ += moved->first;
        dy_ += moved->second;
        transforms_ = std::move(now);
        depth_ = document_.undoStack().depth();
    }

    void DuplicateController::forget() {
        tracking_ = false;
        copies_.clear();
        selected_.clear();
        transforms_.clear();
    }

}
