#include "curvy/ui/workspace/effectscontroller.h"

#include "curvy/document/effectnodes.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/panels/effectspanel.h"
#include "curvy/ui/workspace/panelscontroller.h"

#include <chrono>
#include <string>
#include <vector>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr std::chrono::milliseconds kSettle(200);
    }

    EffectsController::EffectsController(WorkspaceContext& context, CommandsController& commands, PanelsController& panels, EffectsPanel& panel)
        : context_(context), commands_(commands), panels_(panels), panel_(panel) {
        connect(panel_.onMessage, [this](EffectsPanel&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(panel_.onAddRequested, [this](EffectsPanel&, const Point& screen) {
            std::vector<PanelMenuEntry> entries;
            for (const EffectType& type : effectTypes()) {
                PanelMenuEntry entry;
                entry.text = type.label;
                entry.run = [this, name = type.type] { panel_.addEffect(name); };
                entries.push_back(entry);
            }
            panels_.presentMenu(entries, screen);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(context_.document.onTimeMoved, [this](GraphDocument&) {
            timeMoved();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.canvas.onEffectsShownChanged, [this](CanvasView& canvas) {
            panel_.setEffectsShown(canvas.effectsShown());
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void EffectsController::beforeDestruction() {
        stopTimer();
        Controller::beforeDestruction();
    }

    void EffectsController::stopTimer() {
        if (timer_ != RunLoop::kInvalidTimerHandle && context_.loop.isRunning()) {
            context_.loop.cancelDelayed(timer_);
        }
        timer_ = RunLoop::kInvalidTimerHandle;
    }

    void EffectsController::timeMoved() {
        CanvasView& canvas = context_.canvas;
        if (!context_.loop.isRunning() || context_.document.isLocked() || !canvas.isCameraView() || !canvas.effectsShown() ||
            context_.document.imageEffects().empty()) {
            return;
        }
        stopTimer();
        canvas.setEffectsDraft(true);
        timer_ = context_.loop.postDelayed(this, kSettle, [this]() {
            timer_ = RunLoop::kInvalidTimerHandle;
            context_.canvas.setEffectsDraft(false);
            return true;
        });
    }

    void EffectsController::documentShown() {
        panel_.refresh();
    }

    void EffectsController::showEffects(bool shown) {
        context_.canvas.setEffectsShown(shown);
        context_.model.say(shown ? "Camera view shows the effects" : "Camera view shows the picture as it is drawn; the Preview and renders keep the effects");
    }

    void EffectsController::registerCommands() {
        CommandRegistry::Entry& entry = commands_.add(*this, "view.cameraEffects", "Effects in Camera view", "Cameras",
                                                      [this] { showEffects(!context_.canvas.effectsShown()); });
        entry.enabled = [this] { return context_.model.documentOpen() && context_.canvas.isCameraView(); };
        entry.checked = [this] { return context_.model.documentOpen() && context_.canvas.effectsShown(); };
    }

}
