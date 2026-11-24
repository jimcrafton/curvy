#pragma once

#include <newui/subview.h>

namespace curvy {

    // The root of the tool options card (Resources/toolOptionsCard.newui). It holds the card's theme colours: the surface, the head bar, the title
    // and the note, and in the body the muted row labels and the field backgrounds. newui calls themeChanged() on every view when the theme
    // changes; ToolOptionsCard calls it once after it has made the rows.

    // @reflect category=basic
    class ToolOptionsView : public newui::SubView {
    public:
        // Declared (not implicit) so reflectgen registers it - a .newui load builds one through it.
        ToolOptionsView();
        ~ToolOptionsView() override = default;

        void themeChanged() override;

    private:
        static void paintBody(newui::View& view);
    };

}
