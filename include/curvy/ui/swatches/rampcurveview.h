#pragma once

#include "curvy/ui/swatches/rampmodel.h"

#include <newui/delegate.h>
#include <newui/subview.h>

#include <optional>
#include <vector>

namespace curvy {

    // Draws a ramp curve with a grid, the straight line y = x for reference, the curve and (when asked) its points; the selected one is amber. The
    // positions and values it shows run from 0 to 1, wider when a point lies outside, and stay fixed while a point is being dragged.
    namespace ramppainter {

        // @reflect ignore=true
        struct Frame {
            double left, top, width, height;       // the plot area in view coordinates
            double positionLow, positionHigh;      // what the left and right edges mean
            double valueLow, valueHigh;            // bottom and top
            double x(double position) const { return left + (position - positionLow) / (positionHigh - positionLow) * width; }
            double y(double value) const { return top + height - (value - valueLow) / (valueHigh - valueLow) * height; }
            double position(double px) const { return positionLow + (px - left) / width * (positionHigh - positionLow); }
            double value(double py) const { return valueLow + (top + height - py) / height * (valueHigh - valueLow); }
        };

        // The extents that show the whole ramp: 0..1 on both axes, widened to hold every point.
        Frame frameFor(const RampModel& model, double left, double top, double width, double height);
        void paint(BLContext& ctx, const RampModel& model, const Frame& frame, bool showPoints, bool showGrid, double pointRadius);
        // Faint marks for live data: a dot on the curve for each input position and a vertical line at the last one.
        void paintGhost(BLContext& ctx, const RampModel& model, const Frame& frame, const std::vector<double>& positions);

    }

    // The small picture of a ramp the Node panel's ramp row shows (it owns the ramp it shows); a click on it asks for the editor.
    // @reflect ignore=true
    class RampThumbView : public newui::SubView {
    public:
        RampThumbView();
        RampModel& model() { return *model_; }
        const RampModel& model() const { return *model_; }
        void paint(BLContext& ctx) override;
        newui::Delegate<RampThumbView> onClicked;

    private:
        RampModel* model_ = nullptr;   // owned by this view, made in the constructor
    };

    // The editable curve of the ramp editor: drag a point to move it (it stays between its neighbours; Shift lets it sit on one, which makes a
    // step), press on empty curve to add a point there and drag it, right-click a point to remove it. Every edit goes through the model, and
    // the view repaints on the model's onChanged. It announces a user's gesture as onDragStarted, onChanged (as often as it moves) and
    // onDragFinished, so the owner can apply it live and make the whole gesture one undo step.
    // @reflect ignore=true
    class RampCurveView : public newui::SubView {
    public:
        static constexpr double kPointRadius = 5.0;
        static constexpr double kGrabRadius = 9.0;

        explicit RampCurveView(RampModel& model);

        RampModel& model() const { return model_; }
        bool isDragging() const { return drag_.has_value(); }

        // The positions (in the ramp's own 0..1 domain) of the data the ramp is working on; empty draws nothing.
        void setGhost(std::vector<double> positions);
        const std::vector<double>& ghost() const { return ghost_; }

        // The view position of a point, and the point under a view position (what a press would grab), for tests.
        newui::Point pointPosition(std::size_t index) const;
        std::optional<std::size_t> pointAt(const newui::Point& pt) const;

        newui::Delegate<RampCurveView> onDragStarted;
        newui::Delegate<RampCurveView> onChanged;
        newui::Delegate<RampCurveView> onDragFinished;

        void paint(BLContext& ctx) override;

    private:
        ramppainter::Frame frame() const;
        void moveTo(const newui::Point& pt, bool share);
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseMove(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseUp(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);

        RampModel& model_;
        std::optional<ramppainter::Frame> drag_;   // the extents the drag started with
        std::vector<double> ghost_;
    };

}
