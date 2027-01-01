#include "curvy/ui/panels/outlinepanel.h"

#include "curvy/base/utf8.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 10.0f;
        constexpr float kGap = 6.0f;
        constexpr float kMinTree = 80.0f;
        constexpr float kPreferredHeight = 380.0f;
        constexpr float kStatusHeight = 18.0f;
        constexpr float kButtonWidth = 78.0f;

        bool isObject(SketchDocument& document, const NodeRef& node) {
            return document.hasNode(node) && objecttree::asContainer(document.node(node)) != nullptr;
        }
    }

    OutlinePanel::OutlinePanel(SketchDocument& document, SelectionModel& selection) : Panel("outline", "Outline"), document_(document), selection_(selection) {
        View* loaded = Bundle::instance().loadView("outlinePanel");
        root_ = dynamic_cast<SubView*>(loaded);
        if (root_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("OutlinePanel: Resources/outlinePanel.newui did not load");
        }
        body().addChild(root_);
        root_->setLayout(nullptr);

        const auto find = [this](const char* name) { return root_->findView(name); };
        modeRow_ = dynamic_cast<SubView*>(find("outlineModeRow"));
        modeTabs_ = dynamic_cast<SegmentedControl*>(find("outlineMode"));
        filterField_ = dynamic_cast<TextField*>(find("outlineFilter"));
        treeBox_ = dynamic_cast<SubView*>(find("outlineTreeBox"));
        buttons_ = dynamic_cast<SubView*>(find("outlineButtons"));
        status_ = dynamic_cast<Label*>(find("outlineStatus"));
        if (modeRow_ == nullptr || modeTabs_ == nullptr || filterField_ == nullptr || treeBox_ == nullptr || buttons_ == nullptr || status_ == nullptr) {
            throw std::runtime_error("OutlinePanel: Resources/outlinePanel.newui lacks a view the panel needs");
        }
        modeRow_->setLayout(nullptr);
        treeBox_->setLayout(nullptr);
        buttons_->setLayout(nullptr);

        updating_ = true;
        modeTabs_->setSegments({"Document", "Flow"});
        modeTabs_->setSelectedIndex(0);
        updating_ = false;
        connect(modeTabs_->onSelectionChanged, [this](SegmentedControl& changed) {
            if (!updating_) {
                setMode(changed.selectedIndex() == 1 ? Mode::Flow : Mode::Document);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(filterField_->model().onChanged, [this](Model&) {
            if (!updating_) {
                setFilter(utf16ToUtf8(filterField_->text()));
            }
            return SyncReturn(SyncReturn::Ignored);
        });

        for (SubView* child : std::vector<SubView*>(treeBox_->childViews())) {   // the mockup's placeholder tree
            child->free();
        }
        auto* scroll = new ScrollView();
        treeBox_->addChild(scroll);
        tree_ = new TreeView();
        tree_->setName("outlineTree");   // a GUI test finds the tree by it
        scroll->addChild(tree_);
        controller_ = new OutlineTreeController();
        tree_->setController(controller_);   // the tree owns it
        model_ = new OutlineTreeModel();
        tree_->setModel(model_);
        connect(tree_->onSelectionChanged, [this](TreeView&) {
            if (!updating_) {
                treeSelectionChanged();
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(tree_->onRowPressed, [this](TreeView&, const std::vector<std::size_t>& path, const Point& inRow, std::uint32_t, bool& claimed) {
            const OutlineRow* row = model_->rowAt(path);
            const std::optional<Rect> rect = tree_->rectForPath(path);
            if (row == nullptr || !rect) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const OutlineHit hit = outlineHitAt(*row, rect->width(), inRow.x);
            missingNode_ = kNoNode;
            if (hit == OutlineHit::Row || hit == OutlineHit::Missing) {
                pressedPath_ = path;
                pressedMissing_ = hit == OutlineHit::Missing;
                return SyncReturn(SyncReturn::Ignored);
            }
            const auto& all = model_->rows();
            const std::size_t index = std::size_t(row - all.data());
            if (hit == OutlineHit::Eye) {
                toggleVisible(index);
            } else {
                toggleLocked(index);
            }
            claimed = true;
            return SyncReturn(SyncReturn::Handled);
        });

        renameField_ = new TextField();
        renameField_->setName("outlineRenameField");
        renameField_->setTextRole("ControlText");
        renameField_->setVisible(false);
        tree_->addChild(renameField_);
        connect(renameField_->onReturnPressed, [this](TextField&) {
            endRename(true);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(renameField_->onKeyDown, [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            if (vk == vkEscape) {
                endRename(false);
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(renameField_->onLostFocus, [this](View&) {
            endRename(false);
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(tree_->onMouseDblClick, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            // It is the second press as well: the eye, the lock and the arrow switch again, and pressedPath_ is only a row's.
            pressedPath_.reset();
            tree_->onMouseDown(*tree_, pt, buttons, keys);
            const OutlineRow* row = pressedPath_ ? model_->rowAt(*pressedPath_) : nullptr;
            if (row == nullptr) {
                return SyncReturn(SyncReturn::Ignored);
            }
            if (pressedMissing_ && row->missing) {
                missingNode_ = row->node;
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(beginRename(std::size_t(row - model_->rows().data())) ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(tree_->onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            const NodeRef node = missingNode_;
            missingNode_ = kNoNode;
            if (node.valid() && document_.hasNode(node)) {
                onMissingRequested(*this, node);
            }
            return SyncReturn(SyncReturn::Ignored);
        });

        if (ToolbarButton* add = button("outlineNewLayer", "icons/layer-add.svg", "Layer")) {
            connect(add->onClick, [this](Control&) {
                newLayer();
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (ToolbarButton* group = button("outlineNewGroup", "icons/group.svg", "Group")) {
            connect(group->onClick, [this](Control&) {
                newGroup();
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (ToolbarButton* remove = button("outlineDelete", "icons/delete.svg", "Delete")) {
            connect(remove->onClick, [this](Control&) {
                deleteSelected();
                return SyncReturn(SyncReturn::Handled);
            });
        }

        connect(document_.onGraphChanged, [this](GraphDocument&) {
            graphEdited();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(selection_.onChanged, [this](Model&) {
            selectionChanged();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(model_->onRowsReplaced, [this](OutlineTreeModel&) {
            tree_->style().markDirty();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onCollapsedChanged, [this](Panel&) {
            if (!collapsed() && stale_) {
                refresh();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(body().onSizeChanged, [this](View&, const Size&) {
            layoutAll();
            return SyncReturn(SyncReturn::Ignored);
        });
        setPreferredBodyHeight(kPreferredHeight);
        refresh();
    }

    ToolbarButton* OutlinePanel::button(const char* name, const char* icon, const char* text) {
        auto* found = dynamic_cast<ToolbarButton*>(root_->findView(name));
        if (found != nullptr) {
            found->setIcon(icon);
            found->setIconSize(14.0f);
            found->setText(text);
        }
        return found;
    }

    void OutlinePanel::layoutAll() {
        const Rect own = body().bounds();
        const float width = own.width();
        const float height = (std::max)(own.height(), kPreferredHeight * 0.6f);
        const float inner = width - 2.0f * kPad;
        const float row = controlRowHeight(root_->effectiveControlSize());
        root_->setBounds(Rect(0.0f, 0.0f, width, height));
        body().setContentSize(Size(width, height));

        float y = 8.0f;
        modeRow_->setBounds(Rect(kPad, y, inner, row));
        modeTabs_->setBounds(Rect(0.0f, 0.0f, inner, row));
        y += row + kGap;
        filterField_->setBounds(Rect(kPad, y, inner, row));
        y += row + kGap;
        const float below = row + kGap + kStatusHeight + 8.0f;
        const float treeHeight = (std::max)(height - y - below - kGap, kMinTree);
        treeBox_->setBounds(Rect(kPad, y, inner, treeHeight));
        if (!treeBox_->childViews().empty()) {
            treeBox_->childViews().front()->setBounds(Rect(1.0f, 1.0f, inner - 2.0f, treeHeight - 2.0f));
        }
        y += treeHeight + kGap;
        buttons_->setBounds(Rect(kPad, y, inner, row));
        if (View* add = root_->findView("outlineNewLayer")) {
            add->setBounds(Rect(0.0f, 0.0f, kButtonWidth, row));
        }
        if (View* group = root_->findView("outlineNewGroup")) {
            group->setBounds(Rect(kButtonWidth + 4.0f, 0.0f, kButtonWidth, row));
        }
        if (View* remove = root_->findView("outlineDelete")) {
            remove->setBounds(Rect(inner - kButtonWidth, 0.0f, kButtonWidth, row));
        }
        for (View* child : buttons_->childViews()) {
            if (child->name().empty()) {
                child->setVisible(false);   // the mockup's spacer
            }
        }
        y += row + kGap;
        status_->setBounds(Rect(kPad, y, inner, kStatusHeight));
    }

    void OutlinePanel::setMode(Mode mode) {
        if (mode == mode_) {
            return;
        }
        mode_ = mode;
        updating_ = true;
        modeTabs_->setSelectedIndex(mode == Mode::Flow ? 1 : 0);
        updating_ = false;
        refresh();
    }

    void OutlinePanel::setFilter(const std::string& filter) {
        if (filter == filter_) {
            return;
        }
        filter_ = filter;
        if (utf16ToUtf8(filterField_->text()) != filter) {
            updating_ = true;
            filterField_->setText(utf8ToUtf16(filter));
            updating_ = false;
        }
        refresh();
    }

    void OutlinePanel::refresh() {
        if (collapsed() || document_.isLocked()) {
            stale_ = true;
            return;
        }
        stale_ = false;
        mark_ = document_.changesSince(mark_).mark;
        showRows(mode_ == Mode::Flow ? outlineFlowRows(document_, selection_) : outlineDocumentRows(document_, selection_));
    }

    void OutlinePanel::showRows(std::vector<OutlineRow> rows) {
        const std::vector<OutlineRow>& old = model_->rows();
        for (std::size_t i = 0; i < old.size(); ++i) {
            if (!model_->rowHasChildren(i)) {
                continue;
            }
            if (controller_->isExpanded(model_->pathOf(i))) {
                openKeys_.insert(old[i].key);
            } else {
                openKeys_.erase(old[i].key);
            }
        }
        updating_ = true;
        controller_->setExpandedPaths({});
        std::size_t layers = 0;
        std::size_t shapes = 0;
        for (const OutlineRow& row : rows) {
            layers += row.kind == OutlineRow::Kind::Layer ? 1 : 0;
            shapes += row.kind == OutlineRow::Kind::Shape ? 1 : 0;
        }
        const std::size_t total = rows.size();
        following_.clear();
        for (const OutlineRow& row : rows) {
            if (row.follows) {
                following_.insert(document_.itemOf(row.node));
            }
        }
        model_->setRows(filter_.empty() ? std::move(rows) : filterOutlineRows(rows, filter_));
        const std::vector<OutlineRow>& now = model_->rows();
        std::set<std::vector<std::size_t>> expanded;
        for (std::size_t i = 0; i < now.size(); ++i) {
            if (!model_->rowHasChildren(i)) {
                continue;
            }
            const bool firstSight = seenKeys_.insert(now[i].key).second;
            const bool open = openKeys_.count(now[i].key) != 0 || (firstSight && now[i].kind == OutlineRow::Kind::Layer);
            if (open || !filter_.empty()) {
                expanded.insert(model_->pathOf(i));
            }
        }
        controller_->setExpandedPaths(std::move(expanded));
        updating_ = false;
        showSelection();
        std::string text;
        if (mode_ == Mode::Document) {
            text = std::to_string(layers) + (layers == 1 ? " layer, " : " layers, ") + std::to_string(shapes) + (shapes == 1 ? " shape" : " shapes");
        } else {
            text = std::to_string(total) + (total == 1 ? " row" : " rows");
        }
        if (!filter_.empty()) {
            text += ", " + std::to_string(now.size() - std::count_if(now.begin(), now.end(), [](const OutlineRow& row) { return row.dim; })) + " match";
        }
        statusText_ = text;
        status_->setText(text);
        tree_->style().markDirty();
    }

    void OutlinePanel::graphEdited() {
        if (collapsed() || document_.isLocked() || stale_ || mode_ != Mode::Document || !filter_.empty() || !followEdits()) {
            refresh();
        }
    }

    void OutlinePanel::selectionChanged() {
        const GraphChanges changes = document_.changesSince(mark_);
        if (collapsed() || document_.isLocked() || stale_ || changes.everything || !changes.nodes.empty()) {
            graphEdited();
        }
        if (!stale_) {
            model_->setActive(selection_.activeLayer());
            showSelection();
        }
    }

    bool OutlinePanel::followEdits() {
        const GraphChanges changes = document_.changesSince(mark_);
        if (changes.everything) {
            return false;
        }
        mark_ = changes.mark;
        std::set<NodeRef> items = following_;
        for (const NodeRef& ref : changes.nodes) {
            const NodeRef item = document_.itemOf(ref);
            if (item.valid()) {
                items.insert(item);
            }
        }
        // The same rows, unless a layer or group was given something else or a shape has other rows than before.
        bool same = std::none_of(changes.rewired.begin(), changes.rewired.end(), [this](std::uint32_t scope) {
            const NodeRef owner = document_.parentOfScope(scope);
            return !owner.valid() || !document_.hasNode(owner) || objecttree::asContainer(document_.node(owner)) != nullptr;
        });
        for (auto it = items.begin(); same && it != items.end(); ++it) {
            same = document_.hasNode(*it);
            // An item comes into the rows only when a layer or group is wired anew; without that one not listed (in a symbol) stays so.
            if (same && model_->rowOfItem(*it) != nullptr) {
                const std::vector<OutlineRow> rows = outlineItemRows(document_, selection_, *it, 0, model_->rowOfItem(*it));
                same = model_->replaceRows(*it, rows);
                if (rows.front().follows) {
                    following_.insert(*it);
                } else {
                    following_.erase(*it);
                }
            }
        }
        if (!same) {
            showRows(model_->rowsAfter(document_, selection_, items));
        }
        return true;
    }

    std::optional<std::vector<std::size_t>> OutlinePanel::pathOfNode(const NodeRef& node) const {
        const std::vector<OutlineRow>& rows = model_->rows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].node == node && rows[i].kind != OutlineRow::Kind::Link) {
                return model_->pathOf(i);
            }
        }
        return std::nullopt;
    }

    bool OutlinePanel::ownsSelection() const {
        return selection_.document() == &document_;
    }

    void OutlinePanel::showSelection() {
        static const std::vector<NodeRef> none;
        const std::vector<NodeRef>& items = ownsSelection() ? selection_.items() : none;
        const std::vector<OutlineRow>& rows = model_->rows();
        const bool reveal = items != shownSelection_;
        shownSelection_ = items;
        updating_ = true;
        tree_->clearSelection();
        const std::unordered_set<NodeRef> selected(items.begin(), items.end());
        std::vector<std::vector<std::size_t>> paths;
        for (std::size_t i = 0; !selected.empty() && i < rows.size(); ++i) {
            if (selected.count(rows[i].node) != 0) {
                paths.push_back(model_->pathOf(i));
            }
        }
        if (reveal && !paths.empty()) {
            std::set<std::vector<std::size_t>> expanded = controller_->expandedPaths();
            for (const std::vector<std::size_t>& path : paths) {
                for (std::size_t depth = 1; depth < path.size(); ++depth) {
                    expanded.insert(std::vector<std::size_t>(path.begin(), path.begin() + std::ptrdiff_t(depth)));
                }
            }
            controller_->setExpandedPaths(std::move(expanded));
        }
        for (const std::vector<std::size_t>& path : paths) {
            tree_->addToSelection(path);
        }
        updating_ = false;
    }

    void OutlinePanel::treeSelectionChanged() {
        if (!ownsSelection()) {
            showSelection();
            return;
        }
        std::vector<NodeRef> nodes;
        for (const std::vector<std::size_t>& path : tree_->selectedPaths()) {
            if (const OutlineRow* row = model_->rowAt(path)) {
                nodes.push_back(row->node);
            }
        }
        if (!selection_.selectNodes(nodes, SelectionModel::Combine::Replace)) {
            showSelection();   // nothing changed in the model: the tree shows the selection again
        }
    }

    bool OutlinePanel::toggleVisible(std::size_t index) {
        const std::vector<OutlineRow>& rows = model_->rows();
        if (index >= rows.size() || !rows[index].toggles) {
            return false;
        }
        const NodeRef node = rows[index].node;
        const bool show = rows[index].hidden;
        try {
            document_.setObjectVisible(node, show);
        } catch (const std::exception& error) {
            say(error.what());
            return false;
        }
        return true;
    }

    bool OutlinePanel::toggleLocked(std::size_t index) {
        const std::vector<OutlineRow>& rows = model_->rows();
        if (index >= rows.size() || !rows[index].toggles) {
            return false;
        }
        const NodeRef node = rows[index].node;
        const bool lock = !rows[index].locked;
        try {
            document_.setObjectLocked(node, lock);
        } catch (const std::exception& error) {
            say(error.what());
            return false;
        }
        return true;
    }

    bool OutlinePanel::newLayer() {
        try {
            const NodeRef layer = document_.addLayer();
            selection_.set(layer);
            say("Added " + document_.node(layer).name());
        } catch (const std::exception& error) {
            say(error.what());
            return false;
        }
        return true;
    }

    bool OutlinePanel::newGroup() {
        NodeRef parent = selection_.find(SelectionModel::Role::Object);
        if (!isObject(document_, parent)) {
            parent = selection_.activeLayer();
        }
        try {
            if (!isObject(document_, parent)) {
                const std::vector<NodeRef> layers = document_.childrenOf();
                parent = layers.empty() ? document_.addLayer() : layers.back();
            }
            const NodeRef group = document_.addGroup(parent);
            selection_.set(group);
            say("Added " + document_.node(group).name() + " to " + document_.itemLabel(selection_.find(SelectionModel::Role::Layer, group)));
        } catch (const std::exception& error) {
            say(error.what());
            return false;
        }
        return true;
    }

    bool OutlinePanel::beginRename(std::size_t row) {
        const std::vector<OutlineRow>& all = model_->rows();
        if (row >= all.size() || all[row].kind == OutlineRow::Kind::Node || all[row].kind == OutlineRow::Kind::Link) {
            return false;
        }
        const NodeRef node = all[row].node;
        if (!document_.hasNode(node) || dynamic_cast<const ObjectNode*>(&document_.node(node)) == nullptr) {
            return false;
        }
        const std::vector<std::size_t> path = model_->pathOf(row);
        for (std::size_t depth = 1; depth < path.size(); ++depth) {
            controller_->setExpanded(std::vector<std::size_t>(path.begin(), path.begin() + std::ptrdiff_t(depth)), true);
        }
        if (RootView* rootView = tree_->rootView()) {
            rootView->updateLayout();
        }
        const std::optional<Rect> rect = tree_->rectForPath(path);
        if (!rect) {
            return false;
        }
        renameNode_ = node;
        renameField_->setBounds(*rect);
        renameField_->setText(utf8ToUtf16(objectLabel(document_.node(node))));
        renameField_->setVisible(true);
        if (RootView* rootView = renameField_->rootView()) {
            rootView->setFocusedSubView(renameField_);
        }
        renameField_->selectAll();
        return true;
    }

    std::optional<std::size_t> OutlinePanel::renaming() const {
        if (!renameField_->isVisible() || !renameNode_.valid()) {
            return std::nullopt;
        }
        const std::vector<OutlineRow>& all = model_->rows();
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (all[i].node == renameNode_ && all[i].kind != OutlineRow::Kind::Node && all[i].kind != OutlineRow::Kind::Link) {
                return i;
            }
        }
        return std::nullopt;
    }

    void OutlinePanel::endRename(bool keep) {
        if (!renameField_->isVisible()) {
            return;
        }
        const NodeRef node = renameNode_;
        const std::string label = utf16ToUtf8(renameField_->text());
        renameNode_ = NodeRef();
        renameField_->setVisible(false);   // first: renaming rebuilds the rows, and losing the focus comes back here
        if (keep && node.valid() && document_.hasNode(node) && label != objectLabel(document_.node(node))) {
            try {
                document_.renameObject(node, label);
                say("Renamed " + label);
            } catch (const std::exception& error) {
                say(error.what());
            }
        }
        if (RootView* rootView = tree_->rootView()) {
            rootView->setFocusedSubView(tree_);
        }
    }

    bool OutlinePanel::renameRow(std::size_t row, const std::string& label) {
        if (!beginRename(row)) {
            say("Only a layer, a group or a shape can be renamed");
            return false;
        }
        renameField_->setText(utf8ToUtf16(label));
        const std::size_t depth = document_.undoStack().depth();
        endRename(true);
        return document_.undoStack().depth() > depth;
    }

    bool OutlinePanel::deleteSelected() {
        std::vector<NodeRef> doomed;
        const auto add = [&doomed](const NodeRef& node) {
            if (std::find(doomed.begin(), doomed.end(), node) == doomed.end()) {
                doomed.push_back(node);
            }
        };
        for (const std::vector<std::size_t>& path : tree_->selectedPaths()) {
            const OutlineRow* row = model_->rowAt(path);
            if (row == nullptr || row->kind == OutlineRow::Kind::Link) {
                continue;
            }
            NodeRef item = document_.itemOf(row->node);
            const bool source = item.valid() && shapeOf(document_, item) == row->node;
            if (row->kind != OutlineRow::Kind::Shape && !source) {
                item = kNoNode;
            }
            if (item.valid() && document_.hasNode(item) && document_.node(item).hasTag(shapeTag)) {
                add(item);   // a shape object goes whole, also from the row of its source
            } else if (row->kind == OutlineRow::Kind::Shape) {
                for (const NodeRef& node : shapeChainOf(document_, row->node)) {
                    add(node);
                }
            } else {
                add(row->node);
            }
        }
        if (doomed.empty()) {
            say("Select a row to delete");
            return false;
        }
        try {
            document_.removeGraphNodes(doomed);
        } catch (const std::exception& error) {
            say(error.what());
            return false;
        }
        return true;
    }

    void OutlinePanel::say(const std::string& text) {
        onMessage.syncCall(*this, text);
    }

}
