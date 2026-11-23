#pragma once

#include "curvy/curvefit.h"
#include "curvy/noderef.h"
#include "curvy/tool.h"

#include <vector>

namespace curvy {

    // Draws a line by dragging: the samples are kept while the button is down, and on release a few cubic Beziers are fitted to them (see
    // CurveFit) and added to the document as one path with a stroke, in one undo step. A pen's pressure goes in as the width of each anchor
    // (the point attribute `w`, a multiple of the stroke width); a stroke whose pressure hardly changes (a mouse) stays an even line. It goes into the layer (or group) being isolated, else
    // the top layer, which is made when the document has none. Escape drops the stroke.
    // @reflect ignore=true
    class FreehandTool : public Tool {
    public:
        // `brush` makes the Paintbrush: the same stroke, drawn with a calligraphic nib (a `calligraphy` node) and filled instead of stroked.
        explicit FreehandTool(ToolContext context, bool brush = false) : context_(std::move(context)), brush_(brush) {}

        std::string id() const override { return brush_ ? "paintbrush" : "pencil"; }
        std::string title() const override { return brush_ ? "Paintbrush" : "Freehand"; }

        void cancel() override;
        bool busy() const override { return drawing_; }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;

        // 0 follows the hand closely, 100 gives the fewest curves.
        int smoothing() const { return smoothing_; }
        void setSmoothing(int value);
        double strokeWidth() const { return strokeWidth_; }
        void setStrokeWidth(double value);
        // The Paintbrush's nib: long diameter, tilt in degrees, thickness as a percentage of its length.
        bool isBrush() const { return brush_; }
        double nibWidth() const { return nibWidth_; }
        void setNibWidth(double value);
        double nibAngle() const { return nibAngle_; }
        void setNibAngle(double degrees);
        double nibRoundness() const { return nibRoundness_; }
        void setNibRoundness(double percent);

        // The samples of the stroke in progress, in document units.
        const std::vector<BLPoint>& samples() const { return samples_; }
        const std::vector<float>& pressures() const { return pressures_; }
        // The last node of the chain the latest stroke made (invalid before the first).
        const NodeRef& lastPath() const { return lastPath_; }
        // Fits and adds the stroke; false (nothing added) for a click or a stroke shorter than a few pixels.
        bool finish();

    private:
        static std::vector<float> anchorWidths(const std::vector<BLPoint>& points, const std::vector<float>& pressure, const std::vector<CurveFit::Anchor>& anchors);
        NodeRef targetObject();

        ToolContext context_;
        std::vector<BLPoint> samples_;
        std::vector<float> pressures_;   // one per sample, 0.05..1
        bool brush_ = false;
        NodeRef lastPath_;
        bool drawing_ = false;
        double nibWidth_ = 8.0;
        double nibAngle_ = 45.0;
        double nibRoundness_ = 25.0;
        int smoothing_ = 40;
        double strokeWidth_ = 2.0;
    };

}
