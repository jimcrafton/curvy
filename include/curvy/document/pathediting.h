#pragma once

// Direct Select's work on the document (docs/pen-plan.md, PI-24): the shapes whose points can be seen, what is under the pointer, and edits of
// stored paths. The tool, the scripts and the tests share it; none of it knows a view.

#include "curvy/document/noderef.h"
#include "curvy/document/pathpoints.h"
#include "curvy/document/selectionmodel.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/editNode.h>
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
        NodeRef source;                 // the node of the chain whose result the points are: `node`, or the last edit node behind it
        bool stored = false;            // a path: its points can come and go; those of a live shape can only be moved
        jitnodes::Matrix2D toDocument;  // from the points' space
        PathPoints points;

        BLPoint shown(const BLPoint& at) const;
        // A distance in the document taken into the points' space.
        BLPoint inside(double dx, double dy) const;
        BLPoint pointInside(const BLPoint& at) const;
        // The box of these anchors in the document; none for no anchor of the shape.
        std::optional<BLBox> boxOf(const std::set<std::size_t>& anchors) const;
    };

    // The shape `node` belongs to (any node of its chain, or its shape object), at the document's time, as it is drawn: with its point edits. It
    // is a stored path when its chain starts with a geometry node and only transforms, edit nodes, looks and brushes follow. None for a layer, a
    // group, a picture, a light, a shape that makes nothing, and one scaled to nothing.
    std::optional<PathShape> pathShapeOf(SketchDocument& document, const NodeRef& node);
    // The same without the edit nodes: the points a stored path itself holds, its rest pose. What changes their number works on these.
    std::optional<PathShape> restShapeOf(SketchDocument& document, const NodeRef& node);
    // The geometry node of a shape that is a stored path; kNoNode for any other.
    NodeRef storedPathOf(SketchDocument& document, const NodeRef& node);
    // PathShape::source, without reading the points: where a new edit node goes behind. kNoNode for a node of no shape.
    NodeRef pointsNodeOf(SketchDocument& document, const NodeRef& node);
    // A stroke that an input asset makes of its samples: a fit that would move edited points again.
    bool isFreshStroke(SketchDocument& document, const NodeRef& node);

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
        // The same without the handles.
        PathHit hitPath(const BLPoint& at, double pointReach, double segmentReach);
        // The anchors inside a box.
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

    // What an edit does, which says where it goes (docs/pen-plan.md, PI-27).
    // Change: points come, go or change their type; the stored path itself, live shapes are left.
    // Move: points only move. A stored path itself, or its edit node while animating; the edit node of a live shape.
    // Offset: points only move, always in the edit node.
    enum class PathEdit { Change, Move, Offset };

    // Edits the points of shapes as one undo step: begin() reads them, preview() shows an edit of what begin() read (each preview starts
    // again from there), commit() makes the step. An edit node is made for a shape that needs one, and a fresh stroke becomes a path first.
    // In the edit node an edit is a key at the document's time while auto-key is on, while animating, and when the node has keys already.
    // @reflect ignore=true
    class PathEditSession {
    public:
        explicit PathEditSession(SketchDocument& document) : document_(document) {}

        // The Animate workspace: moves of points are poses, as with auto-key on.
        void setAnimating(bool animating) { animating_ = animating; }

        bool active() const { return before_.has_value(); }
        // The shapes among these nodes that are not locked and take this edit; the others are left. False when there is none.
        bool begin(const std::vector<NodeRef>& nodes, PathEdit what = PathEdit::Change);
        bool begin(const std::vector<PointSelection>& points, PathEdit what = PathEdit::Change);
        // Why the last begin() or preview() left a shape as it was, as a sentence; empty when it did not.
        const std::string& refusal() const { return refusal_; }
        // The strokes the last begin() made paths of: what their chain started with, and the path. The anchors keep their numbers.
        const std::map<NodeRef, NodeRef>& baked() const { return baked_; }
        // The points with the nodes of the paths that replaced strokes.
        std::vector<PointSelection> renamed(std::vector<PointSelection> points) const;
        void preview(const std::function<void(const PathShape& shape, PathPoints& points)>& edit);
        // False, and nothing changed, when the points are where they were.
        bool commit(const std::string& description);
        void cancel();

    private:
        // @reflect ignore=true
        struct Path {
            PathShape shape;
            jitnodes::GeometryHandle geometry;   // what the points were read from
            PathPoints edited;
            std::optional<PathShape> rest;       // the path itself is edited through an edit node behind it
            bool onRest = false;                 // and `edited` are its own points
            NodeRef edit;                        // the edits go here
            jitnodes::EditNode::Offsets offsets; // what it had at the document's time
            float weight = 1.0f;
        };

        bool addOffsets(Path& path);
        void writeRest(Path& path, const std::function<void(const PathShape& shape, PathPoints& points)>& edit);
        void writeOffsets(Path& path);

        SketchDocument& document_;
        std::optional<jitnodes::GraphSnapshot> before_;
        std::vector<Path> paths_;
        std::map<NodeRef, NodeRef> baked_;
        std::string refusal_;
        bool animating_ = false;
        bool touched_ = false;   // the graph is not what before_ says
    };

    // Moves anchors of a shape with their handles, in the points' own space, through its edit node: one undo step. False when nothing moved.
    // Throws std::runtime_error with the reason when the shape takes no edit.
    bool offsetPathPoints(SketchDocument& document, const NodeRef& node, const std::set<std::size_t>& anchors, double dx, double dy);

    // The last edit node in the chain of a shape; kNoNode when it has none.
    NodeRef editNodeOf(SketchDocument& document, const NodeRef& node);
    // How many anchors the offsets of an edit node move, by themselves or by a handle, in any of its poses.
    std::size_t editedAnchorCount(SketchDocument& document, const NodeRef& edit);
    // What is wrong with the point edits of the shape `node` belongs to (one that is an edit node: of that one), as a sentence: they were made
    // on another number of points than it has now. Empty when nothing is.
    std::string pointEditHint(SketchDocument& document, const NodeRef& node);
    // Drops the offsets and poses of an edit node: one undo step "Clear Point Edits".
    void clearPointEdits(SketchDocument& document, const NodeRef& edit);

    // Deletes these anchors as one undo step "Delete Points". What is left is joined; a path left with fewer than two anchors goes, with its
    // shape object. Live and locked shapes are left. Returns how many anchors were deleted.
    std::size_t deletePathPoints(SketchDocument& document, const std::vector<PointSelection>& points);

    // An end of an open contour of a stored path.
    // @reflect ignore=true
    struct PathEnd {
        NodeRef node;
        std::size_t contour = 0;
        bool last = true;   // its last anchor, or the first
    };

    // What the Pen draws on from the end of a stored path (PI-25). Positions are in the document.
    // @reflect ignore=true
    struct PathExtension {
        PathEnd from;
        // In the order drawn. The first is the end of the path itself: only its out handle is taken, when it has one.
        std::vector<PathAnchor> anchors;
        // Where it ends: at the last anchor, at the other end of the same contour (`closes`), or at the end of another open one, which becomes
        // part of this path; its shape object goes, with its look, once nothing of it is left.
        bool closes = false;
        std::optional<PathEnd> to;
        std::optional<BLPoint> toHandle;   // the handle towards the drawing of the anchor it ends at
        bool merge = false;   // the two ends become one anchor halfway instead of being joined by a segment; only when nothing is drawn between
    };

    // Makes an extension one undo step. False, and nothing changed, when it adds nothing. Throws std::runtime_error when a path is gone or
    // locked, or its end is not one.
    bool extendPath(SketchDocument& document, const PathExtension& extension, const std::string& description);

    // When an edit that changes how many points there are, or their types, is tried on a shape that is no path.
    inline constexpr const char* liveShapeHint = "a live shape: Make path turns it into a path, whose points can be added, deleted and converted";

    // The anchors of `points` that are there now, on the shapes that are.
    const std::set<std::size_t>* selectedOn(const std::vector<PointSelection>& points, const NodeRef& node);

}
