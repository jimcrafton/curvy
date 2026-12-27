#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/tools/boxdragtool.h"
#include "curvy/ui/tools/texteditor.h"

#include <optional>
#include <string>

namespace curvy {

    // The Text tool (docs/text-plan.md, TX-12). A click on empty canvas starts point text there, a drag an area text in the box, and a click on
    // a text edits it (TextEditor); the badge beside the pointer and the hint bar say which. While a text is edited a press in it places the
    // caret and a drag selects; Escape, Ctrl+Enter or a press elsewhere ends it. A new text is filled with the next fill (Settings),
    // or with the next stroke's colour when there is no fill, and goes where a drawn shape would.
    // @ui role=tool: draws the box being dragged and its badge over the canvas
    // @reflect ignore=true
    class TextTool : public BoxDragTool {
    public:
        // `editor` is owned by the CanvasInputController and outlives the tool's use.
        TextTool(ToolContext context, TextEditor& editor) : BoxDragTool(std::move(context)), editor_(editor) {}

        std::string id() const override { return "text"; }
        std::string title() const override { return "Text"; }

        // Edits a text, the caret at a document point or at its end; once done the tool `returnTo` is current again ("": this one stays).
        bool edit(const NodeRef& text, const std::optional<BLPoint>& at = std::nullopt, const std::string& returnTo = std::string());
        // Ends the editing with the text as it is, selecting it.
        void finishEditing();
        // Ends it without touching the document, which is another one now.
        void dropEditing();
        TextEditor& editor() { return editor_; }
        // What a click at the pointer would do: "click to type", "text on path", "edit text", "edit path text", or nothing while a text is edited.
        const std::string& badge() const { return badge_; }

        void activate() override;
        void cancel() override;
        bool busy() const override { return BoxDragTool::busy() || editor_.active(); }
        bool inputDown(const ToolEvent& event) override;
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::optional<newui::CursorKind> cursorAt(const ToolEvent& event) const override;

        bool editingText() const override { return editor_.active(); }
        void characterTyped(char32_t character) override { editor_.typed(character); }
        void stepText(bool forward) override;
        void focusLost(bool windowOnly) override;
        void focusGained() override { editor_.setCaretShown(true); }

    protected:
        jitnodes::Matrix2D boxSpace() override;
        void finishClick(const BLPoint& at) override;
        void finishBox(const BLBox& box) override;
        void paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const override;

    private:
        // The text under a document point, with a few pixels of reach.
        NodeRef textUnder(const BLPoint& at) const;
        // The shape whose outline is under a document point: what a new text would follow.
        NodeRef curveUnder(const BLPoint& at) const;
        // A new text on `path`, or at (x, y) of where drawing goes, in a box or not, and its editing.
        void create(double x, double y, const std::optional<BLSize>& box, const std::optional<SketchDocument::TextOnPath>& path = std::nullopt);
        void setBadge(const std::string& badge);

        TextEditor& editor_;
        std::string returnTo_;
        std::string badge_;
        BLPoint pressAt_;          // where the pointer went down, not snapped
        NodeRef curve_;            // under the pointer, drawn in amber
        bool selecting_ = false;   // a press in the text, not let go yet
    };

    // The red + at the lower right corner of an area text's box that says not all of it fits; nothing for another text.
    void paintTextOverflow(BLContext& ctx, const ToolContext& context, const NodeRef& text);

}
