#pragma once

#include <newui/controllers.h>
#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/view.h>

namespace curvy {

    // The UI font for text a view paints itself. `size` is pixels at Regular, 100% and the default text size (an automatic font's
    // size, FontManager::resolveAutomatic()): the text follows the DPI, the user's text size and the control size.
    inline newui::Font uiFont(float size = 12.0f, newui::ControlSize controlSize = newui::ControlSize::Regular, bool bold = false) {
        newui::Font automatic;
        automatic.setSize(size);
        automatic.setBold(bold);
        return newui::FontManager::resolveAutomatic(automatic, controlSize);
    }

    inline newui::Font uiFont(const newui::View& view, float size = 12.0f, bool bold = false) {
        return uiFont(size, view.effectiveControlSize(), bold);
    }

    // The control size of the view a list controller belongs to: a ListItem paints with its controller, not a view. Regular when
    // the controller is not owned by a view.
    inline newui::ControlSize controlSizeOf(const newui::Controller& controller) {
        return controller.ownerControlSize();
    }

    // The height of a row of controls (a field, a button, a list row) at a control size.
    inline float controlRowHeight(newui::ControlSize size) {
        return newui::FontManager::uiFont(size).controlHeight(size);
    }

}
