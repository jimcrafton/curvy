#pragma once

#include <blend2d/blend2d.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // The perspective guides of the trace layer: up to three vanishing points. The first two sit on the horizon (a horizontal line, so they share
    // one y: setting either one's y moves the horizon); the third is the vertical vanishing point and is free. One point is one-point
    // perspective, two is two-point, three is three-point. The rig is a plain value in document points; rays are never stored, they are
    // worked out from a point on demand (rayDirections) for the tools and the snapper.
    // @reflect ignore=true
    class PerspectiveRig {
    public:
        static constexpr std::size_t kMaxPoints = 3;
        static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

        // The fan: from every vanishing point a full line every `step` degrees (0 = no fan), painted faintly across the canvas and snapped to.
        static constexpr double kDefaultStep = 15.0;
        double step() const { return step_; }
        // Not finite or negative gives 0; otherwise clamped to 1..90 degrees.
        void setStep(double degrees);
        // The point of the nearest fan line within `reach` document points of `point`, or false when there is none (no fan, no points).
        bool nearestFanPoint(const BLPoint& point, double reach, BLPoint& out) const;

        // How the fan is shown. Active: the active point's full fan only. Faint: the active fan, the others very faint. Cone: only the rays of the
        // active point that head for `aim` (the setup box). Fade: the active fan, fading away from the pointer. Rays: no fan, one ray per point
        // through the pointer. The style is saved with the layer; the active point is not (it only says which point the guides come from).
        enum class GuideStyle { Active, Faint, Cone, Fade, Rays };
        static constexpr std::size_t kGuideStyleCount = 5;
        static constexpr GuideStyle kDefaultGuideStyle = GuideStyle::Active;
        static std::vector<std::string> guideStyleNames();
        GuideStyle guideStyle() const { return style_; }
        void setGuideStyle(GuideStyle style) { style_ = style; }
        // The point the guides come from, clamped to the points that exist (0 when there are none).
        std::size_t active() const { return points_.empty() ? 0 : (std::min)(active_, points_.size() - 1); }
        void setActive(std::size_t index) { active_ = index; }

        const std::vector<BLPoint>& points() const { return points_; }
        bool empty() const { return points_.empty(); }
        // The horizon exists once there is a vanishing point.
        bool hasHorizon() const { return !points_.empty(); }
        double horizon() const { return points_.empty() ? 0.0 : points_[0].y; }

        // False (and nothing added) when three points exist or the point is not finite.
        bool add(const BLPoint& point);
        // Replaces every point; false (nothing changed) for more than three or a point that is not finite. The first two share the horizon.
        bool setPoints(const std::vector<BLPoint>& points);
        // The first two keep the horizon shared, so their y moves both.
        void set(std::size_t index, const BLPoint& point);
        void remove(std::size_t index);
        void clear() { points_.clear(); }

        // The nearest vanishing point within `tolerance` document points, or kNone.
        std::size_t hitTest(const BLPoint& point, double tolerance) const;
        // Unit vectors from `from` towards each vanishing point (one that coincides with `from` gives none).
        std::vector<BLPoint> rayDirections(const BLPoint& from) const;

        // Strokes the guides in the layer's style, the horizon (across the whole context) and a marker per vanishing point. `selected` (or kNone) is
        // drawn emphasised. `pointer` and `aim` are document points: the pointer feeds the Fade and Rays styles, `aim` the Cone style (a style
        // that needs one it was not given shows its plain fan).
        void paint(BLContext& ctx, const BLPoint& origin, double zoom, std::size_t selected = kNone, const BLPoint* pointer = nullptr,
                   const BLPoint* aim = nullptr) const;

        bool operator==(const PerspectiveRig& other) const;
        bool operator!=(const PerspectiveRig& other) const { return !(*this == other); }

    private:
        void flattenHorizon();
        void paintFan(BLContext& ctx, const BLPoint& from, double alpha, const BLPoint* aim) const;
        void paintFade(BLContext& ctx, const BLPoint& from, const BLPoint& pointer) const;

        std::vector<BLPoint> points_;
        double step_ = kDefaultStep;
        GuideStyle style_ = kDefaultGuideStyle;
        std::size_t active_ = 0;
    };

}
