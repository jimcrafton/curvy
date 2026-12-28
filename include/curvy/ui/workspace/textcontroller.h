#pragma once

#include "curvy/document/selectionmodel.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy {

    class CanvasInputController;
    class SettingsController;

    // The text commands (TX-13): what the text ring runs on the selected texts, and the two canvas aids for texts (the kerning ticks and the
    // typography guides). Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class TextController : public newui::Controller {
    public:
        TextController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, CanvasInputController& input,
                       SettingsController& settings);

        void registerCommands();
        // The commands that animate a text, for a menu.
        static const std::vector<std::string>& animationCommands();

        // text.font: the font card is wanted for these texts.
        newui::Delegate<TextController, const std::vector<NodeRef>&> onFontRequested;

    private:
        std::vector<NodeRef> texts() const;
        // Runs `change` on the selected texts, once typing has ended, and says its answer or why it was refused.
        void act(const std::function<std::string(const std::vector<NodeRef>&)>& change);
        void edit();
        std::string nextStyle(const std::vector<NodeRef>& texts);
        std::string nextAlignment(const std::vector<NodeRef>& texts);
        std::string nextFill(const std::vector<NodeRef>& texts);
        // Detaches the path texts; when there are none, puts each on the curve also selected, else on the nearest without a text.
        std::string toggleOnPath(const std::vector<NodeRef>& texts);
        std::string animate(const std::vector<NodeRef>& texts, const std::string& preset, const std::string& label);
        void toggleView(const char* id, const char* title, const char* said, bool Settings::* setting);

        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
        CanvasInputController& input_;
        SettingsController& settings_;
    };

}
