#pragma once

#include "curvy/document/noderef.h"
#include "curvy/ui/tools/boxdragtool.h"

#include <jitnodes/geo/shapePaths.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace curvy {

    // What a ShapeTool draws: its tool id and title, the generator type (one of shapeTypes()), the generator's parameters for a dragged box
    // (in the target's content space) and the next-shape settings, the outline those parameters make (for the preview), and its options.
    // @reflect ignore=true
    struct ShapeKind {
        std::string id;
        std::string title;
        std::string type;
        std::function<std::map<std::string, float>(const BLBox& box, const Settings& settings)> params;
        std::function<jitnodes::CubicPath(const std::map<std::string, float>& params)> outline;
        std::function<std::vector<ToolOption>(Settings& settings, const std::function<void()>& save)> options;
    };

    // The rectangle (x y width height of the box, Settings::cornerRadius as its radius; option "Corner radius") and the ellipse in the box
    // (cx cy rx ry; no options).
    ShapeKind rectangleShape();
    ShapeKind ellipseShape();

    // Draws a live shape (a generator, SketchDocument::addShape) with BoxDragTool's drag: Shift square / circle, Alt from the centre, both
    // corners snap, Ctrl turns snapping off, Escape drops it. It goes where SketchDocument::drawingTarget says, with Settings::nextShapeLook,
    // as one undo step "Add <title>" (a layer made for it is part of that step), named "<Title>1", "<Title>2" ... It is selected and the tool
    // stays current. While dragging, the shape is drawn in the overlay with that look (no document change) and, with Settings::showDimensions
    // on (view.toggleDimensions), W × H shows beside the pointer.
    // @reflect ignore=true
    class ShapeTool : public BoxDragTool {
    public:
        ShapeTool(ToolContext context, ShapeKind kind) : BoxDragTool(std::move(context)), kind_(std::move(kind)) {}

        std::string id() const override { return kind_.id; }
        std::string title() const override { return kind_.title; }
        std::vector<ToolOption> options() override;
        void paintOverlay(BLContext& ctx) const override;

        const ShapeKind& kind() const { return kind_; }
        // The readout while dragging: the box's width and height in the document, in its units ("120 pt × 80 pt"); empty otherwise.
        std::string readout() const;
        // The shape the last drag added (invalid before the first).
        const NodeRef& lastShape() const { return lastShape_; }

    protected:
        // The target's content space: a box drawn into a rotated or skewed layer or group is a box of that layer's own axes, so the preview
        // (and the shape) is that box as the layer turns it, which the pointer's corners lie on.
        jitnodes::Matrix2D boxSpace() override;
        void finishBox(const BLBox& box) override;
        void paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const override;

    private:
        ShapeKind kind_;
        NodeRef lastShape_;
    };

}
