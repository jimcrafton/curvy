#include "curvy/ui/tools/focustool.h"

#include "curvy/document/cameranode.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"

#include <algorithm>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kTolerance = 3.0;   // screen pixels from a stroke
    }

    bool FocusTool::inPicture(const Point& at) const {
        const BLRectI box = context_.canvas.cameraViewBox();
        return at.x >= float(box.x) && at.y >= float(box.y) && at.x < float(box.x + box.w) && at.y < float(box.y + box.h);
    }

    bool FocusTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.canvas.isCameraView()) {
            return false;
        }
        if (!inPicture(event.view)) {
            context_.say("Focus: click a layer in the camera's picture");
            return true;
        }
        SketchDocument& document = context_.document;
        const NodeRef ref = document.activeCamera();
        const Camera camera = document.camera(ref);
        const BLRectI box = context_.canvas.cameraViewBox();
        const jitnodes::Matrix2D view = cameras::view(camera, double(box.w), double(box.h));
        const auto [x, y] = view.inverse().apply(double(event.view.x) - box.x, double(event.view.y) - box.y);
        const std::optional<double> depth = document.depthSeenAt(ref, BLPoint(x, y), kTolerance / view.scaleX());
        const double distance = (std::max)(camera.distance + depth.value_or(0.0), 0.0);
        try {
            document.focusCameraAt(ref, distance);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return true;
        }
        std::string text = "Focus at " + sizetext::format(document, distance) + (depth ? "" : ", the artboard");
        if (!camera.focus.on()) {
            text += ". Everything is sharp until the camera's aperture is above 0 (Node panel)";
        }
        context_.say(text);
        return true;
    }

    std::optional<CursorKind> FocusTool::cursorAt(const ToolEvent& event) const {
        return context_.canvas.isCameraView() && inPicture(event.view) ? std::optional<CursorKind>(CursorKind::Cross) : std::nullopt;
    }

}
