#include "curvy/document/pathoperations.h"

#include "curvy/document/sketchdocument.h"

#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <stdexcept>
#include <utility>

namespace curvy {

    namespace {

        constexpr const char* kGeometryParam = "geometry";
        constexpr double kTogether = 1.0;   // points in the document: ends this near each other become one anchor

        using Anchors = std::set<std::size_t>;

        // A path an operation changes, and the anchors it is about; none when the whole path is meant.
        struct Target {
            PathShape shape;
            Anchors anchors;

            bool whole() const { return anchors.empty(); }
        };

        std::string counted(std::size_t count, const char* one) { return std::to_string(count) + " " + one + (count == 1 ? "" : "s"); }

        // The stored paths among the targets that can be changed; `refusal` says why there is none.
        std::vector<Target> usable(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation, std::string& refusal,
                                   bool asPaths = false) {
            std::vector<Target> found;
            refusal = "Select points first, with Direct Select (A)";
            for (const PointSelection& part : targets) {
                std::optional<PathShape> shape = movesPoints(operation) ? pathShapeOf(document, part.node) : restShapeOf(document, part.node);
                if (!shape) {
                    continue;
                }
                if (!shape->stored && !movesPoints(operation) && !asPaths) {
                    refusal = std::string("This is ") + liveShapeHint;
                    continue;
                }
                if (document.itemLocked(shape->item)) {
                    refusal = "'" + document.itemLabel(shape->item) + "' is locked";
                    continue;
                }
                Target target;
                const std::size_t count = shape->points.anchorCount();
                for (const std::size_t anchor : part.anchors) {
                    if (anchor < count) {
                        target.anchors.insert(anchor);
                    }
                }
                target.anchors = shape->points.withShared(target.anchors);
                target.shape = std::move(*shape);
                found.push_back(std::move(target));
            }
            if (!found.empty()) {
                refusal.clear();
            }
            return found;
        }

        // How many points: anchors that several contours share count once.
        std::size_t chosenCount(const std::vector<Target>& targets) {
            std::size_t count = 0;
            for (const Target& target : targets) {
                count += target.shape.points.onePerPoint(target.anchors).size();
            }
            return count;
        }

        std::size_t anchorCount(const std::vector<Target>& targets) {
            std::size_t count = 0;
            for (const Target& target : targets) {
                count += target.anchors.size();
            }
            return count;
        }

        // Runs `use` on the place of each chosen anchor.
        void eachAnchor(const std::vector<Target>& targets, const std::function<void(const PathShape& shape, const PathPoints::Place& place)>& use) {
            for (const Target& target : targets) {
                for (const std::size_t anchor : target.anchors) {
                    use(target.shape, *target.shape.points.find(anchor));
                }
            }
        }

        bool anyAnchor(const std::vector<Target>& targets, const std::function<bool(const PathContour& contour, std::size_t index)>& test) {
            bool found = false;
            eachAnchor(targets, [&](const PathShape& shape, const PathPoints::Place& place) {
                found = found || test(shape.points.contours()[place.first], place.second);
            });
            return found;
        }

        // The contours with a chosen anchor, or all of them, by their number, each with its chosen anchors.
        std::map<std::size_t, Anchors> contoursOf(const PathPoints& points, const Anchors& anchors) {
            std::map<std::size_t, Anchors> contours;
            if (anchors.empty()) {
                for (std::size_t c = 0; c < points.contours().size(); ++c) {
                    contours[c];
                }
                return contours;
            }
            for (const std::size_t anchor : anchors) {
                const PathPoints::Place place = *points.find(anchor);
                contours[place.first].insert(place.second);
            }
            return contours;
        }

        bool anyContour(const std::vector<Target>& targets, bool closed) {
            return std::any_of(targets.begin(), targets.end(), [closed](const Target& target) {
                const std::map<std::size_t, Anchors> contours = contoursOf(target.shape.points, target.anchors);
                return std::any_of(contours.begin(), contours.end(), [&](const auto& each) { return target.shape.points.contours()[each.first].closed == closed; });
            });
        }

        std::vector<PathEnd> chosenEnds(const std::vector<Target>& targets) {
            std::vector<PathEnd> ends;
            for (const Target& target : targets) {
                PathShape path = target.shape;
                path.stored = true;   // with `asPaths` it may be one still to be made
                for (const std::size_t anchor : target.anchors) {
                    if (const std::optional<PathEnd> end = pathEndAt(path, anchor)) {
                        ends.push_back(*end);
                    }
                }
            }
            return ends;
        }

