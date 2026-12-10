#pragma once

#include "curvy/ui/canvas/dimensionfield.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/document/tracedimensions.h"
#include "curvy/document/tracelayer.h"

#include <newui/controls.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Shows and edits the figures of one trace shape. A click on a shape's outline chooses it and labels its figures (tracedimensions: a rect's
    // width and height, a line's length and angle, an arc's radius, sweep and length, a polyline's piece lengths); a click on empty canvas drops the
    // choice. A double-click on an editable label opens a field over it where a value is typed ("12", "3mm", "30" degrees), Enter applies it as one
    // undo step on the trace layer and Esc leaves it. Lengths and angles are shown and typed in the document's units. Nothing here touches the node
    // graph or the canvas selection.
    // @reflect ignore=true
    // @ui role=tool: the trace dimension tool: paints the chosen shape's figure labels and opens the canvas's DimensionField over the one being typed
    class TraceDimensionTool : public Tool {
    public:
        explicit TraceDimensionTool(ToolContext context) : context_(std::move(context)) {}
        TraceDimensionTool(const TraceDimensionTool&) = delete;
        TraceDimensionTool& operator=(const TraceDimensionTool&) = delete;

        struct Label {
            TraceFigure figure;
            newui::Rect rect;   // in the canvas's own pixels
            std::string text;
        };

        std::string id() const override { return "traceDimension"; }
        std::string title() const override { return "Trace dimension"; }

        void activate() override;
        void cancel() override;
        bool busy() const override { return editing_; }
        bool inputDown(const ToolEvent& event) override;
        bool inputDoubleClick(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;

        // The chosen shape's index in the trace layer; nothing when none is chosen (or it no longer exists).
        std::optional<std::size_t> chosen() const;
        void choose(std::optional<std::size_t> index);

        // The labels as they are drawn now (empty with no chosen shape), measured from the layer on each call.
        const std::vector<Label>& labels() const;
        std::optional<std::size_t> labelAt(const newui::Point& view, bool editableOnly = false) const;

        bool beginEdit(const newui::Point& view);
        bool editing() const { return editing_; }
        // Applies typed text to the label being edited (what Enter does); false when it was refused (the reason goes to the status line).
        bool commitEdit(const std::string& text);
        void cancelEdit();
        // The field's text now, for tests.
        std::string editText() const;

    private:
        std::string textFor(const TraceFigure& figure) const;
        void closeField();

        ToolContext context_;
        std::optional<std::size_t> chosen_;
        mutable std::vector<Label> labels_;
        DimensionField* field_ = nullptr;   // a child of the canvas, made on first use and kept (hidden) for as long as the canvas lives
        std::string editName_;
        bool editing_ = false;
        newui::ScopedConnection fieldCommit_;
        newui::ScopedConnection fieldClosed_;
    };

}
