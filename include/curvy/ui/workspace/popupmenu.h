#pragma once

#include <newui/geometry.h>

#include <functional>
#include <string>
#include <vector>

namespace newui {
    class Frame;
}

namespace curvy {

    // One line of a popup menu (the top bar's View, Panels and Scripts menus, the panel, swatch, asset and ring menus).
    // @reflect ignore=true
    struct PanelMenuEntry {
        std::string text;
        bool checked = false;
        bool separator = false;
        std::function<void()> run;
        std::string shortcut;   // shown right-aligned ("Tab"); display only
        std::string command;    // the registered command the line runs, "" for a line that is not one (a script file)
        bool enabled = true;    // false: grey
        std::vector<PanelMenuEntry> children;   // not empty: the line opens these as a submenu and runs nothing
    };

    // Shows the entries as a native popup over the frame (which owns the menu while it is up) at the screen point; blocks until a line ran
    // or the menu was dismissed. Does nothing for a frame without a window.
    void popupMenu(newui::Frame& frame, const std::vector<PanelMenuEntry>& entries, const newui::Point& screen);

}