        std::string refusalOf(const std::vector<Target>& targets, PathOperation operation) {
            const std::size_t chosen = chosenCount(targets);
            const auto isEnd = [](const PathContour& contour, std::size_t index) { return !contour.closed && (index == 0 || index + 1 == contour.anchors.size()); };
            switch (operation) {
                case PathOperation::Close:
                    return anyContour(targets, false) ? "" : "The path is closed already";
                case PathOperation::Open:
                    return anyContour(targets, true) ? "" : "The path is open already";
                case PathOperation::Reverse:
                case PathOperation::Simplify:
                case PathOperation::SmoothPath:
                    return "";
                default:
                    break;
            }
            if (chosen == 0) {
                return "Select points first, with Direct Select (A)";
            }
            switch (operation) {
                case PathOperation::AddMidpoints:
                    return anyAnchor(targets, [](const PathContour& contour, std::size_t index) { return contour.closed || index + 1 < contour.anchors.size(); })
                               ? "" : "There is no segment after the last point of an open path";
                case PathOperation::Cut:
                    return anyAnchor(targets, [&](const PathContour& contour, std::size_t index) { return !isEnd(contour, index); })
                               ? "" : "An open path cannot be cut at its end";
                case PathOperation::Join:
                    return anchorCount(targets) == 2 && chosenEnds(targets).size() == 2 ? "" : "Select two end points of open paths to join them";
                case PathOperation::Average:
                case PathOperation::AlignH:
                case PathOperation::AlignV:
                    return chosen >= 2 ? "" : "Select two or more points";
                default:
                    return "";
            }
        }

        BLPoint endPoint(SketchDocument& document, const PathEnd& end) {
            const std::optional<PathShape> shape = restShapeOf(document, end.node);
            if (!shape || end.contour >= shape->points.contours().size()) {
                throw std::runtime_error("the path has changed");
            }
            const std::vector<PathAnchor>& anchors = shape->points.contours()[end.contour].anchors;
            return shape->shown((end.last ? anchors.back() : anchors.front()).at);
        }

        // An edit of every target; false when it changed nothing.
        bool edit(SketchDocument& document, const std::vector<Target>& targets, const char* step,
                  const std::function<void(const Target& target, PathPoints& points)>& change, PathEdit what = PathEdit::Change, bool animating = false) {
            std::vector<NodeRef> nodes;
            for (const Target& target : targets) {
                nodes.push_back(target.shape.node);
            }
            PathEditSession session(document);
            session.setAnimating(animating);
            if (!session.begin(nodes, what)) {
                if (!session.refusal().empty()) {
                    throw std::runtime_error(session.refusal());
                }
                return false;
            }
            session.preview([&](const PathShape& shape, PathPoints& points) {
                for (const Target& target : targets) {
                    const auto made = session.baked().find(target.shape.node);
                    if ((made == session.baked().end() ? target.shape.node : made->second) == shape.node) {
                        change(target, points);
                    }
                }
            });
            const bool changed = session.commit(step);
            if (!changed && !session.refusal().empty()) {
                throw std::runtime_error(session.refusal());
            }
            return changed;
        }

        bool alignPoints(SketchDocument& document, const std::vector<Target>& targets, const char* step, bool x, bool y, bool animating) {
            BLPoint mean(0.0, 0.0);
            for (const Target& target : targets) {
                for (const std::size_t anchor : target.shape.points.onePerPoint(target.anchors)) {
                    const BLPoint at = target.shape.shown(target.shape.points.anchor(*target.shape.points.find(anchor)).at);
                    mean = BLPoint(mean.x + at.x, mean.y + at.y);
                }
            }
            const double count = double(chosenCount(targets));
            mean = BLPoint(mean.x / count, mean.y / count);
            return edit(document, targets, step, [&](const Target& target, PathPoints& points) {
                for (const std::size_t anchor : target.anchors) {
                    const PathPoints::Place place = *points.find(anchor);
                    const BLPoint at = target.shape.shown(points.anchor(place).at);
                    points.moveTo(place, target.shape.pointInside(BLPoint(x ? mean.x : at.x, y ? mean.y : at.y)));
                }
            }, PathEdit::Move, animating);
        }

        std::vector<PointSelection> selectionOf(const std::vector<Target>& targets) {
            std::vector<PointSelection> points;
            for (const Target& target : targets) {
                if (!target.whole()) {
                    points.push_back(PointSelection{target.shape.node, target.anchors});
                }
            }
            return points;
        }

    }

