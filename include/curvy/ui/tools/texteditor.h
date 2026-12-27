#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/textcaret.h"
#include "curvy/ui/tools/textguides.h"
#include "curvy/ui/tools/tool.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>
#include <newui/component.h>
#include <newui/text.h>
#include <newui/texthistory.h>
#include <newui/textinputclient.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The text being edited on the canvas (docs/text-plan.md, TX-12): what it says, the caret and the selection, the keys, the clipboard, the
    // input methods (newui::TextInputClient) and the caret's drawing. Every change goes into the Text node at once, without an undo step;
    // finish() records one step for the whole session, and Ctrl+Z before that undoes within it. Places come from the layout the node draws
    // with (TextCarets), so the caret is where the glyphs are. Offsets count UTF-16 units, as newui's do. Owned by the CanvasInputController.
    // @ui role=tool: a part of TextTool that edits the text and draws the caret over the canvas
    // @reflect ignore=true
    class TextEditor : public newui::Component, public newui::TextInputClient {
    public:
        explicit TextEditor(ToolContext context);

        // Starts editing a text. `made` says it was just added, by the undo steps since depth `mark`: they and the session become the one step
        // "Add Text", and it goes again when it is left empty. False, with a word in the status bar, when the text cannot be edited.
        bool begin(const NodeRef& text, bool made = false, std::size_t mark = 0);
        // Ends the session with what it says now. A text left empty is deleted.
        void finish();
        // Ends it without touching the document.
        void drop();
        bool active() const { return active_; }
        const NodeRef& text() const { return text_; }

        // The caret goes to a document point; `extend` selects up to it.
        void pressAt(const BLPoint& document, bool extend);
        void selectWordAt(const BLPoint& document);
        void selectAll();

        bool keyDown(const ToolKeyEvent& event);
        void typed(char32_t character);
        void insert(const std::u16string& text);
        void undo();
        void redo();
        // Alt+Left and Alt+Right (Ctrl: five times as far): the gap at the caret, or every gap in the selection, wider by this many
        // thousandths of the size.
        void kern(double amount);
        // The selected text; empty when nothing is selected.
        std::u16string selected() const;

        // The window lost the keyboard, or has it again: the caret goes, the session stays.
        void setCaretShown(bool shown);
        void paint(BLContext& ctx) const;

        std::size_t caret() const { return caret_; }
        std::size_t anchor() const { return anchor_; }
        const std::u16string& content() const { return model_->text(); }

        // newui::TextInputClient
        std::size_t inputLength() const override { return model_->length(); }
        std::u16string inputText(const newui::text::TextRange& range) const override { return model_->storage().substring(range); }
        newui::text::TextRange inputSelection() const override;
        bool caretAtSelectionStart() const override { return caret_ < anchor_; }
        void selectInput(const newui::text::TextRange& range) override;
        void replaceInput(const newui::text::TextRange& range, const std::u16string& text) override;
        void beginComposition() override;
        void endComposition() override;
        void markComposition(const newui::text::TextRange& composed, const newui::text::TextRange& clause) override;
        newui::Rect caretScreenBounds(std::size_t offset) const override;
        bool isInputMultiline() const override { return true; }

    protected:
        void beforeDestruction() override;

    private:
        bool alive() const;
        TextLayout layout() const;
        // Between UTF-16 offsets and the layout's characters.
        std::size_t characterOf(std::size_t offset) const;
        std::size_t offsetOf(std::size_t character) const;
        std::size_t offsetAt(const BLPoint& document) const;
        std::size_t nextWord(std::size_t offset) const;
        std::size_t previousWord(std::size_t offset) const;
        std::size_t backspaceStart(std::size_t offset) const;
        void moveTo(std::size_t offset, bool extend);
        void moveLines(int lines, bool extend);
        // Changes the model and the Text node, whose kerning goes along.
        void replace(std::size_t from, std::size_t to, const std::u16string& text);
        void replaceSelection(const std::u16string& text);
        void step(bool forward);
        void setKerning(const KerningOverrides& kerning);
        // The model's text and the kerning go into the Text node as they are.
        void write();
        void redraw();

        ToolContext context_;
        bool canvasThere_ = true;
        NodeRef text_;
        std::uint32_t uid_ = 0;   // of text_: another document may have a node at the same place
        bool active_ = false;
        bool made_ = false;
        std::size_t mark_ = 0;    // the undo depth the session's step starts from
        std::size_t depth_ = 0;   // and what it was when the session began
        std::optional<jitnodes::GraphSnapshot> before_;
        newui::text::HistoryTextModel* model_;   // owned by this
        KerningOverrides kerning_;
        std::map<std::u16string, KerningOverrides> kerningOf_;   // of the states undo may come back to; empty for a text without overrides
        // Kerning by keys, undone in turn with the model's steps: `depth` is how many of those there were.
        struct KerningStep {
            KerningOverrides before;
            KerningOverrides after;
            std::size_t depth = 0;
        };
        std::vector<KerningStep> kerned_;
        std::vector<KerningStep> unkerned_;
        GapFlash flash_;
        std::size_t caret_ = 0;
        std::size_t anchor_ = 0;
        std::optional<double> column_;   // where Up and Down keep to, in the layout
        newui::text::TextRange composed_{0, 0};
        newui::text::TextRange clause_{0, 0};
        newui::text::Caret blink_;
    };

}
