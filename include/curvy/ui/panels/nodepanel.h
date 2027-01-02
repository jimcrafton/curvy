#pragma once

#include "curvy/ui/scripting/codeeditorview.h"
#include "curvy/ui/swatches/colorpickercard.h"
#include "curvy/ui/widgets/keydiamond.h"
#include "curvy/document/noderef.h"
#include "curvy/ui/panels/gradientsection.h"
#include "curvy/ui/panels/imagesection.h"
#include "curvy/ui/panels/symbolsection.h"
#include "curvy/ui/panels/pointssection.h"
#include "curvy/ui/panels/textsection.h"
#include "curvy/ui/widgets/numberscrubber.h"
#include "curvy/ui/workspace/panel.h"
#include "curvy/ui/swatches/rampeditorcard.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/swatches/swatchpalettecontroller.h"
#include "curvy/base/units.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/view.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Node panel of the right dock (content in Resources/nodePanel.newui): the selected node's name, type and tags, its Display / Bypass /
    // Freeze buttons, every parameter as an editable row in a scroll view, and what feeds it and what uses it. A node's r, g and b are shown as
    // one colour row (a swatch and a #RRGGBB field). Enter in the name or a field commits it as one undo step; dragging sideways on a number's
    // caption scrubs it (one undo step per drag). The buttons only report a command; the owner runs it. The owner shows the node of the
    // selection (SelectionModel::primary), whether it was picked in the graph view or on the canvas.
    // The colour card a colour row opens is a child of `pickerHost` (the canvas), at its top right next to the dock.
    // @reflect ignore=true
    class NodePanel : public Panel {
    public:
        // The panel asks for the height its fixed sections need plus this many parameter rows (most nodes have fewer, and a node with more scrolls them);
        // a fixed number, so the panel does not change height as the selection changes. A shorter body lays the content out at kLeastParamRows and scrolls.
        static constexpr std::size_t kPreferredParamRows = 8;
        static constexpr std::size_t kLeastParamRows = 3;
        // One control height of the UI font.
        static float paramRowHeight();
        // The height of the content with `paramRows` parameter rows (what layoutContent and the preferred height are worked out from).
        float contentHeightFor(std::size_t paramRows) const;
        // The bottom of the lowest visible section of the content, for tests: the body must be at least this tall or the last line is cut off.
        float contentBottom() const;

        NodePanel(SketchDocument& document, newui::SubView& pickerHost);
        ~NodePanel() override;

        // Shows this node; an invalid ref shows an empty panel.
        void show(const NodeRef& node);
        // The time moved: the rows of animated parameters show their values at it. A field with the keyboard keeps its text, and nothing
        // changes during a drag.
        void followTime();
        // Puts the keyboard in the name field (what the ring's Rename does).
        void focusName();
        // The graph the shown node belongs to: the library graph while that is on show, null for the document's own. Units, recent colours and the
        // colour card's palettes always come from the document.
        void setGraphDocument(GraphDocument* graph);

        // "graph.display", "graph.bypass" or "graph.freeze" from the buttons.
        newui::Delegate<NodePanel, const std::string&> onCommand;
        // The Render frames to disk button, shown for an image output node (imageOut) of the document's root graph: the owner renders that
        // node (DocumentsController::renderOutput).
        newui::Delegate<NodePanel, const NodeRef&> onRenderOutput;
        bool rendersToDisk() const;
        // Fired after the panel changed the document (a rename or a number), so the owner can refresh the other views.
        newui::Delegate<NodePanel> onEdited;
        // Fired after an edit was refused (the text says why).
        newui::Delegate<NodePanel, const std::string&> onRefused;
        // Asked before a linked swatch is used on a colour row that has keys or an expression: the question and the answer, filled with
        // false (cancel: nothing changes); true clears the row's animation and ties it to the swatch (SketchDocument::tieSwatch).
        newui::Delegate<NodePanel, const std::string&, bool&> onAskClearAnimation;

        // AN-22, references. A number row (not a colour, a choice or a ramp) can be copied as a reference and given one; a right-click on its
        // field offers Copy reference, Paste reference and Paste reference (absolute).
        bool referenceRow(std::size_t row) const;
        // Puts the row's parameter's reference (SketchDocument::parameterReference) on the clipboard and says so (onMessage).
        void copyReference(std::size_t row);
        // Sets the row's parameter to read the clipboard's reference, relative or `absolute` (SketchDocument::pasteReference), one undo step;
        // the row then shows the expression. A refusal goes to onRefused.
        void pasteReference(std::size_t row, bool absolute);
        // The row whose field had the keyboard last since the node was shown, which the param.* reference commands act on; npos for none.
        std::size_t lastFieldRow() const { return lastFieldRow_; }
        // Queries for the clipboard, asked first (tests answer them); without an answer the system clipboard is used.
        newui::Delegate<NodePanel, const std::string&> setClipboard;
        newui::Delegate<NodePanel, std::string&> getClipboard;
        // A short message for the hint line (what was copied or pasted).
        newui::Delegate<NodePanel, const std::string&> onMessage;
        // Fired when a row's field takes the keyboard.
        newui::Delegate<NodePanel> onFieldFocused;

        // What the panel shows, for tests.
        std::string title() const;
        std::string kind() const;
        std::string name() const;
        std::string tagsText() const;
        std::size_t paramCount() const { return entries_.size(); }
        std::string paramCaption(std::size_t row) const;
        std::string paramValue(std::size_t row) const;
        bool paramShown(std::size_t row) const;
        // True only for a row whose parameter is a scalar (jitnodes::Node::paramKind): dragging its caption or its slider changes it.
        bool paramDraggable(std::size_t row) const;
        // Types into a row's field and commits it, as Enter does.
        void setParam(std::size_t row, const std::string& text);
        // The key diamond at the left of a row: shown for a number that can be keyed (a scalar float with no expression); a click keys or
        // unkeys it at the playhead, one undo step.
        KeyDiamond& paramKey(std::size_t row) { return *rows_.at(row).key; }
        void toggleParamKey(std::size_t row);
        newui::Color paramFieldColour(std::size_t row) const { return rows_.at(row).field->textColor(); }
        // A keyed number's field is in the accent colour, one an expression drives in the theme's expression colour, showing the expression.
        void themeChanged() override;
        void rename(const std::string& text);
        // The Tags field leaves out the tags the program keeps for itself (GraphDocument::isInternalTag); they stay on the node, and typing one is
        // refused.
        // Sets the node's tags from words separated by spaces, as one undo step; the panel shows the node as it is afterwards (a refused edit
        // goes to onRefused and the field goes back). A word `<parameter>.<tag>` (width.scrub:W) is a tag of that number parameter instead,
        // and keeps its commas (width.snaps:1,2,4); the field shows the tags a person added to parameters the same way.
        void retag(const std::string& text);

        // The scrub key field at the right of a number row (not a choice or a ramp) and of a colour row (docs/scrub-designer-plan.md stage 4):
        // the node's own scrub keys for it (ownScrubKeys: one letter or digit, or any of H, S, B for a colour). Enter, or leaving the field,
        // stores what it holds as one undo step (setOwnScrubKeys); a refused key goes to onRefused and the field goes back.
        static constexpr float kScrubKeyWidth = 34.0f;
        bool hasScrubKey(std::size_t row) const;
        std::string paramScrubKeys(std::size_t row) const;
        void setParamScrubKeys(std::size_t row, const std::string& keys);
        newui::TextField& paramScrubKeyField(std::size_t row) { return *rows_.at(row).scrubKey; }
        newui::TextField& paramField(std::size_t row) { return *rows_.at(row).field; }

        // The wrangle code section (Resources/nodePanelCode.newui), shown for a `wrangle` node: a "Code" toggle row, and when it is open a
        // CodeEditorView with Commit, Revert and the class button (Points / Primitives). The editor's text is the node's `code` until it is
        // edited; Commit (or Ctrl+Enter) stores it as one undo step, Revert puts the node's text back, and the cook's error shows under the
        // editor. Opening it asks the owner for a wider panel (onCodeToggled). Parameters the code declares are ordinary rows; one with both
        // limits has a slider too.
        bool codeShown() const;
        bool codeOpen() const { return codeOpen_; }
        void setCodeOpen(bool open);
        std::string codeText() const;
        void setCodeText(const std::string& text);
        void commitCode();
        void revertCode();
        bool codeModified() const;
        // "point" or "primitive"; one undo step.
        void setCodeClass(const std::string& value);
        std::string codeClass() const;
        // The message the node's cook fails with (empty when it cooks).
        std::string cookError() const;
        // The editor's own syntax problem line.
        std::string codeProblem() const;
        CodeEditorView* codeEditor() const { return editor_; }
        bool paramHasSlider(std::size_t row) const;
        // A parameter tagged "choices:A,B,C" (an object's blend) is a dropdown of those names; its value is the index.
        bool paramIsChoice(std::size_t row) const;
        std::string paramChoice(std::size_t row) const;
        void chooseParam(std::size_t row, std::size_t index);
        // The width the code section wants the panel to have, and called with true when it opens and false when it closes.
        static constexpr float kCodeWidth = 380.0f;
        newui::Delegate<NodePanel, bool> onCodeToggled;
        // The same section edits the code of a `python` node (the editor then colours Python and class button is hidden). The owner supplies
        // Python's syntax check, and is told the text the user commits before the node gets it: code the user typed is trusted, so the
        // node's first cook does not ask whether it may run (PythonNodeTrust::trust).
        newui::Delegate<NodePanel, const std::string&, std::optional<SyntaxProblem>&> onCheckPython;
        newui::Delegate<NodePanel, const std::string&> onPythonCodeCommitted;
        // The Allow button on the error line, shown when the cook of a python node was refused because its code is not allowed: the owner allows
        // this text (the node's own, not what the editor holds); the panel then shows the node again.
        newui::Delegate<NodePanel, const std::string&> onPythonCodeAllowed;
        bool allowShown() const;
        void allowCode();
        // True when the section is showing a python node.
        bool codeIsPython() const { return pythonShown_; }

        // The text section, shown while the node is in a text of the document (its shape object, the Text node, its fill, ...).
        TextSection& textSection() { return *textSection_; }
        ImageSection& imageSection() { return *imageSection_; }
        PointsSection& pointsSection() { return *pointsSection_; }
        SymbolSection& symbolSection() { return *symbolSection_; }
        // How a fill or stroke node is painted. Its rows leave out what does not count: a solid one's gradient numbers, a gradient's colour, and
        // of the axis either the angle or its ends.
        GradientSection& gradientSection() { return *gradientSection_; }

        // The colour card a colour row's swatch opens (a floating box in the node area: wheel, RGB / HSB / CMYK / Gray sliders, alpha when the colour has
        // one, hex); clicking the swatch again closes it. It edits the row's r, g, b (and alpha) live and makes each gesture one undo step. Closed when
        // another node is shown.
        void toggleColorPicker(std::size_t row);
        void closeColorPicker();
        bool colorPickerOpen() const;
        ColorPickerCard* colorPicker() const { return picker_; }
        // Applies the index'th recent colour (0 is the newest) to the open card's colour, as a swatch click does (keys 1 to 8). False when the
        // card is closed or there are fewer recent colours.
        bool useRecentColor(std::size_t index);
        // The card's palettes: the document's, plus the automatic Recent (the colours the card applied this session).
        SwatchPaletteController* swatches() const { return swatches_; }

        // A ramp parameter (a remap node's `ramp`) is a row of its own: the text of the ramp in the field (Enter stores it as one undo step; text that
        // is not a ramp is refused with the parser's message), a thumbnail of the curve, and the ramp editor card the thumbnail opens (a floating box at
        // the top right of the canvas, like the colour card; clicking the thumbnail again closes it). The card edits the parameter live and makes each
        // gesture one undo step. Closed when another node is shown.
        bool paramIsRamp(std::size_t row) const { return row < entries_.size() && entries_[row].isRamp(); }
        void toggleRampEditor(std::size_t row);
        // A ramp row of a node inside a subnet has a Promote button (GraphDocument::promoteRamp): the curve moves to a ramp of the subnet and
        // the row follows it.
        void promoteRamp(std::size_t row);
        bool promoteShown(std::size_t row) const;
        void closeRampEditor();
        bool rampEditorOpen() const { return rampCard_ != nullptr && rampCard_->isOpen(); }
        RampEditorCard* rampEditor() const { return rampCard_; }

        // "#RRGGBB" (or "#RRGGBBAA" with an alpha) for channels in 0..1, and back; false when the text is not a colour. parseColor sets hasAlpha
        // for the 8 digit form and leaves `a` alone otherwise.
        static std::string colorText(float r, float g, float b);
        static std::string colorText(float r, float g, float b, float a);
        static bool parseColor(const std::string& text, float& r, float& g, float& b, float& a, bool& hasAlpha);

    private:
        // One shown row: a number (name is the parameter), or a colour made of the parameters tagged "group:<name>" and "kind:color" (name is the
        // group; r, g, b and a are the parameters tagged channel:r|g|b|a, a may be empty). unit comes from the parameter's "unit:" tag, the
        // optional limits from "min:" and "max:" (a typed or scrubbed number is kept within them).
        struct Entry {
            std::string name;
            jitnodes::ParamKind kind = jitnodes::ParamKind::scalar;   // decides the row's controls
            bool isColor() const { return kind == jitnodes::ParamKind::color; }
            bool isRamp() const { return kind == jitnodes::ParamKind::ramp; }
            double unit = 1.0;
            Quantity quantity = Quantity::None;   // from the "quantity:" tag: the row shows and reads the document's unit; the node keeps points / degrees
            std::optional<double> minimum, maximum;
            std::vector<std::string> choices;   // from the "choices:A,B,C" tag: the value is the index, shown as a dropdown of names
            std::string r, g, b, a;
        };
        struct Row {
            KeyDiamond* key = nullptr;
            newui::Label* caption = nullptr;
            RampThumbView* thumb = nullptr;
            newui::Label* rampCount = nullptr;
            newui::Button* rampEdit = nullptr;
            newui::Button* rampPromote = nullptr;
            newui::TextField* field = nullptr;
            newui::SubView* swatch = nullptr;
            newui::Slider* slider = nullptr;
            newui::DropDownList* choice = nullptr;
            newui::TextField* scrubKey = nullptr;
            NumberScrubber* scrubber = nullptr;   // owned by the caption
            newui::Label* goes = nullptr;         // where an edit goes while an animation layer is active (showEditTarget)
        };
        void buildCodeSection();
        void buildTextSection();
        void buildImageSection();
        void buildPointsSection();
        void buildSymbolSection();
        void buildGradientSection();
        static std::vector<std::string> shownLookNames(const jitnodes::Node& node, bool ofText, std::vector<std::string> names);
        float preferredHeight() const;
        void placeAfterData(newui::SubView* section);
        // Shows the section for `node`, laying the content out again when its height changed.
        void updateText(const NodeRef& node);
        // While a text is shown: its section and the rows show an edit made elsewhere (a scrub or the ticks on the canvas, a command).
        void followTextEdit();
        TextSection* textSection_ = nullptr;
        ImageSection* imageSection_ = nullptr;
        PointsSection* pointsSection_ = nullptr;
        SymbolSection* symbolSection_ = nullptr;
        GradientSection* gradientSection_ = nullptr;
        void layoutCode();
        void updateCode(const jitnodes::Node* shown, bool nodeChanged);
        std::string committedCode() const;
        void useEditor(CodeEditorView* editor);
        static bool hasCode(const jitnodes::Node* node);
        // A fill or stroke with a function paint, whose program is the code.
        static bool paintsByCode(const jitnodes::Node& node);
        static std::string codeParam(const jitnodes::Node& node);
        void sliderChanged(std::size_t row);
        newui::SubView* codeRow_ = nullptr;
        newui::SubView* codeSection_ = nullptr;
        newui::SubView* editorHost_ = nullptr;
        newui::Button* codeToggle_ = nullptr;
        newui::View* classLabel_ = nullptr;
        newui::Button* classButton_ = nullptr;
        newui::Label* cookErrorLabel_ = nullptr;
        std::string notedProgram_, programNote_;   // a function paint's, and what there is to say of it
        newui::Button* allowButton_ = nullptr;
        newui::SubView* renderRow_ = nullptr;
        CodeEditorView* editor_ = nullptr;          // the one on show: wrangleEditor_ or pythonEditor_
        CodeEditorView* wrangleEditor_ = nullptr;
        CodeEditorView* pythonEditor_ = nullptr;
        bool pythonShown_ = false;
        bool codeOpen_ = false;
        std::string loadedCode_;   // the node's text as the editor last took it; an editor holding something else has unsaved edits
        bool sliding_ = false;
        void finishSlide();   // records an open slider gesture as one undo step
        bool updatingSlider_ = false;
        bool updatingChoice_ = false;   // the panel itself is setting a slider
        std::string sliderName_;
        std::optional<jitnodes::GraphSnapshot> sliderBefore_;

        newui::Label* label(const std::string& name) const;
        newui::TextField* field(const std::string& name) const;
        void commitName();
        void commitTags();
        void commitParam(std::size_t row);
        void makeRow();
        void layoutRows();
        void fillRow(std::size_t row);
        void fillRowParts(std::size_t row);
        static double clampTo(const Entry& entry, double value);
        std::string displayText(const Entry& entry, double stored) const;
        static std::string limitText(const Entry& entry);
        void syncPicker();
        void syncRampEditor();
        // The input values the shown node's ramp works on (a `remap` reads one attribute of its input; the last stroke's points), as positions in
        // the ramp's 0..1 domain, for the ghost marks of the card.
        std::vector<double> rampGhost() const;
        void makeRampEditor();
        void commitRamp(std::size_t row, const std::string& text);
        void makePicker();
        void applyPicker();
        void useLinkedSwatch(const Swatch& swatch);

        newui::SubView& loadContent();
        void layoutContent();
        float fixedContentHeight() const;

        newui::SubView& root_;   // the loaded content, in the body
        newui::SubView& pickerHost_;
        ColorPickerCard* picker_ = nullptr;
        SwatchPaletteController* swatches_ = nullptr;   // owned by picker_
        NodeRef pickerNode_;      // the colour the card edits: a row here, or one the symbol section shows
        Entry pickerEntry_;
        bool pickerStop_ = false; // it edits the gradient section's selected stop instead
        bool pickerValid() const;
        void showPicker();
        void toggleStopPicker();
        void openColorPicker(const NodeRef& node, const Entry& entry);
        // Shows the colour in its row after the card changed it.
        void showPicked();
        std::optional<jitnodes::GraphSnapshot> pickerBefore_;
        RampEditorCard* rampCard_ = nullptr;   // a child of the picker host, which outlives the panel
        std::size_t rampRow_ = 0;
        std::optional<jitnodes::GraphSnapshot> rampBefore_;
        GraphDocument& graph() { return graph_ != nullptr ? *graph_ : static_cast<GraphDocument&>(document_); }
        const GraphDocument& graph() const { return graph_ != nullptr ? *graph_ : static_cast<const GraphDocument&>(document_); }

        SketchDocument& document_;
        GraphDocument* graph_ = nullptr;
        NodeRef node_;
        std::vector<Entry> entries_;
        std::vector<Row> rows_;   // grows to the most parameters any node has shown; the unused ones are hidden
        std::size_t lastFieldRow_ = static_cast<std::size_t>(-1);
        std::string clipboardText();
        newui::ScrollView* scroll_ = nullptr;
        newui::SubView* viewport_ = nullptr;
        std::optional<jitnodes::GraphSnapshot> scrubBefore_;
    };

}