    bool movesPoints(PathOperation operation) {
        return operation == PathOperation::Average || operation == PathOperation::AlignH || operation == PathOperation::AlignV;
    }

    std::vector<NodeRef> shapesToMakePaths(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation) {
        std::vector<NodeRef> shapes;
        if (movesPoints(operation)) {
            return shapes;
        }
        for (const PointSelection& part : targets) {
            const std::optional<PathShape> shape = pathShapeOf(document, part.node);
            if (shape && !shape->stored && !document.itemLocked(shape->item)) {
                shapes.push_back(shape->item);
            }
        }
        return shapes;
    }

    bool canMakePath(SketchDocument& document, const NodeRef& node) {
        const NodeRef last = pointsNodeOf(document, node);
        return last.valid() && last != storedPathOf(document, node) && pathShapeOf(document, node).has_value();
    }

    std::vector<PointSelection> pathTargets(SketchDocument& document, const SelectionModel& selection) {
        if (!selection.points().empty()) {
            return selection.points();
        }
        std::vector<PointSelection> targets;
        for (const NodeRef& node : selection.items()) {
            const NodeRef item = document.hasNode(node) ? document.itemOf(node) : kNoNode;
            const NodeRef shape = item.valid() ? shapeOf(document, item) : kNoNode;
            if (shape.valid() && selectedOn(targets, shape) == nullptr) {
                targets.push_back(PointSelection{shape, {}});
            }
        }
        return targets;
    }

    std::string pathOperationRefusal(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation, bool asPaths) {
        std::string refusal;
        const std::vector<Target> found = usable(document, targets, operation, refusal, asPaths);
        return found.empty() ? refusal : refusalOf(found, operation);
    }

    std::optional<PathEnd> pathEndAt(const PathShape& shape, std::size_t anchor) {
        const std::optional<PathPoints::Place> place = shape.points.find(anchor);
        if (!shape.stored || !place) {
            return std::nullopt;
        }
        const PathContour& contour = shape.points.contours()[place->first];
        const bool last = place->second + 1 == contour.anchors.size();
        if (contour.closed || (place->second != 0 && !last)) {
            return std::nullopt;
        }
        return PathEnd{shape.node, place->first, last};
    }

    void joinPathEnds(SketchDocument& document, const PathEnd& first, const PathEnd& second) {
        const BLPoint a = endPoint(document, first), b = endPoint(document, second);
        PathExtension extension;
        extension.from = first;
        extension.merge = std::hypot(b.x - a.x, b.y - a.y) <= kTogether;
        extension.closes = first.node == second.node && first.contour == second.contour;
        if (!extension.closes) {
            extension.to = second;
        } else if (first.last == second.last) {
            throw std::runtime_error("the two ends are the same point");
        }
        extendPath(document, extension, extension.closes ? "Close Path" : "Join Paths");
    }

