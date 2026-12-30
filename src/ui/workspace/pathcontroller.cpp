#include "curvy/ui/workspace/pathcontroller.h"

#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/tools/directselecttool.h"

#include <newui/keyboard_constants.h>
#include <newui/undostack.h>

#include <algorithm>
#include <exception>

namespace curvy {

    using namespace newui;

    namespace {

        struct PathCommand {
            const char* id;
            const char* title;
            const char* line;   // in the menu
            PathOperation operation;
            bool lineAfter = false;
        };

        // What the question before an operation on a live shape says it is for.
        const char* purposeOf(PathOperation operation) {
            switch (operation) {
                case PathOperation::Smooth:
                case PathOperation::Corner:
                case PathOperation::Symmetric: return "convert its points";
                case PathOperation::DeletePoints: return "delete points";
                case PathOperation::AddMidpoints: return "add points";
                case PathOperation::Cut: return "cut it";
                case PathOperation::Join: return "join it";
                case PathOperation::Close: return "close it";
                case PathOperation::Open: return "open it";
                case PathOperation::Reverse: return "reverse it";
                case PathOperation::Simplify: return "simplify it";
                case PathOperation::SmoothPath: return "smooth it";
                default: return "edit its points";
            }
        }

        const std::vector<PathCommand>& pathCommands() {
            static const std::vector<PathCommand> commands = {
                {"path.smooth", "Make the selected points smooth", "Smooth points", PathOperation::Smooth},
                {"path.corner", "Make the selected points corners", "Corner points", PathOperation::Corner},
                {"path.symmetric", "Make the selected points symmetric", "Symmetric points", PathOperation::Symmetric, true},
                {"path.deletePoints", "Delete the selected points", "Delete points", PathOperation::DeletePoints},
                {"path.addMidpoints", "Add a point after each selected point", "Add midpoints", PathOperation::AddMidpoints, true},
                {"path.cut", "Cut the path at the selected points", "Cut", PathOperation::Cut},
                {"path.join", "Join two end points", "Join", PathOperation::Join},
                {"path.close", "Close the path", "Close", PathOperation::Close},
                {"path.open", "Open the path", "Open", PathOperation::Open},
                {"path.reverse", "Reverse the path's direction", "Reverse", PathOperation::Reverse, true},
                {"path.average", "Move the selected points to their mean", "Average", PathOperation::Average},
                {"path.alignH", "Align the selected points on a horizontal line", "Align horizontally", PathOperation::AlignH},
                {"path.alignV", "Align the selected points on a vertical line", "Align vertically", PathOperation::AlignV, true},
                {"path.simplify", "Simplify the path", "Simplify", PathOperation::Simplify},
                {"path.smoothPath", "Smooth the path", "Smooth path", PathOperation::SmoothPath},
            };
            return commands;
        }

    }

