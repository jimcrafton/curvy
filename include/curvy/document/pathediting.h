#pragma once

// Direct Select's work on the document (docs/pen-plan.md, PI-24): the shapes whose points can be seen, what is under the pointer, and edits of
// stored paths. The tool, the scripts and the tests share it; none of it knows a view.

#include "curvy/document/noderef.h"
#include "curvy/document/pathpoints.h"
#include "curvy/document/selectionmodel.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    class SketchDocument;

    // A shape as its points are shown and edited.
    // @reflect ignore=true
    struct PathShape {
        NodeRef node;                   // what its chain starts with: a path's geometry node, or a live shape's generator
        NodeRef item;                   // the shape object (SketchDocument::itemOf)
        bool stored = false;            // the points are the node's own: they can be moved
        jitnodes::Matrix2D toDocument;  // from the points' space
        PathPoints points;

        BLPoint shown(const BLPoint& at) const;
        // A distance in the document taken into the points' space.
        BLPoint inside(double dx, double dy) const;
        BLPoint pointInside(const BLPoint& at) const;
        // The box of these anchors in the document; none for no anchor of the shape.
        std::optional<BLBox> boxOf(const std::set<std::size_t>& anchors) const;
    };

    // The shape `node` belongs to (any node of its chain, or its shape object), at the document's time. It is a stored path when its chain
    // starts with a geometry node and only transforms, looks and brushes follow. None for a layer, a group, a picture, a light, a shape
    // that makes nothing, and one scaled to nothing.
    std::optional<PathShape> pathShapeOf(SketchDocument& document, const NodeRef& node);
    // The geometry node of a shape that is a stored path; kNoNode for any other.
    NodeRef storedPathOf(SketchDocument& document, const NodeRef& node);

    // @reflect ignore=true
    struct PathHit {
        enum class Kind { None, Handle, Anchor, Segment };

        Kind kind = Kind::None;
        std::shared_ptr<const PathShape> shape;
        PathPoints::Place place;      // the anchor, or the one the handle belongs to
        bool out = false;             // the out handle
        std::size_t segment = 0;      // of contour place.first
        double t = 0.0;
        BLPoint at;                   // in the document

        // The anchors a click takes: the one hit, or the two a segment joins.
        std::set<std::size_t> anchors() const;
    };

    // What is under a document point: handles that show, over anchors, over segments; the shapes that show their anchors first, then the
    // topmost. Shapes that are locked, or outside the group being edited, are passed over. It keeps what it has read of the artwork given
    // last, so asking again as the pointer moves is cheap.
    // @reflect ignore=true
    class PathPicker {
    public:
        PathPicker(SketchDocument& document, const SelectionModel& selection) : document_(document), selection_(selection) {}

        // The artwork the canvas shows; null for none.
        void look(const jitnodes::GeometryHandle& artwork);
        // pathShapeOf, kept.
        std::shared_ptr<const PathShape> shape(const NodeRef& node);
        // The shapes that show their anchors: the selected shape objects, and those with selected points.
        std::vector<std::shared_ptr<const PathShape>> active();
        // The handles that show on `shape`: those of its selected anchors and the near ones of their neighbours, or all of them. In each
        // pair the second is true for the out handle.
        std::vector<std::pair<PathPoints::Place, bool>> handles(const PathShape& shape, bool all) const;
        PathHit hit(const BLPoint& at, double pointReach, double segmentReach, bool allHandles);
        // The anchors of the stored paths inside a box.
        std::vector<PointSelection> inside(const BLBox& box);

    private:
        struct Entry {
            std::string key;
            BLBox box;
        };

        const std::set<std::size_t>* selected(const PathShape& shape) const;
        bool pickable(const PathShape& shape) const;

        SketchDocument& document_;
        const SelectionModel& selection_;
        jitnodes::GeometryHandle artwork_;
        std::vector<Entry> entries_;   // in drawing order
        std::map<NodeRef, std::shared_ptr<const PathShape>> shapes_;
    };

    // Edits the points of stored paths as one undo step: begin() reads them, preview() shows an edit of what begin() read (each preview starts
    // again from there), commit() makes the step.
    // @reflect ignore=true
    class PathEditSession {
    public:
        explicit PathEditSession(SketchDocument& document) : document_(document) {}

        bool active() const { return before_.has_value(); }
        // The stored paths among these nodes that are not locked; the others are left. False when there is none.
        bool begin(const std::vector<NodeRef>& nodes);
        bool begin(const std::vector<PointSelection>& points);
        void preview(const std::function<void(const PathShape& shape, PathPoints& points)>& edit);
        // False, and nothing changed, when the points are where they were.
        bool commit(const std::string& description);
        void cancel();

    private:
        // @reflect ignore=true
        struct Path {
            PathShape shape;
            jitnodes::GeometryHandle geometry;
            PathPoints edited;
        };

        void restore();

        SketchDocument& document_;
        std::optional<jitnodes::GraphSnapshot> before_;
        std::vector<Path> paths_;
    };

    // Deletes these anchors as one undo step "Delete Points". What is left is joined; a path left with fewer than two anchors goes, with its
    // shape object. Live and locked shapes are left. Returns how many anchors were deleted.
    std::size_t deletePathPoints(SketchDocument& document, const std::vector<PointSelection>& points);

    // The anchors of `points` that are there now, on the shapes that are.
    const std::set<std::size_t>* selectedOn(const std::vector<PointSelection>& points, const NodeRef& node);

}
