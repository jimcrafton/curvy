#pragma once

#include "curvy/document/pathediting.h"

#include <blend2d/blend2d.h>

#include <string>
#include <vector>

namespace curvy {

    // One measurement of the selected points of a path, as the document shows them (its transforms are in it).
    // @reflect ignore=true
    struct PointDimension {
        enum class Kind { SegmentLength, HandleAngle, HandleLength };

        Kind kind = Kind::SegmentLength;
        NodeRef node;               // PathShape::node
        PathPoints::Place place;    // the contour and the segment, or the anchor of the handle
        bool out = false;           // the out handle
        double value = 0.0;         // points along the curve, or degrees: 0 to the right, 90 up, -180 to 180
        BLPoint anchor;             // where the label sits: the middle of the segment, or the end of the handle
    };

    // What the selected points measure and how a measurement is changed (docs/pen-plan.md, PI-28). A segment is measured when both its
    // anchors are selected; the handles when one or two anchors are. The session is DimensionEditor's: begin(), preview() without an undo
    // step, commit() for the one step, cancel(); apply() is the three in a row. The edits are PathEditSession's, so a live shape stays live.
    // A length moves the segment's second anchor, with its handles, along the line between the two; an angle turns a handle about its anchor and
    // a handle's length keeps its direction, by the rules of the anchor's type.
    // @reflect ignore=true
    class PointDimensions {
    public:
        PointDimensions(SketchDocument& document, SelectionModel& selection) : document_(document), selection_(selection), session_(document) {}

        static constexpr std::size_t kHandleAnchors = 2;

        void setAnimating(bool animating) { session_.setAnimating(animating); }
        std::vector<PointDimension> compute();

        bool editing() const { return session_.active(); }
        // False, with the reason in message(), when the points cannot be moved.
        bool begin(const PointDimension& item);
        bool preview(double value);
        bool commit();
        void cancel();
        bool apply(const PointDimension& item, double value);
        const std::string& message() const { return message_; }

        // The length of a curve through its four points.
        static double lengthOf(const BLPoint curve[4]);

    private:
        SketchDocument& document_;
        SelectionModel& selection_;
        PathEditSession session_;
        PointDimension item_;
        std::vector<PointSelection> before_;   // the points selected before the session made a path of a stroke
        std::string message_;
    };

}