    PathController::PathController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, CanvasInputController& input)
        : context_(context), selection_(selection), commands_(commands), input_(input) {
        connect(input_.makePathFirst, [this](CanvasInputController&, const std::vector<NodeRef>& shapes, const std::string& what, std::map<NodeRef, NodeRef>& made) {
            made = askFirst(shapes, what);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    std::map<NodeRef, NodeRef> PathController::askFirst(const std::vector<NodeRef>& shapes, const std::string& what) {
        SketchDocument& document = context_.document;
        if (shapes.empty()) {
            return {};
        }
        bool poses = false;
        for (const NodeRef& shape : shapes) {
            const NodeRef edit = editNodeOf(document, shape);
            poses = poses || (edit.valid() && document.node(edit).isAnimated(jitnodes::EditNode::poseParam));
        }
        const std::string which = shapes.size() == 1 ? "'" + document.itemLabel(shapes.front()) + "' is a live shape. Make it a path to " + what + "?"
                                                     : std::to_string(shapes.size()) + " of these are live shapes. Make them paths?";
        const std::string lost = std::string(shapes.size() == 1 ? "It keeps its look" : "They keep their looks") +
                                 ", but the settings and keys that make the shape go" + (poses ? ", its point animation too." : ".");
        bool yes = false;
        confirm.syncCallFirst(*this, "Make path", which + "\n\n" + lost, yes);
        if (!yes) {
            context_.model.say("Left as it is");
            return {};
        }
        try {
            return bake(shapes);
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return {};
        }
    }

    std::map<NodeRef, NodeRef> PathController::bake(const std::vector<NodeRef>& nodes) {
        SketchDocument& document = context_.document;
        UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        std::map<NodeRef, NodeRef> made;
        std::vector<NodeRef> items;
        std::vector<PointSelection> points = selection_.points();
        try {
            for (const NodeRef& node : nodes) {
                const NodeRef was = shapeOf(document, node);
                made[was] = document.makePath(node);
                items.push_back(document.itemOf(made[was]));
            }
        } catch (...) {
            undo.rollbackTo(mark);
            throw;
        }
        undo.mergeSince(mark, nodes.size() == 1 ? "Make Path" : "Make Paths");
        for (PointSelection& part : points) {
            if (const auto found = made.find(part.node); found != made.end()) {
                part.node = found->second;
            }
        }
        selection_.setPoints(points);
        selection_.replace(items);
        return made;
    }

    std::vector<NodeRef> PathController::toBake() const {
        std::vector<NodeRef> nodes;
        if (!context_.model.documentOpen()) {
            return nodes;
        }
        std::vector<NodeRef> shapes;
        for (const NodeRef& node : selection_.items()) {
            const NodeRef shape = context_.document.hasNode(node) ? shapeOf(context_.document, node) : kNoNode;
            if (shape.valid() && std::find(shapes.begin(), shapes.end(), shape) == shapes.end() && canMakePath(context_.document, node)) {
                shapes.push_back(shape);
                nodes.push_back(node);
            }
        }
        return nodes;
    }

    bool PathController::makePath(const NodeRef& node) {
        try {
            bake({node});
            context_.model.say("'" + context_.document.itemLabel(selection_.primary()) + "' is a path now");
            return true;
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return false;
        }
    }

    void PathController::makePaths() {
        const std::vector<NodeRef> nodes = toBake();
        if (nodes.size() == 1) {
            makePath(nodes.front());
        } else if (!nodes.empty()) {
            try {
                bake(nodes);
                context_.model.say(std::to_string(nodes.size()) + " paths made");
            } catch (const std::exception& problem) {
                context_.model.say(problem.what());
            }
        }
        context_.canvas.style().markDirty();
        input_.onFocusReleased(input_);
    }

    std::string PathController::refusal(PathOperation operation) const {
        if (!context_.model.documentOpen()) {
            return "Open a document first";
        }
        if (!context_.canvas.canEditArtwork()) {
            return "The artwork cannot be edited in Camera view or with the parallax shown";
        }
        return pathOperationRefusal(context_.document, pathTargets(context_.document, selection_), operation, true);
    }

    bool PathController::closed() const {
        if (!context_.model.documentOpen()) {
            return false;
        }
        for (const PointSelection& part : pathTargets(context_.document, selection_)) {
            const std::optional<PathShape> shape = pathShapeOf(context_.document, part.node);
            if (shape) {
                const std::optional<PathPoints::Place> place = shape->points.find(part.anchors.empty() ? 0 : *part.anchors.begin());
                return place && shape->points.contours()[place->first].closed;
            }
        }
        return false;
    }

    void PathController::run(PathOperation operation) {
        Tool* tool = input_.tools().current();
        if (tool != nullptr && tool->busy()) {
            tool->cancel();   // a drag of points that is not over yet
        }
        SimplifyOptions options;
        options.tolerance = context_.settings.simplifyTolerance;
        options.cornerAngle = context_.settings.simplifyCornerAngle;
        UndoStack& undo = context_.document.undoStack();
        const std::size_t mark = undo.depth();
        std::vector<PointSelection> targets = pathTargets(context_.document, selection_);
        const std::vector<NodeRef> live = shapesToMakePaths(context_.document, targets, operation);
        if (!live.empty()) {
            const std::map<NodeRef, NodeRef> made = askFirst(live, purposeOf(operation));
            if (made.empty()) {
                return;
            }
            for (PointSelection& part : targets) {
                if (const auto found = made.find(part.node); found != made.end()) {
                    part.node = found->second;
                }
            }
        }
        try {
            const PathOperationResult result = runPathOperation(context_.document, targets, operation, options,
                                                                context_.settings.workspaceKind == Settings::WorkspaceKind::Animate);
            if (!live.empty() && undo.canUndo()) {
                undo.mergeSince(mark, std::string(undo.undoDescription()));
            }
            std::vector<NodeRef> items;
            for (const NodeRef& item : result.items) {
                if (context_.document.hasNode(item)) {
                    items.push_back(item);
                }
            }
            selection_.setPoints(result.points);
            selection_.replace(items);
            context_.model.say(result.said);
        } catch (const std::exception& problem) {
            if (!live.empty()) {
                undo.rollbackTo(mark);
            }
            context_.model.say(problem.what());
        }
        if (operation == PathOperation::Simplify) {
            input_.directSelectTool().setSimplifyPreview(false);
        }
        context_.canvas.style().markDirty();
        input_.onFocusReleased(input_);   // a button of the options card keeps the keyboard otherwise
    }

    void PathController::registerCommands() {
        for (const PathCommand& command : pathCommands()) {
            const PathOperation operation = command.operation;
            CommandRegistry::Entry& entry = commands_.add(*this, command.id, command.title, "Path", [this, operation] { run(operation); });
            entry.refusal = [this, operation] { return refusal(operation); };
            if (operation == PathOperation::Join) {
                entry.bindings = {{"canvas", vkLetterJ, kmCtrl}};
            }
        }
        CommandRegistry::Entry& toggle = commands_.add(*this, "path.closeOrOpen", "Close the path, or open a closed one", "Path",
                                                       [this] { run(closed() ? PathOperation::Open : PathOperation::Close); });
        toggle.refusal = [this] { return refusal(closed() ? PathOperation::Open : PathOperation::Close); };
        toggle.label = [this] { return std::string(closed() ? "Open" : "Close"); };
        commands_.add(*this, "path.makePath", "Make a path of the shape", "Path", [this] { makePaths(); }).refusal = [this]() -> std::string {
            if (!context_.model.documentOpen()) {
                return "Open a document first";
            }
            return toBake().empty() ? "Select a shape or a text that is no path yet" : "";
        };
    }

    std::vector<PanelMenuEntry> PathController::menuEntries() const {
        std::vector<PanelMenuEntry> entries = {commands_.menuEntry("path.makePath", "Make path")};
        entries.emplace_back().separator = true;
        for (const PathCommand& command : pathCommands()) {
            entries.push_back(commands_.menuEntry(command.id, command.line));
            if (command.lineAfter) {
                PanelMenuEntry line;
                line.separator = true;
                entries.push_back(line);
            }
        }
        return entries;
    }

}
