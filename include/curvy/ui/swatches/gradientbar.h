#pragma once

#include "curvy/document/gradient.h"

#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <optional>

namespace curvy {

    // The stop bar of a gradient: the colours from left to right with a marker per stop below, in the stop's colour, the selected one
    // outlined. A click on a marker selects it and a drag moves it, past its neighbours too; a click on the bar adds a stop coloured as the
    // gradient is there; dragging a stop well off the bar, or Delete, removes it (two always stay). A user's gesture is announced as
    // onDragStarted, onChanged (as often as the stops change) and onDragFinished, so the owner can make it one undo step.
    // The points of a point gradient have no place along it: each is a field of its own, side by side, only chosen and deleted here.
    // @reflect ignore=true
    class GradientBar : public newui::SubView {
    public:
        static constexpr float kMarkerSize = 10.0f;
        static constexpr float kDropDistance = 24.0f;   // above or below the view

        GradientBar();

        const Gradient::Stops& stops() const { return stops_; }
        // What it shows, without an event. Ignored while a stop is dragged, as the owner then follows the bar.
        void setStops(const Gradient::Stops& stops, Gradient::Blend blend, bool points);
        bool points() const { return points_; }
        std::size_t selected() const { return selected_; }
        void select(std::size_t index);
        // False when only two are left.
        bool removeSelected();
        bool dragging() const { return dragged_.has_value(); }

        // The middle of a stop's marker, and the place of an offset on the bar, in the view.
        newui::Point markerPosition(std::size_t index) const;
        newui::Point barPosition(double offset) const;

        newui::Delegate<GradientBar> onDragStarted;
        newui::Delegate<GradientBar> onChanged;
        newui::Delegate<GradientBar> onDragFinished;
        newui::Delegate<GradientBar> onStopSelected;

        void paint(BLContext& ctx) override;

    private:
        struct Metrics {
            double barLeft, barTop, barWidth, barHeight, markerTop;
        };
        Metrics metrics() const;
        std::optional<std::size_t> markerAt(const newui::Point& pt) const;
        double offsetAt(const newui::Point& pt) const;
        void startDrag(std::size_t index);

        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseMove(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseUp(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);

        Gradient::Stops stops_;
        Gradient::Blend blend_ = Gradient::Blend::Srgb;
        bool points_ = false;
        std::size_t selected_ = 0;
        std::optional<GradientStop> dragged_;
        Gradient::Stops others_;   // while one is dragged
    };

}
