#include "curvy/ui/workspace/pathcontroller.h"

#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/tools/directselecttool.h"

#include <newui/keyboard_constants.h>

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
        : context_(context), selection_(selection), commands_(commands), input_(input) {}

    std::string PathController::refusal(PathOperation operation) const {
        if (!context_.model.documentOpen()) {
            return "Open a document first";
        }
        if (!context_.canvas.canEditArtwork()) {
            return "The artwork cannot be edited in Camera view or with the parallax shown";
        }
        return pathOperationRefusal(context_.document, pathTargets(context_.document, selection_), operation);
    }

    bool PathController::closed() const {
        if (!context_.model.documentOpen()) {
            return false;
        }
        for (const PointSelection& part : pathTargets(context_.document, selection_)) {
            const std::optional<PathShape> shape = pathShapeOf(context_.document, part.node);
            if (shape && shape->stored) {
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
        try {
            const PathOperationResult result = runPathOperation(context_.document, pathTargets(context_.document, selection_), operation, options);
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
    }

    std::vector<PanelMenuEntry> PathController::menuEntries() const {
        std::vector<PanelMenuEntry> entries;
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
