#pragma once

#include "curvy/document/selectionmodel.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <string>
#include <vector>

namespace curvy {

    // DG-53: what is done to the images selected (image.replace, image.relink, image.embed). Placing pictures is DocumentsController's. Owned by
    // the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class ImagesController : public newui::Controller {
    public:
        ImagesController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands);

        void registerCommands();
        std::vector<NodeRef> selected();

        // Shows the picture of `file` in the images selected, embedded, or linked in those that link to theirs. Empty: asks for the file.
        void replace(const std::string& file = std::string());
        // The linked file the first image selected misses is `file` now, for every image that links to it. Empty: asks.
        void relink(const std::string& file = std::string());
        // Takes the linked files of the images selected into the document.
        void embed();

        newui::Delegate<ImagesController> onEdited;

    private:
        std::string askPicture(const std::string& title);

        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
    };

}
