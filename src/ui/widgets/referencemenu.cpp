#include "curvy/ui/widgets/referencemenu.h"

#include "curvy/base/utf8.h"

#include <newui/clipboardmgr.h>
#include <newui/menus.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

namespace curvy {

    using namespace newui;

    void showReferenceMenu(View& over, const ReferenceMenu& menu) {
        RootView* root = over.rootView();
        if (root == nullptr || root->windowHandle() == nullptr) {
            return;
        }
        MenuItem* items = over.createOwned<MenuItem>();
        const auto add = [items](const std::string& text, bool enabled, const std::function<void()>& run) {
            MenuItem* item = items->addChild(new MenuItem(text));
            item->state().setEnabled(enabled);
            item->onClick += [run](MenuItem&) {
                if (run) {
                    run();
                }
                return SyncReturn::Handled;
            };
        };
        add("Copy reference", true, menu.copy);
        add("Paste reference", menu.canPaste, menu.paste);
        add("Paste reference (absolute)", menu.canPaste, menu.pasteAbsolute);
        const Point at = UIInputManager::instance().pointerScreenPosition();
        ContextMenu popup;
        popup.show(root->windowHandle(), *items, int(at.x), int(at.y));
        items->free();
    }

    std::string systemClipboardText() {
        std::u16string wide;
        if (!ClipboardManager::getText(wide)) {
            return {};
        }
        return utf16ToUtf8(wide);
    }

    void setSystemClipboardText(const std::string& text) { ClipboardManager::setText(utf8ToUtf16(text)); }

}
