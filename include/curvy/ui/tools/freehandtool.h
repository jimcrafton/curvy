#pragma once

#include "curvy/base/curvefit.h"
#include "curvy/document/noderef.h"
#include "curvy/document/strokesession.h"
#include "curvy/ui/tools/tool.h"

#include <memory>
#include <vector>

namespace curvy {

    // Draws a line by dragging: the samples are kept while the button is down, and on release a few cubic Beziers are fitted to them (see
    // CurveFit) and added to the document as one path with a stroke, in one undo step. A pen's pressure goes in as the width of each anchor
    // (the point attribute `w`, a multiple of the stroke width); a stroke whose pressure hardly changes (a mouse) stays an even line. It goes into the layer (or group) being isolated, else
    // the top layer, which is made when the document has none. Escape drops the stroke.
    // @reflect ignore=true
    class FreehandTool : public Tool {
    public:
        // Pencil: the plain line. Paintbrush: the same stroke drawn with a calligraphic nib (a `calligraphy` node) and filled instead of
        // stroked. Scatter: copies of a small shape (ScatterShapes) stand along the stroke (a `strokeScatter` node), filled.
        enum class Mode { Pencil, Paintbrush, Scatter };

        explicit FreehandTool(ToolContext context, Mode mode = Mode::Pencil);

        std::string id() const override { return mode_ == Mode::Paintbrush ? "paintbrush" : (mode_ == Mode::Scatter ? "scatter" : "pencil"); }
        std::string title() const override { return mode_ == Mode::Paintbrush ? "Paintbrush" : (mode_ == Mode::Scatter ? "Scatter Brush" : "Freehand"); }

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
        bool isBrush() const { return mode_ == Mode::Paintbrush; }
        Mode mode() const { return mode_; }
        // The Scatter brush: the shape (an index into ScatterShapes), the artwork's size (1 = its own size), the distance between copies in
        // percent of its width, how far a copy strays across the stroke in percent of its height, the size variation in percent, the random
        // turn in degrees either way, and whether the copies turn with the stroke.
        std::size_t scatterShape() const { return scatterShape_; }
        void setScatterShape(std::size_t index);
        double scatterSize() const { return scatterSize_; }
        void setScatterSize(double value);
        double scatterSpacing() const { return scatterSpacing_; }
        void setScatterSpacing(double percent);
        double scatterStray() const { return scatterStray_; }
        void setScatterStray(double percent);
        double scatterSizeVariation() const { return scatterSizeVariation_; }
        void setScatterSizeVariation(double percent);
        double scatterRotation() const { return scatterRotation_; }
        void setScatterRotation(double degrees);
        bool scatterFollowPath() const { return scatterFollowPath_; }
        void setScatterFollowPath(bool follow) { scatterFollowPath_ = follow; }
        double nibWidth() const { return nibWidth_; }
        void setNibWidth(double value);
        double nibAngle() const { return nibAngle_; }
        void setNibAngle(double degrees);
        double nibRoundness() const { return nibRoundness_; }
        void setNibRoundness(double percent);

        // The input asset (a node type of UserAssetLibrary) every stroke goes through; empty: none, and the stroke is fitted with curves as
        // before. With one, the raw samples (with time, pressure, tilt and motion attributes) are processed by the asset and the result is shown
        // while the pen moves.
        const std::string& inputAsset() const { return inputAsset_; }
        void setInputAsset(const std::string& name) { inputAsset_ = name; }
        // The live preview of the stroke in progress (null without an input asset).
        const StrokeSession* session() const { return session_.get(); }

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
        SketchDocument::PathLook currentLook(bool pressureWidths) const;
        std::vector<ToolOption> modeOptions();
        std::string& savedInputAsset() const;   // the setting of this tool's mode
        bool finishSession(const ToolEvent& event);

        ToolContext context_;
        std::vector<BLPoint> samples_;
        std::vector<float> pressures_;   // one per sample, 0.05..1
        std::string inputAsset_;
        std::unique_ptr<StrokeSession> session_;
        Mode mode_ = Mode::Pencil;
        std::size_t scatterShape_ = 0;
        double scatterSize_ = 1.0;
        double scatterSpacing_ = 170.0;
        double scatterStray_ = 25.0;
        double scatterSizeVariation_ = 40.0;
        double scatterRotation_ = 0.0;
        bool scatterFollowPath_ = true;
        NodeRef lastPath_;
        bool drawing_ = false;
        double nibWidth_ = 8.0;
        double nibAngle_ = 45.0;
        double nibRoundness_ = 25.0;
        int smoothing_ = 40;
        double strokeWidth_ = 2.0;
    };

}
