#include "curvy/ui/workspace/motionblurcontroller.h"

#include "curvy/document/motionblur.h"
#include "curvy/document/pagecopy.h"
#include "curvy/ui/canvas/canvasview.h"

#include <exception>
#include <memory>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {

        // What the task works on, and what it made.
        struct Work {
            std::unique_ptr<jitnodes::Network> graph;
            motionblur::Shot shot;
            CameraShutter shutter;
            motionblur::Exposure exposure;
        };

    }

    MotionBlurController::MotionBlurController(WorkspaceContext& context, CommandsController& commands) : context_(context), commands_(commands) {
        connect(context_.document.onTimeMoved, [this](GraphDocument&) {
            end();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            // A load changes the graph on its worker thread with the document locked; documentShown follows it.
            if (!context_.document.isLocked()) {
                end();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.document.onActiveCameraChanged, [this](SketchDocument&) {
            end();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.canvas.onCameraViewChanged, [this](CanvasView&) {
            end();
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void MotionBlurController::beforeDestruction() {
        context_.tasks.forget(this);
        Controller::beforeDestruction();
    }

    void MotionBlurController::end() {
        if (task_ != 0) {
            const int id = task_;
            task_ = 0;
            context_.tasks.cancel(id);
        }
        context_.canvas.setExposure(nullptr);
    }

    void MotionBlurController::preview() {
        SketchDocument& document = context_.document;
        CanvasView& canvas = context_.canvas;
        if (document.isLocked() || !canvas.isCameraView()) {
            return;
        }
        end();
        const Camera camera = document.camera(document.activeCamera());
        if (!camera.shutter.blurs()) {
            context_.model.say(camera.shutter.on ? "The camera's shutter is 0, so nothing is blurred"
                                                 : "The camera's motion blur is off: turn motionBlur on in the Node panel");
            return;
        }
        const auto work = std::make_shared<Work>();
        const BLRectI box = canvas.cameraViewBox();
        work->shutter = camera.shutter;
        work->shot.render = document.rendererNode();
        work->shot.camera = camera.node;
        work->shot.width = box.w;
        work->shot.height = box.h;
        work->shot.pixels = canvas.cameraPixels();
        work->shot.displayed = true;
        canvas.isolatedUid.syncCallFirst(canvas, work->shot.isolated);
        try {
            work->graph = copyGraphOf(document);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Cannot preview motion blur: ") + problem.what());
            return;
        }
        work->graph->setTime(document.time());

        const std::string label = "Motion blur, " + std::to_string(camera.shutter.samples) + " samples";
        task_ = context_.tasks.enqueue("motionBlur", label,
                                       [work](TaskProgress& progress) {
                                           TaskResult result;
                                           work->exposure = motionblur::expose(*work->graph, work->shot, work->shutter, [&progress](int done, int total) {
                                               progress.set(float(done) / float(total));
                                               return !progress.cancelled();
                                           });
                                           if (work->exposure.picture == nullptr) {
                                               result.state = TaskState::cancelled;
                                           }
                                           return result;
                                       },
                                       [this, work](const TaskInfo& info) {
                                           if (info.id != task_) {
                                               return;   // ended while it was drawn
                                           }
                                           task_ = 0;
                                           if (info.state == TaskState::done) {
                                               context_.canvas.setExposure(work->exposure.picture, work->shot.isolated);
                                               context_.model.say(work->exposure.drawn > 1
                                                                      ? "The frame with motion blur; moving the time or an edit shows the plain picture again"
                                                                      : "Nothing moves while the shutter is open, so motion blur changes nothing in this frame");
                                               return;
                                           }
                                           context_.model.say(info.state == TaskState::failed ? "Cannot preview motion blur: " + info.message
                                                                                              : "Motion blur cancelled");
                                       },
                                       this);
        context_.model.say(context_.tasks.pending() > 1 ? label + " - queued" : label);
    }

    void MotionBlurController::registerCommands() {
        CommandRegistry::Entry& entry = commands_.add(*this, "view.previewMotionBlur", "Preview motion blur", "Cameras", [this] {
            if (active()) {
                end();
                context_.model.say("The plain picture");
            } else {
                preview();
            }
        });
        entry.enabled = [this] { return context_.model.documentOpen() && context_.canvas.isCameraView(); };
        entry.checked = [this] { return context_.model.documentOpen() && active(); };
    }

}
