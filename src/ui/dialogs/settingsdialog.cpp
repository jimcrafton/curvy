#include "curvy/ui/dialogs/settingsdialog.h"

#include "curvy/ui/dialogs/settingsdialogsession.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/dialogs.h>

namespace curvy {

    using namespace newui;

    bool settingsdialog::run(Frame& owner, Settings& settings, const std::function<void(const Settings&)>& apply,
                             const Keyboard* keyboard) {
        Dialog dialog;
        dialog.setName("settings");
        if (!Bundle::instance().loadDialog(dialog)) {
            return false;
        }
        const Settings original = settings;
        Settings working = settings;
        settingsdialog::Session session(dialog.rootView(), working, apply);
        const KeyMap originalKeys = keyboard != nullptr ? keyboard->keys : KeyMap();
        KeyMap workingKeys = originalKeys;
        if (keyboard != nullptr) {
            session.setKeyboard(keyboard->commands, workingKeys, keyboard->tree, [&] { keyboard->apply(workingKeys); });
        }
        session.wire([&dialog](DialogResult result) { dialog.close(result); });
        session.start();
#ifdef CURVY_GUI_AUTOMATION
        dialog.rootView().setName("settingsRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(dialog.rootView());   // so a GUI test can reach the dialog's views while it is open
#endif
        if (dialog.showModal(&owner) != DialogResult::Ok) {
            apply(original);
            if (keyboard != nullptr) {
                keyboard->apply(originalKeys);
            }
            return false;
        }
        settings = working;
        if (keyboard != nullptr) {
            keyboard->keys = workingKeys;
        }
        return true;
    }

}
