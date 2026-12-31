#pragma once

#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/runloop.h>

namespace curvy {

    class EffectsPanel;
    class PanelsController;
    class PreviewView;

    // EX-27: the view.cameraEffects command, the Effects panel's Add menu and messages, and how Camera view and the Preview
    // are drawn while something moves and once it stopped (Settings::viewRenderer; Camera view at half size when it is slow to draw). Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class EffectsController : public newui::Controller {
    public:
        EffectsController(WorkspaceContext& context, CommandsController& commands, PanelsController& panels, EffectsPanel& panel, PreviewView& preview);

        void registerCommands();
        // The document was opened, made or replaced, which fires no graph change: the panel follows it.
        void documentShown();
        // Whether Camera view sends the picture through the effects (CanvasView::setEffectsShown). A view setting: the graph stays as it is.
        void showEffects(bool shown);
        // Settings::viewRenderer or the render node's `renderer` may have changed without a graph change.
        void renderNodeChanged();

    protected:
        void beforeDestruction() override;

    private:
        void stopTimer();
        void timeMoved();
        // Something moves: Camera view and the Preview are drawn in 8 bits, and Camera view at half size when `half`, until it has been still for
        // kSettle.
        void moving(bool half);
        void settled();
        // What the views are drawn in once nothing moves.
        RenderPixels stillPixels() const;

        WorkspaceContext& context_;
        CommandsController& commands_;
        PanelsController& panels_;
        EffectsPanel& panel_;
        PreviewView& preview_;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
    };

}
