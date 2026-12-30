#include "curvy/ui/workspace/popupmenu.h"

#include <newui/frame.h>
#include <newui/menus.h>

namespace curvy {

    using namespace newui;

    namespace {

        void addEntries(MenuItem& menu, const std::vector<PanelMenuEntry>& entries) {
            for (const PanelMenuEntry& entry : entries) {
                if (entry.separator) {
                    menu.addChild(MenuItem::Separator());
                    continue;
                }
                MenuItem* item = menu.addChild(new MenuItem(entry.text));
                item->setChecked(entry.checked);
                item->state().setEnabled(entry.enabled);
                if (!entry.shortcut.empty()) {
                    item->setShortcutText(entry.shortcut);
                }
                if (!entry.children.empty()) {
                    addEntries(*item, entry.children);
                    continue;
                }
                item->onClick += [run = entry.run](MenuItem&) {
                    if (run) {
                        run();
                    }
                    return SyncReturn::Handled;
                };
            }
        }

    }

    void popupMenu(Frame& frame, const std::vector<PanelMenuEntry>& entries, const Point& screen) {
        const NativeWindowHandle owner = frame.frameHandle();
        if (owner == nullptr) {
            return;
        }
        MenuItem* menu = frame.createOwned<MenuItem>();
        addEntries(*menu, entries);
        ContextMenu context;
        context.show(owner, *menu, int(screen.x), int(screen.y));
        menu->free();
    }

}
