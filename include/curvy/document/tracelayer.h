#pragma once

#include "curvy/document/perspectiverig.h"
#include "curvy/document/traceimage.h"
#include "curvy/document/tracelook.h"

#include <array>
#include <blend2d/blend2d.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    // A point of a trace shape that other things snap to.
    // @reflect ignore=true
    struct TraceSnapPoint {
        enum class Kind { Corner, Midpoint, Center };
        BLPoint point;
        Kind kind = Kind::Corner;
    };

    // One straight piece of a trace shape's outline.
    // @reflect ignore=true
    struct TraceSegment {
        BLPoint a;
        BLPoint b;
    };

    // One guide shape on the trace layer, in document points. Rect and Line exist so far; the other kinds (polygon, curve) add a Kind and
    // use the same fields. Not a node: the trace layer never goes through the graph.
    // An ellipse is stored as its bounding box, exactly like a rect. A polyline keeps its vertices in `points`.
    // A rect is (x, y) its top left corner and (width, height) its size, both positive. A line is (x, y) its start and (width, height) the
    // vector to its end (either may be negative or zero, not both), so the file entry and translating are the same for every kind.
    // @reflect ignore=true
    struct TraceItem {
        enum class Kind { Rect, Line, Ellipse, PolyLine, Curve, Arc };

        Kind kind = Kind::Rect;
        double x = 0.0;
        double y = 0.0;
        double width = 0.0;
        double height = 0.0;
        // PolyLine and Curve only: the vertices in document points (x, y, width, height then hold their bounding box, so bounds and the other box
        // readers work for every kind) and whether the last vertex joins back to the first.
        std::vector<BLPoint> points;
        bool closed = false;

        static std::string kindName(Kind kind);
        // Rect for an unknown name, with `known` (if given) false.
        static Kind kindFromName(const std::string& name, bool* known = nullptr);

        // A rect between two opposite corners, whichever way round they are given.
        static TraceItem rect(double x1, double y1, double x2, double y2);
        // A line from the first point to the second.
        static TraceItem line(double x1, double y1, double x2, double y2);
        // Straight pieces through the vertices, the last one back to the first when `closed`. Needs 2 (3 when closed) or more.
        static TraceItem polyline(const std::vector<BLPoint>& points, bool closed);
        // A smooth curve through the points (a Catmull-Rom spline as cubic Beziers); two points are a straight piece, so two is legal and more
        // are optional. Closed needs three. Uses the PolyLine fields: `points`, `closed` and the bounding box of the points.
        static TraceItem curve(const std::vector<BLPoint>& points, bool closed);
        // A Curve's cubic pieces (start, two controls, end), one per gap between points (plus the closing one when closed).
        std::vector<std::array<BLPoint, 4>> curvePieces() const;
        // The circular arc that starts at `start`, passes through `via` and ends at `end` (three points on the circle). Stored as those three
        // points, so the file entry and translating are the same as for a polyline. Three points on a line are drawn as that polyline.
        static TraceItem arc(const BLPoint& start, const BLPoint& via, const BLPoint& end);
        // The arc about `centre` from `start` round to the direction of `end` (so it ends on the circle through `start`). Counterclockwise as
        // seen on the page unless `clockwise`. Stored as the equivalent three points.
        static TraceItem arcFromCentre(const BLPoint& centre, const BLPoint& start, const BLPoint& end, bool clockwise);
        // The arc about `centre` that starts at angle `start` (radians, atan2 on the page, y down, so increasing is clockwise) and sweeps by
        // `sweep` (signed radians, 0 < |sweep| < 2 pi). Stored as the equivalent three points.
        static TraceItem arcFromAngles(const BLPoint& centre, double radius, double start, double sweep);
        // An Arc's circle: false (and nothing set) when its three points are on a line.
        bool arcCircle(BLPoint& centre, double& radius) const;
        // An Arc's start angle and signed sweep in radians (see arcFromAngles); false when the points are on a line.
        bool arcAngles(double& start, double& sweep) const;
        // An Arc's outline as points (straight pieces between them), for painting, snapping and the bounding box.
        std::vector<BLPoint> arcPoints() const;
        static constexpr int kArcSteps = 48;
        // The ellipse inscribed in the box between two opposite corners (same fields as a rect: the box).
        static TraceItem ellipse(double x1, double y1, double x2, double y2);
        // An ellipse's outline as straight pieces, for snapping and hit tests.
        static constexpr int kEllipseSegments = 64;

        // True for the kinds that keep their vertices in `points` (PolyLine, Curve and Arc).
        bool hasPoints() const { return kind == Kind::PolyLine || kind == Kind::Curve || kind == Kind::Arc; }
        // Recomputes x, y, width and height from `points` (a PolyLine whose vertices were set directly, as the file reader does).
        void updateBox();

        double endX() const { return x + width; }
        double endY() const { return y + height; }

        // True when every number is finite and the shape has a size (a line a length).
        bool valid() const;
        // How far the point is from the shape's outline (a rect's inside is not on it).
        double distanceTo(const BLPoint& point) const;
        BLBox bounds() const;
        // The outline in document points.
        BLPath path() const;
        // The same shape moved by (dx, dy) points.
        TraceItem translated(double dx, double dy) const;
        // The same shape scaled by (sx, sy) about `pivot`, which stays where it is. Both factors must be positive and finite (else the shape is
        // returned unchanged). An arc keeps its three points, so a different sx and sy bends it into another circle through them.
        TraceItem scaledAbout(const BLPoint& pivot, double sx, double sy) const;
        // The same shape turned by `radians` about `pivot` (positive is clockwise on the page, y down). A rect and an ellipse cannot be stored
        // turned, so they come back as a closed polyline (4 corners) and a closed curve through kRotatedEllipsePoints points of the ellipse;
        // the other kinds keep their kind. 0 returns the shape unchanged.
        TraceItem rotatedAbout(const BLPoint& pivot, double radians) const;
        static constexpr int kRotatedEllipsePoints = 32;
        // What snapping reads: the points of the shape (a rect: 4 corners, 4 edge midpoints, the centre) and its straight outline pieces.
        std::vector<TraceSnapPoint> snapPoints() const;
        std::vector<TraceSegment> segments() const;

        bool operator==(const TraceItem& other) const;
        bool operator!=(const TraceItem& other) const { return !(*this == other); }
    };

    // A scale, then a rotation, then a move, applied to trace shapes together: what a handle drag or a scrub previews and the document commits as one
    // undo step. The identity leaves a shape as it is (apply returns it unchanged, so a rect stays a rect).
    // @reflect ignore=true
    struct TraceTransform {
        BLPoint scalePivot = BLPoint(0.0, 0.0);
        double sx = 1.0;
        double sy = 1.0;
        BLPoint rotatePivot = BLPoint(0.0, 0.0);
        double radians = 0.0;
        BLPoint move = BLPoint(0.0, 0.0);

        bool identity() const { return sx == 1.0 && sy == 1.0 && radians == 0.0 && move.x == 0.0 && move.y == 0.0; }
        bool valid() const;
        TraceItem apply(const TraceItem& item) const;
    };

    // The guide shapes drawn over the artwork: outlines only, one fixed colour and width, never rendered by the graph and never exported.
    // A plain value so the document can snapshot it for undo; SketchDocument owns the one that is saved and wraps every edit in an undo step.
    // @reflect ignore=true
    class TraceLayer {
    public:
        static constexpr std::uint32_t kSheetColor = 0x00FFFFFF;   // 0x00RRGGBB; the sheet's alpha comes from the layer's opacity
        static constexpr double kWidth = 1.0;                 // screen pixels
        static constexpr double kDefaultOpacity = 0.6;
        static constexpr double kMinOpacity = 0.05;

        const std::vector<TraceItem>& items() const { return items_; }
        bool visible() const { return visible_; }
        bool locked() const { return locked_; }
        void setVisible(bool visible) { visible_ = visible; }
        // The perspective guides (vanishing points, horizon, fan) have a switch of their own, kept with the layer. Hidden, the rig is neither
        // painted nor snapped to; its points stay.
        bool guidesVisible() const { return guidesVisible_; }
        void setGuidesVisible(bool visible) { guidesVisible_ = visible; }
        bool guidesShown() const { return visible_ && guidesVisible_; }
        void setLocked(bool locked) { locked_ = locked; }
        // How opaque the layer's sheet is (1 = solid white), so the artwork shows through it like tracing paper. Clamped to kMinOpacity..1.
        double opacity() const { return opacity_; }
        void setOpacity(double opacity);

        std::size_t add(const TraceItem& item);
        void set(std::size_t index, const TraceItem& item);
        void remove(std::size_t index);
        void clear() { items_.clear(); }
        bool empty() const { return items_.empty(); }

        // The topmost item whose outline lies within `tolerance` document points of the point.
        // Returns items().size() for none.
        std::size_t hitTest(const BLPoint& point, double tolerance) const;

        // Washes `area` (the whole canvas) with the sheet: white at the layer's opacity. Nothing when the layer is hidden.
        void paintSheet(BLContext& ctx, const BLRect& area) const;

        // Strokes every item when the layer is visible; the page's top left is at `origin` in the context's pixels, `zoom` pixels per point.
        // `withRig` false leaves the perspective rig to the caller (the Perspective tool paints it with the pointer and the setup box).
        void paint(BLContext& ctx, const BLPoint& origin, double zoom, bool withRig = true) const;

        // Draws one item (also a tool's preview of the one being made).
        static void paintItem(BLContext& ctx, const TraceItem& item, const BLPoint& origin, double zoom);
        // The same in another colour and width (a selected shape).
        static void paintItemAs(BLContext& ctx, const TraceItem& item, const BLPoint& origin, double zoom, const BLRgba32& color, double width);

        // The vanishing points and horizon; painted with the items, snapped to like a guide, and saved with the layer. Edited through
        // SketchDocument (one undo step each), which is why only the const view is public for readers.
        const PerspectiveRig& perspective() const { return rig_; }
        PerspectiveRig& perspective() { return rig_; }

        // The reference pictures, bottom first. They are painted over the sheet and under the outlines, are not snap targets and are never
        // exported. Edited through SketchDocument (one undo step each).
        const std::vector<TraceImage>& images() const { return images_; }
        std::size_t addImage(const TraceImage& image);
        void setImage(std::size_t index, const TraceImage& image);
        void removeImage(std::size_t index);
        void clearImages() { images_.clear(); }
        // The topmost visible picture whose box holds the point; images().size() for none.
        std::size_t imageAt(const BLPoint& point) const;
        // Draws every visible picture when the layer is visible.
        void paintImages(BLContext& ctx, const BLPoint& origin, double zoom) const;

        bool operator==(const TraceLayer& other) const { return items_ == other.items_ && rig_ == other.rig_ && images_ == other.images_; }
        bool operator!=(const TraceLayer& other) const { return !(*this == other); }

    private:
        PerspectiveRig rig_;
        std::vector<TraceItem> items_;
        std::vector<TraceImage> images_;
        bool visible_ = true;
        bool guidesVisible_ = true;
        bool locked_ = false;
        double opacity_ = kDefaultOpacity;
    };

}
