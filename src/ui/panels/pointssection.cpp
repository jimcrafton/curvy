#include "curvy/ui/panels/pointssection.h"

#include "curvy/document/pathoperations.h"

#include <jitnodes/graph/editNode.h>

#include <newui/bundle.h>

#include <set>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        template <typename T>
        T* need(SubView& root, const std::string& name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error("the points section has no view named \"" + name + "\"");
            }
            return found;
        }

        std::string counted(std::size_t count, const char* one) { return std::to_string(count) + " " + one + (count == 1 ? "" : "s"); }

        std::string described(const jitnodes::EditNode& edit) {
            const std::vector<jitnodes::EditNode::Pose> poses = edit.poses();
            std::set<std::uint32_t> points;
            for (const jitnodes::EditNode::Pose& pose : poses) {
                for (const jitnodes::PointOffset& one : jitnodes::EditNode::readOffsets(pose.offsets)) {
                    points.insert(one.point);
                }
            }
            if (points.empty()) {
                return "none";
            }
            return counted(points.size(), "point") + (edit.isAnimated(jitnodes::EditNode::poseParam) ? ", " + counted(poses.size(), "pose") : std::string());
        }

    }

    PointsSection::PointsSection(SketchDocument& document) : document_(document) {
        setName("nodePanelPointsSection");
        View* loaded = Bundle::instance().loadView("nodePanelPoints");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/nodePanelPoints.newui did not load");
        }
        addChild(content_);
        editRow_ = need<View>(*content_, "pointsEditRow");
        warnRow_ = need<View>(*content_, "pointsWarnRow");
        pathRow_ = need<View>(*content_, "pointsPathRow");
        edits_ = need<Label>(*content_, "pointsEdits");
        warning_ = need<Label>(*content_, "pointsWarning");
        kind_ = need<Label>(*content_, "pointsKind");
        clear_ = need<Button>(*content_, "pointsClear");
        makePath_ = need<Button>(*content_, "pointsMakePath");
        connect(clear_->onClick, [this](Control&) {
            if (document_.hasNode(edit_)) {
                clearPointEdits(document_, edit_);
                show(node_);
                onEdited(*this);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(makePath_->onClick, [this](Control&) {
            const NodeRef node = node_;   // showing the path changes node_
            onMakePathRequested(*this, node);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            return SyncReturn(SyncReturn::Ignored);
        });
        show(kNoNode);
    }

    void PointsSection::fitHeight() {
        float height = 0.0f;
        for (const SubView* row : content_->childViews()) {
            if (row->isVisible()) {
                height += row->desiredSize().height;
            }
        }
        setDesiredSize(Size(content_->desiredSize().width, height));
        content_->updateLayout();
    }

    void PointsSection::show(const NodeRef& node) {
        node_ = node;
        const bool shape = node.valid() && document_.hasNode(node);
        const auto* own = shape ? dynamic_cast<const jitnodes::EditNode*>(&document_.node(node)) : nullptr;
        edit_ = own != nullptr ? node : shape ? editNodeOf(document_, node) : kNoNode;
        const bool path = shape && canMakePath(document_, node);
        setVisible(edit_.valid() || path);
        if (!isVisible()) {
            return;
        }
        editRow_->setVisible(edit_.valid());
        std::string warning;
        if (edit_.valid()) {
            const auto& edit = dynamic_cast<const jitnodes::EditNode&>(document_.node(edit_));
            edits_->setText(described(edit));
            clear_->setEnabled(edit.edited() && !document_.itemLocked(document_.itemOf(edit_)));
            warning = pointEditHint(document_, edit_);
        }
        warnRow_->setVisible(!warning.empty());
        warning_->setText(warning);
        pathRow_->setVisible(path);
        if (path) {
            kind_->setText(storedPathOf(document_, node).valid() ? "with edits on top" : isFreshStroke(document_, node) ? "of a fresh stroke" : "of a live shape");
            makePath_->setEnabled(!document_.itemLocked(document_.itemOf(node)));
        }
        fitHeight();
    }

}
