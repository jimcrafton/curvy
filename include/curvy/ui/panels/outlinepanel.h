#pragma once

#include "curvy/ui/panels/outlinetree.h"
#include "curvy/ui/workspace/panel.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/segmentedcontrol.h>

#include <set>
#include <string>
#include <vector>

namespace curvy {

    // The Outline panel of the right dock (Resources/outlinePanel.newui, shell plan S6): the graph as a tree. Document arranges it as layers,
    // groups and shapes (a shape opens to its chain); Flow follows the wiring from the render node. Both are views of the same graph: the tree
    // follows every edit and undo, and selection goes both ways through the SelectionModel. On a layer or group row the eye hides it (bypasses
    // the object) and the lock keeps its shapes from being picked on the canvas; the active layer, where new shapes go, is amber.
    // @reflect ignore=true
    class OutlinePanel : public Panel {
    public:
        enum class Mode { Document, Flow };

        OutlinePanel(SketchDocument& document, SelectionModel& selection);

        // Builds the rows again (the panel does so itself on every graph and selection change; the owner calls it after a document is shown).
        void refresh();

        Mode mode() const { return mode_; }
        void setMode(Mode mode);
        const std::string& filter() const { return filter_; }
        void setFilter(const std::string& filter);

        // The tree as it is now, for tests and scripts: every row, open or not.
        const std::vector<OutlineRow>& rows() const { return model_->rows(); }
        newui::TreeView& tree() { return *tree_; }
        const std::string& status() const { return statusText_; }
        // The visible row whose node is `node`, or none.
        std::optional<std::vector<std::size_t>> pathOfNode(const NodeRef& node) const;

        // What a press on the row's eye or lock does; false (with a message) when refused.
        bool toggleVisible(std::size_t row);
        bool toggleLocked(std::size_t row);
        // The buttons: a new layer on top (selected, so it is active); a new group in the selected layer or group (else the active layer);
        // deleting what is selected in the tree (a shape row takes its whole chain), as one undo step.
        bool newLayer();
        bool newGroup();
        bool deleteSelected();

        // A refusal or a result for the window's status line.
        newui::Delegate<OutlinePanel, const std::string&> onMessage;

    private:
        void layoutAll();
        void showSelection();
        bool ownsSelection() const;
        void treeSelectionChanged();
        void say(const std::string& text);
        newui::ToolbarButton* button(const char* name, const char* icon, const char* text);

        SketchDocument& document_;
        SelectionModel& selection_;
        newui::SubView* root_ = nullptr;
        newui::SubView* modeRow_ = nullptr;
        newui::SegmentedControl* modeTabs_ = nullptr;
        newui::TextField* filterField_ = nullptr;
        newui::SubView* treeBox_ = nullptr;
        newui::SubView* buttons_ = nullptr;
        newui::Label* status_ = nullptr;
        newui::TreeView* tree_ = nullptr;
        OutlineTreeController* controller_ = nullptr;
        OutlineTreeModel* model_ = nullptr;

        Mode mode_ = Mode::Document;
        std::string filter_;
        std::string statusText_;
        std::set<std::string> openKeys_;
        std::set<std::string> seenKeys_;
        std::vector<NodeRef> shownSelection_;   // what showSelection last opened the rows above
        bool updating_ = false;
        bool stale_ = false;
    };

}
