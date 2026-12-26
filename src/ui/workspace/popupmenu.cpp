#include "curvy/ui/workspace/popupmenu.h"

#include <newui/frame.h>
#include <newui/menus.h>

namespace curvy {

    using namespace newui;

    void popupMenu(Frame& frame, const std::vector<PanelMenuEntry>& entries, const Point& screen) {
        const NativeWindowHandle owner = frame.frameHandle();
        if (owner == nullptr) {
            return;
        }
        MenuItem* menu = frame.createOwned<MenuItem>();
        for (const PanelMenuEntry& entry : entries) {
            if (entry.separator) {
                menu->addChild(MenuItem::Separator());
                continue;
            }
            MenuItem* item = menu->addChild(new MenuItem(entry.text));
            item->setChecked(entry.checked);
            if (!entry.shortcut.empty()) {
                item->setShortcutText(entry.shortcut);
            }
            item->onClick += [run = entry.run](MenuItem&) {
                if (run) {
                    run();
                }
                return SyncReturn::Handled;
            };
        }
        ContextMenu context;
        context.show(owner, *menu, int(screen.x), int(screen.y));
        menu->free();
    }

}
