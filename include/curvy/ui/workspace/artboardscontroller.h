#pragma once

#include "curvy/ui/panels/documentpanel.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <blend2d/blend2d.h>

#include <functional>
#include <string>

namespace curvy {

    class SelectionModel;

    // EX-22: the artboard commands (doc.newArtboard, artboard.*) and the Document panel's artboard list. artboard.* act on the selected
    // artboard, else on the active one. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class ArtboardsController : public newui::Controller {
    public:
        ArtboardsController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, RingsController& rings,
                            SettingsController& settings, DocumentPanel& panel);

        void registerCommands();

        // What artboard.* act on.
        NodeRef target() const;
        // Selects it and makes it the active one.
        void choose(const NodeRef& artboard);
        // A new artboard of that size (points) centred on the point the ring opened at, else on the pointer, moved right past the ones it
        // would overlap; chosen, and all artboards are fitted when it does not show whole.
        void create(double width, double height, const std::string& name = std::string());
        // The New Artboard dialog.
        void createCustom();
        void duplicate();
        void remove();
        // White, transparent, dark, and white again.
        void nextBackground();
        void setMoveArtwork(bool on);

        // The Document panel should show its Document tab (a rename happens in its list).
        newui::Delegate<ArtboardsController> onListRequested;
        // The rename field no longer needs the keyboard.
        newui::Delegate<ArtboardsController> onFocusReleased;

    private:
        // Runs an edit of target(), saying `done` or why it was refused.
        void edit(const std::string& done, const std::function<void(const NodeRef&)>& change);
        void showWhole(const NodeRef& artboard);
        BLRect targetRect() const;   // the default page without an artboard

        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
        RingsController& rings_;
        SettingsController& settingsController_;
        DocumentPanel& panel_;
    };

}