    std::vector<PointSelection> cutPath(SketchDocument& document, const NodeRef& path, const std::set<std::size_t>& anchors) {
        std::optional<PathShape> shape = restShapeOf(document, path);
        if (!shape || !shape->stored) {
            throw std::runtime_error(std::string("this is ") + liveShapeHint);
        }
        if (document.itemLocked(shape->item)) {
            throw std::runtime_error("'" + document.itemLabel(shape->item) + "' is locked");
        }
        PathPoints points = shape->points;
        std::vector<PathContour> pieces;
        std::vector<PointSelection> ends = {PointSelection{shape->node, {}}};
        std::vector<Anchors> pieceEnds;
        std::vector<std::pair<std::size_t, bool>> cutContours;   // of the path itself; true for one that was closed
        if (anchors.empty()) {
            return {};
        }
        for (const auto& [contour, cuts] : contoursOf(points, anchors)) {
            const PathContour before = points.contours()[contour];
            std::vector<PathContour> others = points.cut(contour, cuts);
            if (others.empty() && !before.closed) {
                continue;   // cut at its ends only
            }
            cutContours.push_back({contour, before.closed});
            for (std::size_t i = 0; i < others.size(); ++i) {
                const std::size_t last = others[i].anchors.size() - 1;
                pieceEnds.push_back(i + 1 < others.size() || before.closed ? Anchors{0, last} : Anchors{0});
                pieces.push_back(std::move(others[i]));
            }
        }
        if (cutContours.empty()) {
            return {};
        }
        for (const auto& [contour, wasClosed] : cutContours) {
            const std::size_t first = points.numberOf({contour, 0});
            if (wasClosed) {
                ends.front().anchors.insert(first);
            }
            ends.front().anchors.insert(first + points.contours()[contour].anchors.size() - 1);
        }
        newui::UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        try {
            // The copies first: they hold the path as it was, which the pieces were read from.
            for (std::size_t i = 0; i < pieces.size(); ++i) {
                const SketchDocument::DuplicateResult copy = document.duplicateItems({shape->item}, 0.0f, 0.0f);
                const NodeRef node = copy.copies.empty() ? kNoNode : storedPathOf(document, copy.copies.front());
                if (!node.valid()) {
                    throw std::runtime_error("'" + document.itemLabel(shape->item) + "' cannot be cut: it cannot be copied");
                }
                ends.push_back(PointSelection{node, pieceEnds[i]});
            }
            const jitnodes::GraphSnapshot before = document.snapshotGraph();
            const auto write = [&document](const NodeRef& node, const PathPoints& made) {
                const jitnodes::GeometryHandle geometry = document.node(node).geometryParam(kGeometryParam);
                document.node(node).setGeometryParam(kGeometryParam, made.written(*geometry));
            };
            write(shape->node, points);
            for (std::size_t i = 0; i < pieces.size(); ++i) {
                write(ends[i + 1].node, PathPoints(std::vector<PathContour>{pieces[i]}));
            }
            document.commitGraphEdit(before, "Cut Path");
            undo.mergeSince(mark, "Cut Path");
        } catch (...) {
            undo.rollbackTo(mark);
            throw;
        }
        return ends;
    }

    PathPoints simplifiedInDocument(const PathShape& shape, const std::set<std::size_t>& anchors, const SimplifyOptions& options) {
        SimplifyOptions shown = options;
        shown.space = shape.toDocument;
        return simplified(shape.points, anchors, shown);
    }

