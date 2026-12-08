#pragma once

#include <jitnodes/graph/ramp.h>

#include <newui/models.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The editable state of one ramp (jitnodes Ramp): its points kept sorted by position, and which one is selected. The ramp editor's curve
    // view, its card and scripts all edit through it, so the rules live in one place: a point cannot pass its neighbours (two can share a
    // position when asked, which makes a step), the last two points cannot be removed, and a text that is not a ramp is refused with the parser's
    // message and changes nothing. It knows nothing of nodes or documents; its text() is what a ramp parameter stores.
    // Every change (the selection included) fires onChanged once. Not copyable: assigning would drop the subscribers; use load().
    // @reflect ignore=true
    class RampModel : public newui::Model {
    public:
        // A straight line from (0, 0) to (1, 1).
        RampModel();
        explicit RampModel(const jitnodes::Ramp& ramp);
        RampModel(const RampModel&) = delete;
        RampModel& operator=(const RampModel&) = delete;

        // Parses `text`; an invalid text gives a default ramp and the reason in `error`.
        static RampModel fromText(const std::string& text, std::string* error = nullptr);

        // Replaces everything with the ramp of `text`, or the default ramp when it is not one (the reason in `error`); selects the first point.
        void load(const std::string& text, std::string* error = nullptr);

        const std::vector<jitnodes::RampPoint>& points() const { return points_; }
        std::size_t size() const override { return points_.size(); }
        bool empty() const override { return false; }
        std::string text() const;
        jitnodes::Ramp ramp() const;
        float eval(float position) const;

        // Replaces everything with the ramp of `text`; "" or the reason (nothing changes then). The selection stays on the same index when it still
        // exists, else on the last point.
        std::string setText(const std::string& text);

        std::size_t selected() const { return selected_; }
        void select(std::size_t index);

        // Every edit returns the index the point has afterwards. Positions never leave the neighbours: with `share` false a point stays at
        // least kMinGap from each neighbour, with it true it may sit exactly on one (a step). The edited point becomes the selected one.
        std::size_t movePoint(std::size_t index, float position, float value, bool share = false);
        std::size_t setPosition(std::size_t index, float position, bool share = false);
        std::size_t setValue(std::size_t index, float value);
        void setInterp(std::size_t index, jitnodes::RampInterp interp);
        // A point on the curve at `position` (which becomes the selected one); the new point leaves with the interpolation of the point before it.
        std::size_t addPoint(float position);
        // False (nothing changes) for an unknown index or when only two points are left. The selection moves to the nearest remaining point.
        bool removePoint(std::size_t index);

        // The point under (position, value), within the tolerances (in position and value units), nearest first by the tolerance-scaled distance.
        std::optional<std::size_t> hit(float position, float value, float positionTolerance, float valueTolerance) const;

        // Named starting curves.
        static std::vector<std::string> presetNames();
        // False for an unknown name. The selection goes to the first point.
        bool applyPreset(const std::string& name);

        static constexpr float kMinGap = 0.001f;

    private:
        void changed();

        std::vector<jitnodes::RampPoint> points_;
        std::size_t selected_ = 0;
    };

}
