#pragma once

#include "curvy/document/gradientedit.h"
#include "curvy/ui/tools/tool.h"

#include <jitnodes/geo/geometry.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // PN-12, the Gradient tool: the axis of the selected shapes' gradient on the canvas (GradientFocusModel says whether the fill's or the
    // stroke's). A click on a shape selects it; a drag on one draws a new axis, which makes a solid paint a gradient first. The ends, a radial
    // one's size across (a third handle) and the stops, beside the line in their own colour, are dragged; Shift keeps the axis to 45 degrees,
    // Alt-drag copies a stop, a stop dragged off the line or Delete goes, a click on the line adds one, a double-click asks for its colour.
    // @reflect ignore=true
    class GradientTool : public Tool {
    public:
        static constexpr double kMarkerOffset = 13.0;   // of a stop from the line, in pixels
        static constexpr double kDropPixels = 32.0;     // from the line, where a dragged stop goes

        GradientTool(ToolContext context, GradientFocusModel& focus) : context_(std::move(context)), focus_(focus), edit_(context_.document) {}

        std::string id() const override { return "gradient"; }
        std::string title() const override { return "Gradient"; }
        void cancel() override;
        bool busy() const override { return drag_ != Drag::None; }
        bool inputDown(const ToolEvent& event) override;
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::optional<newui::CursorKind> cursorAt(const ToolEvent& event) const override;
        std::vector<ToolOption> options() override;

        // The handles in view pixels, as they are drawn; nothing when the first selected shape has no gradient with an axis.
        // @reflect ignore=true
        struct Handles {
            BLPoint start, end;
            std::optional<BLPoint> aspect;
            std::vector<BLPoint> stops;
            Gradient gradient;
        };
        std::optional<Handles> handles() const;
        // The selected shapes, the first one leading.
        std::vector<NodeRef> shapes() const;

    private:
        enum class Drag { None, Pressed, NewAxis, Start, End, Aspect, Stop };
        // @reflect ignore=true
        struct Part {
            Drag drag = Drag::None;
            std::size_t stop = 0;
            bool line = false;   // on the axis, at no handle
        };

        bool canvasShown() const;
        Part partAt(const Handles& handles, const newui::Point& view) const;
        static double offsetAt(const Handles& handles, const newui::Point& view);
        static double distanceTo(const Handles& handles, const newui::Point& view);
        bool startEdit();
        BLPoint axisPoint(const ToolEvent& event, const BLPoint& from) const;
        void moveStop(const ToolEvent& event);
        void removeStop();

        ToolContext context_;
        GradientFocusModel& focus_;
        GradientEdit edit_;
        Drag drag_ = Drag::None;
        newui::Point pressedAt_;
        BLPoint from_;                // the axis while an end is dragged, in document units
        BLPoint to_;
        bool travelled_ = false;
        bool pressChose_ = false;     // the press selected the shape, so the release leaves the selection
        std::optional<GradientStop> moved_;
        Gradient::Stops others_;
        std::optional<Handles> line_;   // as they were when a stop's drag began

        mutable std::shared_ptr<const jitnodes::Geometry> seen_;
        mutable NodeRef seenShape_;
        mutable SketchDocument::LookKind seenPart_ = SketchDocument::LookKind::Fill;
        mutable std::optional<GradientEdit::Placed> placed_;
    };

}
