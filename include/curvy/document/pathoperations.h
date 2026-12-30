#pragma once

// The operations on the selected points of stored paths (docs/pen-plan.md, PI-26): what the path.* commands, the point ring and the scripts
// run. Each is one undo step on PathEditSession and PathPoints.

#include "curvy/document/pathediting.h"
#include "curvy/document/pathsimplify.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // AlignH puts the points on one horizontal line, AlignV on one vertical line.
    enum class PathOperation {
        Smooth, Corner, Symmetric, DeletePoints, AddMidpoints, Cut, Join, Close, Open, Reverse, Average, AlignH, AlignV, Simplify, SmoothPath
    };

    // Whether it only moves points: live shapes take it then, and it is a pose while animating (PathEdit::Move).
    bool movesPoints(PathOperation operation);

    // The shape objects among the targets that must become paths before this operation can be done to them (SketchDocument::makePath).
    std::vector<NodeRef> shapesToMakePaths(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation);
    // Whether SketchDocument::makePath has something to bake at `node`.
    bool canMakePath(SketchDocument& document, const NodeRef& node);

    // What an operation works on: the selected points, or without any the paths among the selected items, whole (a part without anchors).
    std::vector<PointSelection> pathTargets(SketchDocument& document, const SelectionModel& selection);

    // Why the operation cannot be done to `targets`, as a sentence for the user; empty when it can. With `asPaths` live shapes count as the
    // paths they can be made.
    std::string pathOperationRefusal(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation, bool asPaths = false);

    // @reflect ignore=true
    struct PathOperationResult {
        bool changed = false;
        std::vector<PointSelection> points;   // the points to select afterwards
        std::vector<NodeRef> items;           // the shape objects it left, those of new pieces too
        std::string said;                     // what was done
    };

    // Does it as one undo step. Live and locked shapes among the targets are left. `options.space` is not used: the tolerance is in the document.
    // Throws std::runtime_error with the refusal when it cannot be done, and nothing has changed then. `animating` as in PathEditSession.
    PathOperationResult runPathOperation(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation,
                                         const SimplifyOptions& options = SimplifyOptions(), bool animating = false);

    // The path of `shape` simplified, with the tolerance in the document; `anchors` as in simplified().
    PathPoints simplifiedInDocument(const PathShape& shape, const std::set<std::size_t>& anchors, const SimplifyOptions& options);

    // The end of an open contour this anchor is; none for any other anchor.
    std::optional<PathEnd> pathEndAt(const PathShape& shape, std::size_t anchor);

    // Joins two ends as one undo step: those of one contour close it, those of two make them one path, which is the first's (its look and its
    // place in the stack). Ends that lie together become one anchor, others get a straight segment between them. Throws std::runtime_error for a
    // locked path or an end that is not one.
    void joinPathEnds(SketchDocument& document, const PathEnd& first, const PathEnd& second);

    // Cuts a stored path at these anchors as one undo step "Cut Path" (PathPoints::cut): every piece after a contour's first becomes a shape
    // object of its own, a copy of this one. Returns the points at the cuts, those of the path itself first; empty when there was nothing to cut.
    std::vector<PointSelection> cutPath(SketchDocument& document, const NodeRef& path, const std::set<std::size_t>& anchors);

}
