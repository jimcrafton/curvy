#include "curvy/ui/tools/tooloptionsview.h"

#include "curvy/ui/workspace/theme.h"

#include <newui/controls.h>

namespace curvy {

    using namespace newui;

    ToolOptionsView::ToolOptionsView() {
        setName("ToolOptionsView");
        setVisible(true);
    }

    void ToolOptionsView::paintBody(View& view) {
        const Theme& theme = Theme::current();
        if (auto* label = dynamic_cast<Label*>(&view)) {
            label->setTextColor(BLRgba32(Theme::argb(theme.textMuted)));
        } else if (dynamic_cast<TextField*>(&view) != nullptr) {
            view.style().setBackgroundColor(Color(Theme::argb(theme.bgApp), true));
        }
        for (SubView* child : view.childViews()) {
            paintBody(*child);
        }
    }

    void ToolOptionsView::themeChanged() {
        SubView::themeChanged();
        const Theme& theme = Theme::current();
        if (View* card = findView("optionsCard")) {
            card->style().setBackgroundColor(Color(Theme::argb(theme.bgSurface, 0xF2), true));
            card->style().setBorderFill(Color(Theme::argb(theme.border), true));
        }
        if (View* head = findView("optionsHead")) {
            head->style().setBackgroundColor(Color(Theme::argb(theme.slot, 0xF2), true));
        }
        if (auto* title = dynamic_cast<Label*>(findView("optionsTitle"))) {
            title->setTextColor(BLRgba32(Theme::argb(theme.textPrimary)));
        }
        if (auto* note = dynamic_cast<Label*>(findView("optionsNote"))) {
            note->setTextColor(BLRgba32(Theme::argb(theme.accent)));
        }
        if (View* body = findView("optionsBody")) {
            paintBody(*body);
        }
    }

}
