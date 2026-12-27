#pragma once

#include "curvy/document/selectionmodel.h"
#include "curvy/ui/panels/fontcard.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <string>
#include <utility>
#include <vector>

namespace curvy {

    class SettingsController;

    // Picks a font for texts with the FontCard (docs/text-plan.md TX-14): the lit font shows on the texts at once and records nothing, the one that
    // is kept is one undo step, and closing the card any other way puts the texts back. Owned by the root view; the card belongs to the canvas.
    // @reflect ignore=true
    class FontsController : public newui::Controller {
    public:
        FontsController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, SettingsController& settings, FontCard& card);

        // Opens the card for these texts (shape objects), beside them.
        void pickFor(const std::vector<NodeRef>& texts);
        // Opens it for every text in this font, those in asset instances left out.
        void replace(const std::string& font);
        // Closes the card and puts the texts back as they were.
        void cancel();
        // Closes the card and forgets the texts: the document they were in is gone.
        void drop();

        // The keyboard is wanted elsewhere again.
        newui::Delegate<FontsController> onFocusReleased;

    protected:
        void beforeDestruction() override;

    private:
        void open(const std::string& title, std::vector<NodeRef> nodes, const std::string& description, const newui::Point& at);
        void preview(const std::string& font);
        void putBack();
        void keep(const std::string& font);
        // The keyboard went elsewhere: to the canvas under the card by a press on the card, which gives it back, or away, which closes the card.
        void followFocus();

        WorkspaceContext& context_;
        SettingsController& settings_;
        FontCard& card_;
        std::vector<std::pair<NodeRef, std::string>> before_;   // the Text nodes the card is open for, with the fonts they had
        std::string description_;
        bool wasModified_ = false;
        std::size_t steps_ = 0;   // the undo stack's depth when the card opened
    };

}
