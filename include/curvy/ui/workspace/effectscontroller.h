#pragma once

#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/runloop.h>

namespace curvy {

    class EffectsPanel;
    class PanelsController;

    // EX-27: the view.cameraEffects command, the Effects panel's Add menu and messages, and the half size Camera view draws the effects at
    // while the time moves. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class EffectsController : public newui::Controller {
    public:
        EffectsController(WorkspaceContext& context, CommandsController& commands, PanelsController& panels, EffectsPanel& panel);

        void registerCommands();
        // The document was opened, made or replaced, which fires no graph change: the panel follows it.
        void documentShown();
        // Whether Camera view sends the picture through the effects (CanvasView::setEffectsShown). A view setting: the graph stays as it is.
        void showEffects(bool shown);

    protected:
        void beforeDestruction() override;

    private:
        void stopTimer();
        void timeMoved();

        WorkspaceContext& context_;
        CommandsController& commands_;
        PanelsController& panels_;
        EffectsPanel& panel_;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
    };

}
