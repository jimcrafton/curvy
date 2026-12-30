#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <string>

namespace curvy {

    // The bar at the top middle of the canvas while a symbol is edited in place (DG-55, docs/mockups/symbolBar.html, Resources/symbolBar.newui).
    // @reflect ignore=true
    class SymbolBar : public newui::SubView {
    public:
        static constexpr float kWidth = 320.0f;
        static constexpr float kHeight = 34.0f;

        // Throws std::runtime_error when Resources/symbolBar.newui does not load.
        SymbolBar();

        // "Editing symbol <name>" in the middle of the view it lies on; an empty name hides it.
        void show(const std::string& name);
        std::string text() const { return isVisible() ? text_->text() : std::string(); }
        newui::Button& done() { return *done_; }

        newui::Delegate<SymbolBar> onDone;

    private:
        newui::Label* text_ = nullptr;
        newui::Button* done_ = nullptr;
    };

}
