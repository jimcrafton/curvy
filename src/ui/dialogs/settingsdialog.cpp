#include "curvy/ui/dialogs/settingsdialog.h"

#include "curvy/ui/dialogs/settingsdialogsession.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/dialogs.h>

#include <optional>

namespace curvy {

    using namespace newui;

    namespace {

        // Asks for a file to import (save false) or export to; `path` is "" when the user cancels.
        void chooseFile(Dialog& dialog, bool save, std::string& path, const std::string& what, const std::string& filter, const std::string& defaultName) {
            FileDialogOptions options;
            options.title = (save ? "Export " : "Import ") + what;
            options.defaultFileName = defaultName;
            options.defaultExtension = "json5";
            options.filters.push_back({filter, "*.json5"});
            options.filters.push_back({"All Files", "*.*"});
            if (!(save ? Dialog::showSaveFile(dialog.dialogHandle(), options, path) : Dialog::showOpenFile(dialog.dialogHandle(), options, path))) {
                path.clear();
            }
        }

    }

    bool settingsdialog::run(Frame& owner, Settings& settings, const std::function<void(const Settings&)>& apply,
                             const Keyboard* keyboard, const Rings* rings, const Scrubs* scrubs) {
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
        const RingSet originalRings = rings != nullptr ? rings->rings : RingSet();
        RingSet workingRings = originalRings;
        bool openDesigner = false;
        if (rings != nullptr) {
            session.setRings(
                rings->commands, workingRings, [&] { rings->apply(workingRings); },
                [&] {
                    openDesigner = true;
                    dialog.close(DialogResult::Ok);
                },
                [&dialog](bool save, std::string& path) { chooseFile(dialog, save, path, "ring file", "Ring files", "rings.json5"); });
        }
        std::optional<ScrubSet> originalScrubs;
        std::optional<ScrubSet> workingScrubs;
        bool openScrubDesigner = false;
        if (scrubs != nullptr) {
            originalScrubs.emplace(scrubs->scrubs);
            workingScrubs.emplace(scrubs->scrubs);
            session.setScrubs(
                *workingScrubs, [&] { scrubs->apply(*workingScrubs); },
                [&] {
                    openScrubDesigner = true;
                    dialog.close(DialogResult::Ok);
                },
                [&dialog](bool save, std::string& path) { chooseFile(dialog, save, path, "scrub file", "Scrub files", "scrubs.json5"); });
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
            if (rings != nullptr) {
                rings->apply(originalRings);
            }
            if (scrubs != nullptr) {
                scrubs->apply(*originalScrubs);
            }
            return false;
        }
        settings = working;
        if (keyboard != nullptr) {
            keyboard->keys = workingKeys;
        }
        if (rings != nullptr) {
            rings->rings = workingRings;
            if (openDesigner) {
                rings->openDesigner();
            }
        }
        if (scrubs != nullptr) {
            scrubs->scrubs = *workingScrubs;
            if (openScrubDesigner) {
                scrubs->openDesigner();
            }
        }
        return true;
    }

}
