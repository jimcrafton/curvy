#pragma once

#include "curvy/ui/tools/tool.h"
#include "curvy/document/traceimage.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Chooses and edits the reference pictures of the trace layer. A click on a picture chooses it (the inside counts), a drag moves it, a drag from
    // a corner handle of the chosen picture resizes it in proportion about the opposite corner, Delete or Backspace removes it, Escape drops a drag or
    // the choice. The options card (it stays open while the tool is current) types the chosen picture's width and height, with a lock that keeps
    // the proportions, and sets its opacity. A change is one undo step through SketchDocument::setTraceImage when the
    // button is released; nothing here touches the node graph or the canvas selection.
    // @reflect ignore=true
    class TraceImageTool : public Tool {
    public:
        explicit TraceImageTool(ToolContext context) : context_(std::move(context)) {}

        std::string id() const override { return "traceImage"; }
        std::string title() const override { return "Trace image"; }

        void activate() override;
        void cancel() override;
        bool busy() const override { return mode_ != Mode::Idle; }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Applies to the chosen picture"; }
        bool optionsStayOpen() const override { return true; }

        // The chosen picture's index; nothing when none is chosen (or it no longer exists).
        std::optional<std::size_t> chosen() const;
        void choose(std::optional<std::size_t> index);

        // The corner handle of the chosen picture under a point of the canvas, if any.
        std::optional<TraceImage::Corner> cornerAt(const newui::Point& view) const;

    private:
        enum class Mode { Idle, Moving, Resizing };

        // The chosen picture as it is now, with a drag in progress applied.
        std::optional<TraceImage> shown() const;

        ToolContext context_;
        std::optional<std::size_t> chosen_;
        Mode mode_ = Mode::Idle;
        TraceImage::Corner corner_ = TraceImage::Corner::TopLeft;
        BLPoint pressed_;
        BLPoint pointer_;
        bool lockProportions_ = true;
    };

}
