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
        // TC-16: renaming a layer, group or shape row (a double-click on it, or this): a text field over the row holding its label; Enter
        // renames (SketchDocument::renameObject, one undo step), Esc or leaving the field drops it. False for a row that is no object.
        bool beginRename(std::size_t row);
        // Renames the row's object to `label` as Enter does; false (with the reason said) when refused.
        bool renameRow(std::size_t row, const std::string& label);
        // The row being renamed while the field shows.
        std::optional<std::size_t> renaming() const;
        newui::TextField* renameField() { return renameField_; }

        // A refusal or a result for the window's status line.
        newui::Delegate<OutlinePanel, const std::string&> onMessage;
        // The mark of a missing font or picture was double-clicked, on the row of this node. Fired when the button is let go: what answers may
        // open a dialog.
        newui::Delegate<OutlinePanel, const NodeRef&> onMissingRequested;

    private:
        void graphEdited();
        void selectionChanged();
        // Makes the rows of the items edited since the rows were built again; false when all of them have to be read again.
        bool followEdits();
        // Builds the tree of these rows, with what was open still open.
        void showRows(std::vector<OutlineRow> rows);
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
        newui::TextField* renameField_ = nullptr;   // a child of the tree, shown over the row being renamed
        NodeRef renameNode_;                        // the row's node while the field shows
        std::optional<std::vector<std::size_t>> pressedPath_;   // the last row pressed, which a double-click renames
        bool pressedMissing_ = false;               // that press was on the row's mark of a missing font or picture
        NodeRef missingNode_;                       // the row's node between a double-click on the mark and its release
        void endRename(bool keep);
        OutlineTreeController* controller_ = nullptr;
        OutlineTreeModel* model_ = nullptr;

        Mode mode_ = Mode::Document;
        std::string filter_;
        std::string statusText_;
        std::set<std::string> openKeys_;
        std::set<std::string> seenKeys_;
        std::uint64_t mark_ = 0;                // GraphDocument::changesSince, when the rows were last brought up to date
        std::set<NodeRef> following_;           // the items whose row follows what else changes (OutlineRow::follows)
        std::vector<NodeRef> shownSelection_;  // what showSelection last opened the rows above
        bool updating_ = false;
        bool stale_ = false;
    };

}
