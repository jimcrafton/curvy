#pragma once

#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/services/settings.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/frame.h>
#include <newui/runloop.h>

#include <string>

namespace curvy {

    class CanvasInputController;
    class RingsController;

    // The session's settings: where they are written, the theme, the Settings dialog and where the window was. Owned by the root view;
    // it is built with the window controller, before the window exists, and whoever owns `settings` frees it first.
    // @reflect ignore=true
    class SettingsController : public newui::Controller {
    public:
        // Settings are written to `path` after each change, and not at all when it is empty.
        SettingsController(newui::Frame& frame, Settings& settings, newui::RunLoop& loop, const std::string& path);

        // Chooses the colour set from the tokens in theme.h; call it before the window is built.
        static void applyTheme(bool dark);
        // Switches a window that is up, and saves the choice.
        void setDarkTheme(bool dark);
        void applyContentBackground();

        // Makes `settings` the current ones: the theme and what depends on it here, the rest through onApplied.
        void apply(const Settings& settings);
        // The Settings dialog: every change shows in the workspace at once; OK keeps and saves them, Cancel puts the old ones back. Without
        // `rings` the dialog has no Rings page, without `input` (whose scrub set it edits) no Scrubbing page.
        bool runDialog(CommandsController& commands, WorkspaceModel& model, RingsController* rings = nullptr, CanvasInputController* input = nullptr);

        const std::string& path() const { return path_; }
        void setPath(const std::string& path) { path_ = path; }
        void save() const;
        // Puts the window where the last session left it (when that is still on a screen), maximized if it was; call before the window is
        // created (it sets the Frame's bounds).
        void restoreWindow();
        void saveWindow();

        // dialog.settings
        void registerDialogCommand(CommandsController& commands, WorkspaceModel& model, RingsController* rings = nullptr,
                                   CanvasInputController* input = nullptr);
        // view.theme
        void registerThemeCommand(CommandsController& commands, WorkspaceModel& model);

        // The settings were replaced: whoever shows something that depends on them applies it.
        newui::Delegate<SettingsController> onApplied;
        // The window is about to be saved: whoever keeps state in the settings without telling puts it there now.
        newui::Delegate<SettingsController> onSavingWindow;

    private:
        newui::Frame& frame_;
        Settings& settings_;
        newui::RunLoop& loop_;
        std::string path_;
    };

}
