#pragma once

#include "curvy/document/noderef.h"
#include "curvy/ui/tools/boxdragtool.h"

#include <jitnodes/geo/shapePaths.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace curvy {

    // What a ShapeTool draws: its tool id and title, the generator type (one of shapeTypes()), how it is dragged, the generator's parameters
    // for a drag (in the target's content space) and the next-shape settings, the outline those parameters make (for the preview), and its
    // options. `count` (sides, points), when set, is the setting Up / Down change while dragging (3 to 64); `countLabel` names it in the
    // readout ("points"), empty to leave it out. `strokeOnly` draws it with the next shape's stroke and no fill (a line).
    // @reflect ignore=true
    struct ShapeKind {
        std::string id;
        std::string title;
        std::string type;
        DragGesture gesture = DragGesture::box;
        std::function<std::map<std::string, float>(const DragSpan& span, const Settings& settings)> params;
        std::function<jitnodes::CubicPath(const std::map<std::string, float>& params)> outline;
        std::function<std::vector<ToolOption>(Settings& settings, const std::function<void()>& save)> options;
        std::function<int&(Settings& settings)> count;
        std::string countLabel;
        bool strokeOnly = false;
    };

    // The rectangle (x y width height of the box, Settings::cornerRadius as its radius; option "Corner radius") and the ellipse in the box
    // (cx cy rx ry; no options).
    ShapeKind rectangleShape();
    ShapeKind ellipseShape();
    // TC-15. The polygon and the star are dragged from their centre: the drag's length is the radius (the star's outer; its inner is
    // Settings::starInner % of it) and its direction the first corner's (Shift: straight up). Sides / points and corner radius come from the
    // settings (options "Sides", "Corner radius"; "Points", "Inner %", "Corner radius"). The line runs from the press to the pointer
    // (x1 y1 x2 y2; Shift on 45-degree steps), stroke only.
    ShapeKind polygonShape();
    ShapeKind starShape();
    ShapeKind lineShape();

    // Labels a new shape named "<title>3" as "<title> 3".
    void labelNewShape(SketchDocument& document, const NodeRef& shape, const std::string& title);

    // Draws a live shape (a generator, SketchDocument::addShape) with BoxDragTool's drag, as its ShapeKind says: Ctrl turns snapping off,
    // Escape drops it, and while dragging Up / Down change the kind's count (kept in the settings for the next shape). It goes where
    // SketchDocument::drawingTarget says, with Settings::nextShapeLook (a stroke-only kind: the next stroke, else the next fill's colour,
    // as its stroke), as one undo step "Add <title>" (a layer made for it is part of that step), named "<Title>1", "<Title>2" ... It is
    // selected and the tool stays current. While dragging, the shape is drawn in the overlay with that look (no document change) and, with
    // Settings::showDimensions on (view.toggleDimensions), the readout shows beside the pointer.
    // @reflect ignore=true
    class ShapeTool : public BoxDragTool {
    public:
        ShapeTool(ToolContext context, ShapeKind kind) : BoxDragTool(std::move(context), kind.gesture), kind_(std::move(kind)) {}

        std::string id() const override { return kind_.id; }
        std::string title() const override { return kind_.title; }
        std::vector<ToolOption> options() override;
        bool keyDown(const ToolKeyEvent& event) override;
        bool claimsKey(const ToolKeyEvent& event) const override;
        void paintOverlay(BLContext& ctx) const override;

        const ShapeKind& kind() const { return kind_; }
        // The readout while dragging, in the document's units: a box's width and height ("120 pt × 80 pt"), a centre drag's radius and the
        // first corner's angle ("50 pt, 30°", then "7 points" for a kind with a countLabel), a segment's length and angle; empty otherwise.
        // Angles are in degrees anticlockwise from the right, as the document shows them.
        std::string readout() const;
        // The shape the last drag added (invalid before the first).
        const NodeRef& lastShape() const { return lastShape_; }

    protected:
        // The target's content space: a box drawn into a rotated or skewed layer or group is a box of that layer's own axes, so the preview
        // (and the shape) is that box as the layer turns it, which the pointer's corners lie on.
        jitnodes::Matrix2D boxSpace() override;
        void finishDrag(const DragSpan& span) override;
        void paintDrag(BLContext& ctx, const DragSpan& span, const BLPoint& origin, double zoom) const override;

    private:
        SketchDocument::PathLook look() const;

        ShapeKind kind_;
        NodeRef lastShape_;
    };

}
