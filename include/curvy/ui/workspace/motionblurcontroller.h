#pragma once

#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>

namespace curvy {

    // EX-33: the view.previewMotionBlur command. It draws the current frame of Camera view with the active camera's motion blur once, as a
    // background task on a copy of the graph, and hands the picture to the canvas; the time moving, an edit, another camera or leaving Camera
    // view ends it. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class MotionBlurController : public newui::Controller {
    public:
        MotionBlurController(WorkspaceContext& context, CommandsController& commands);

        void registerCommands();
        // The document was opened, made or replaced, which fires no graph change.
        void documentShown() { end(); }
        // Draws the picture and shows it when it is done.
        void preview();
        // Goes back to the plain picture, and stops a picture being drawn.
        void end();
        // A picture is being drawn or shown.
        bool active() const { return task_ != 0 || context_.canvas.exposure() != nullptr; }

    protected:
        void beforeDestruction() override;

    private:
        WorkspaceContext& context_;
        CommandsController& commands_;
        int task_ = 0;   // the running or queued task; 0: none
    };

}
