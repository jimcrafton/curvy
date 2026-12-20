#pragma once

#include "curvy/ui/widgets/keydiamond.h"
#include "curvy/document/noderef.h"
#include "curvy/ui/widgets/numberscrubber.h"
#include "curvy/ui/workspace/panel.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/base/units.h"

#include <newui/controls.h>
#include <newui/delegate.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Transform panel of the right dock: two tabs over the selection, Object (the transform of the layer or group the selected shape belongs to)
    // and Local (the transform node on the shape itself). It only shows and edits transform nodes that already exist in the graph; the Local tab
    // offers an Add button, and Add is the one thing that creates a node (one undo step), because making graph nodes is the user's call. Enter in a field commits
    // it as one undo step and dragging sideways on a caption scrubs it (one undo step per drag), as in the Node panel. The owner calls refresh() when the
    // selection or the graph changed. The selection model and the document must outlive the panel's use; the owner calls refresh() only while they live.
    // @reflect ignore=true
    class TransformPanel : public Panel {
    public:
        enum class Part { Object, Local };

        TransformPanel(SketchDocument& document, SelectionModel& selection);

        // Reads the selection again and shows the nodes it maps to.
        void refresh();
        // The time moved: the fields of animated parameters show their values at it. A field with the keyboard keeps its text, and nothing
        // changes during a drag.
        void followTime();

        // Fired after the panel changed the document, so the owner can repaint the other views.
        newui::Delegate<TransformPanel> onEdited;
        // Fired after an edit was refused (the text says why).
        newui::Delegate<TransformPanel, const std::string&> onRefused;

        // What the panel shows, for tests. `param` is the node's parameter name: tx ty rot sx sy skew px py.
        bool hasNode(Part part) const { return pages_[index(part)].shown; }
        bool addButtonShown() const;
        newui::TabControl& tabs() { return *tabs_; }
        // How tall the page's content is, and whether the scrolling area that holds it has a size (so it can be seen).
        float contentHeight(Part part) const { return pages_[index(part)].contentHeight; }
        bool scrollHasSize(Part part) const;
        std::string note(Part part) const;
        std::string value(Part part, const std::string& param) const;
        // Types into a field and commits it, as Enter does.
        void setValue(Part part, const std::string& param, const std::string& text);
        // Creates the local transform of the selected shape, between its generator and what the generator fed; false when there is no shape or
        // it already has one.
        bool addLocalTransform();
        // The row's key diamond (shown at its left; a click keys or unkeys the parameter at the playhead), for tests.
        KeyDiamond& keyDiamond(Part part, const std::string& param);
        // AN-16, the transform offset: the line that describes it (empty when it is the identity, and then hidden), and what the buttons
        // under it do: zero all, move, rotate or scale (SketchDocument::zeroTransforms), extract or reset it. `what` is all, move, rotate,
        // scale, extract or reset; false when the page shows no transform.
        std::string offsetText(Part part) const;
        bool offsetAction(Part part, const std::string& what);

        // AN-22, references, as the Node panel's: a right-click on a field offers Copy reference, Paste reference and Paste reference
        // (absolute). `param` is the row's parameter; nothing happens when the page shows no node.
        void copyReference(Part part, const std::string& param);
        void pasteReference(Part part, const std::string& param, bool absolute);
        // The field that had the keyboard last (what the param.* reference commands act on); false when none has since the panel was made.
        bool lastField(Part& part, std::string& param) const;
        newui::Delegate<TransformPanel, const std::string&> setClipboard;
        newui::Delegate<TransformPanel, std::string&> getClipboard;
        newui::Delegate<TransformPanel, const std::string&> onMessage;
        newui::Delegate<TransformPanel> onFieldFocused;

    private:
        struct Row {
            const char* param;
            KeyDiamond* key = nullptr;
            newui::Label* caption = nullptr;
            newui::TextField* field = nullptr;
            NumberScrubber* scrubber = nullptr;   // owned by the caption
            newui::Label* goes = nullptr;         // where an edit goes while an animation layer is active (showEditTarget)
        };
        struct Page {
            newui::TabPage* tab = nullptr;
            newui::ScrollView* scroll = nullptr;   // the rows are in it, so a short panel scrolls instead of clipping them
            float contentHeight = 0.0f;
            newui::Label* note = nullptr;
            newui::Button* add = nullptr;
            newui::Label* offset = nullptr;
            std::vector<newui::Button*> zero;      // all, move, rotate, scale
            std::vector<newui::Button*> offsetButtons;   // extract, reset: only while there is an offset
            bool hasOffset = false;
            std::vector<Row> rows;
            NodeRef node;
            bool shown = false;
            bool targets = false;   // the rows show where an edit goes (an animation layer is active)
        };

        static std::size_t index(Part part) { return part == Part::Object ? 0 : 1; }
        std::string numberText(const std::string& param, double stored) const;
        void buildPage(Part part, const char* title);
        void layoutParts();
        void commit(Part part, std::size_t row);
        void toggleKey(Part part, std::size_t row);
        // The key diamonds and the field colours (keyed, expression or plain).
        void showKeys(Page& page);
        std::string fieldText(const NodeRef& node, const std::string& param);
        void themeChanged() override;
        NodeRef nodeFor(Part part) const;
        // The offset as a person reads it: move, rotation and scale, in the document's units.
        std::string describeOffset(const jitnodes::Matrix2D& offset) const;

        SketchDocument& document_;
        SelectionModel& selection_;
        newui::TabControl* tabs_ = nullptr;
        Page pages_[2];
        std::optional<jitnodes::GraphSnapshot> scrubBefore_;
        bool hasLastField_ = false;
        Part lastPart_ = Part::Object;
        std::string lastParam_;
        std::string clipboardText();
    };

}
