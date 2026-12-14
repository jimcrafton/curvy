#pragma once

#include "curvy/services/commandregistry.h"
#include "curvy/services/keymap.h"
#include "curvy/services/ringset.h"
#include "curvy/services/scrubset.h"
#include "curvy/services/settings.h"

#include <newui/frame.h>

#include <functional>

// The settings dialog (Resources/settings.newui, from docs/mockups/settings.html). It edits a copy of the settings and calls `apply` with
// it after every change, so the workspace follows live; Cancel applies the original again. The left toolbar and right-hand boxes toggles
// are the left and right dock areas.
namespace curvy::settingsdialog {

    // What the Keyboard page edits: the commands to list, the key map (changed only when the user presses OK), the context tree for conflict
    // checks, and `apply`, called with the working copy after each edit (and with the original on Cancel) so the app re-binds its Actions live.
    // @reflect ignore=true
    struct Keyboard {
        const CommandRegistry& commands;
        KeyMap& keys;
        const newui::ActionContextTree& tree;
        std::function<void(const KeyMap&)> apply;
    };

    // What the Rings page edits: the rings in use (changed only when the user presses OK), `apply`, called with the working copy after each
    // edit (and with the original on Cancel) so the rings follow live, and `openDesigner`, called after the dialog closed with OK when the
    // page's "Open designer" closed it.
    // @reflect ignore=true
    struct Rings {
        const CommandRegistry& commands;
        RingSet& rings;
        std::function<void(const RingSet&)> apply;
        std::function<void()> openDesigner;
    };

    // What the Scrubbing page edits, as Rings: the scrub set in use (changed only on OK), `apply` with the working copy after each edit (and
    // the original on Cancel), and `openDesigner` after the dialog closed with OK when the page's "Open designer" closed it.
    // @reflect ignore=true
    struct Scrubs {
        ScrubSet& scrubs;
        std::function<void(const ScrubSet&)> apply;
        std::function<void()> openDesigner;
    };

    // True when the user pressed OK (settings then holds the choices); false on Cancel/close or if the file cannot be loaded.
    bool run(newui::Frame& owner, Settings& settings, const std::function<void(const Settings&)>& apply, const Keyboard* keyboard = nullptr,
             const Rings* rings = nullptr, const Scrubs* scrubs = nullptr);

}