    PathOperationResult runPathOperation(SketchDocument& document, const std::vector<PointSelection>& targets, PathOperation operation,
                                         const SimplifyOptions& options, bool animating) {
        std::string refusal;
        const std::vector<Target> found = usable(document, targets, operation, refusal);
        if (!found.empty()) {
            refusal = refusalOf(found, operation);
        }
        if (!refusal.empty()) {
            throw std::runtime_error(refusal);
        }
        PathOperationResult result;
        result.points = selectionOf(found);
        for (const Target& target : found) {
            result.items.push_back(target.shape.item);
        }
        const std::size_t chosen = chosenCount(found);
        const auto convert = [&](const char* step, PointType type) {
            result.changed = edit(document, found, step, [type](const Target& target, PathPoints& points) {
                for (const std::size_t anchor : points.onePerPoint(target.anchors)) {
                    points.convert(*points.find(anchor), type);
                }
            });
            result.said = counted(chosen, "point") + ": " + pointTypeName(type);
        };
        // An edit after which the points have other numbers: `change` returns the new ones.
        const auto renumbered = [&](const char* step, const std::function<Anchors(const Target& target, PathPoints& points)>& change) {
            result.points.clear();
            result.changed = edit(document, found, step, [&](const Target& target, PathPoints& points) {
                const Anchors now = change(target, points);
                if (!now.empty()) {
                    result.points.push_back(PointSelection{target.shape.node, now});
                }
            });
        };
        switch (operation) {
            case PathOperation::Smooth:
                convert("Smooth Points", PointType::Smooth);
                break;
            case PathOperation::Corner:
                convert("Corner Points", PointType::Corner);
                break;
            case PathOperation::Symmetric:
                convert("Symmetric Points", PointType::Symmetric);
                break;
            case PathOperation::DeletePoints: {
                const std::size_t deleted = deletePathPoints(document, result.points);
                result.changed = deleted > 0;
                result.points.clear();
                result.said = "Deleted " + counted(deleted, "point");
                break;
            }
            case PathOperation::AddMidpoints: {
                std::size_t added = 0;
                renumbered("Add Midpoints", [&added](const Target& target, PathPoints& points) {
                    Anchors made;
                    std::size_t before = 0;   // how many were added so far: they are in front of what follows
                    for (const std::size_t anchor : target.anchors) {
                        const PathPoints::Place place = *points.find(anchor + before);
                        const PathContour& contour = points.contours()[place.first];
                        if (contour.closed || place.second + 1 < contour.anchors.size()) {
                            made.insert(points.numberOf(points.insert(place.first, place.second, 0.5)));
                            ++before;
                        }
                    }
                    added += before;
                    return made;
                });
                result.said = "Added " + counted(added, "point");
                break;
            }
            case PathOperation::Cut: {
                result.points.clear();
                newui::UndoStack& undo = document.undoStack();
                const std::size_t mark = undo.depth();
                std::size_t pieces = 0;
                try {
                    for (const Target& target : found) {
                        const std::vector<PointSelection> ends = target.whole() ? std::vector<PointSelection>() : cutPath(document, target.shape.node, target.anchors);
                        pieces += ends.empty() ? 0 : ends.size() - 1;
                        result.changed = result.changed || !ends.empty();
                        result.points.insert(result.points.end(), ends.begin(), ends.end());
                    }
                } catch (...) {
                    undo.rollbackTo(mark);
                    throw;
                }
                undo.mergeSince(mark, "Cut Path");
                result.items.clear();
                for (const PointSelection& part : result.points) {
                    result.items.push_back(document.itemOf(part.node));
                }
                result.said = pieces == 0 ? "Cut: the path is open there" : "Cut: " + counted(pieces, "new path");
                break;
            }
            case PathOperation::Join: {
                const std::vector<PathEnd> ends = chosenEnds(found);
                joinPathEnds(document, ends[0], ends[1]);
                result.changed = true;
                result.points.clear();
                result.items = {document.itemOf(ends[0].node)};
                result.said = ends[0].node == ends[1].node && ends[0].contour == ends[1].contour ? "Joined: the path is closed" : "Joined into one path";
                break;
            }
            case PathOperation::Close:
                result.changed = edit(document, found, "Close Path", [](const Target& target, PathPoints& points) {
                    for (const auto& [contour, chosenThere] : contoursOf(points, target.anchors)) {
                        if (!points.contours()[contour].closed) {
                            points.close(contour);
                        }
                    }
                });
                result.said = "Close Path";
                break;
            case PathOperation::Open:
                renumbered("Open Path", [](const Target& target, PathPoints& points) {
                    Anchors ends;
                    for (const auto& [contour, chosenThere] : contoursOf(points, target.anchors)) {
                        if (points.contours()[contour].closed) {
                            points.open(contour, chosenThere.empty() ? 0 : *chosenThere.begin());
                            const std::size_t first = points.numberOf({contour, 0});
                            ends.insert(first);
                            ends.insert(first + points.contours()[contour].anchors.size() - 1);
                        }
                    }
                    return ends;
                });
                result.said = "Open Path";
                break;
            case PathOperation::Reverse:
                renumbered("Reverse Path", [](const Target& target, PathPoints& points) {
                    Anchors now;
                    for (const auto& [contour, chosenThere] : contoursOf(points, target.anchors)) {
                        points.reverse(contour);
                        const std::size_t last = points.contours()[contour].anchors.size() - 1;
                        for (const std::size_t index : chosenThere) {
                            now.insert(points.numberOf({contour, last - index}));
                        }
                    }
                    return now;
                });
                result.said = "Reverse Path";
                break;
            case PathOperation::Average:
                result.changed = alignPoints(document, found, "Average Points", true, true, animating);
                result.said = "Averaged " + counted(chosen, "point");
                break;
            case PathOperation::AlignH:
                result.changed = alignPoints(document, found, "Align Points", false, true, animating);
                result.said = counted(chosen, "point") + " on a horizontal line";
                break;
            case PathOperation::AlignV:
                result.changed = alignPoints(document, found, "Align Points", true, false, animating);
                result.said = counted(chosen, "point") + " on a vertical line";
                break;
            case PathOperation::Simplify: {
                std::size_t before = 0, after = 0;
                renumbered("Simplify Path", [&](const Target& target, PathPoints& points) {
                    before += points.anchorCount();
                    points = simplifiedInDocument(target.shape, target.anchors, options);
                    after += points.anchorCount();
                    return Anchors();
                });
                result.said = before == after ? "Simplify: no point can go within this tolerance"
                                              : "Simplify: " + std::to_string(before) + " to " + counted(after, "point");
                break;
            }
            case PathOperation::SmoothPath:
                result.changed = edit(document, found, "Smooth Path", [](const Target& target, PathPoints& points) { points = smoothed(points, target.anchors); });
                result.said = "Smooth Path";
                break;
        }
        return result;
    }

}
