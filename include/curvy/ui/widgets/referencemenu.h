#pragma once

#include <newui/view.h>

#include <functional>
#include <string>

namespace curvy {

    // AN-22: what the right-click menu of a number field does: Copy reference, Paste reference, Paste reference (absolute).
    // @reflect ignore=true
    struct ReferenceMenu {
        std::function<void()> copy;
        std::function<void()> paste;
        std::function<void()> pasteAbsolute;
        bool canPaste = false;   // the clipboard holds a reference
    };

    // Shows the menu at the pointer, over the window `over` is in, and runs the chosen action before it returns.
    void showReferenceMenu(newui::View& over, const ReferenceMenu& menu);

    // The system clipboard's text ("" when it holds none), and setting it.
    std::string systemClipboardText();
    void setSystemClipboardText(const std::string& text);

}
