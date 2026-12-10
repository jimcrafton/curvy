#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/geometry.h>

#include <string>

namespace curvy {

    // The field a typed measurement is entered in over its size label on the canvas (the Select tool's dimensions, the trace dimension
    // tool's figures). It opens over the label with the value selected and the key focus; Enter raises onCommit with the text, Esc or the
    // focus going elsewhere closes it and raises onClosed. A child of the canvas, made on first use and kept hidden between edits.
    // @reflect ignore=true
    class DimensionField : public newui::TextField {
    public:
        explicit DimensionField(const std::string& name);

        // Shows `text` selected, over `label` (in the canvas's own pixels), and takes the key focus.
        void open(const std::string& text, const newui::Rect& label);
        // Hides the field without raising anything.
        void close();
        bool isOpen() const { return open_; }

        newui::Delegate<DimensionField, const std::string&> onCommit;
        newui::Delegate<DimensionField> onClosed;

    private:
        void dismiss();

        bool open_ = false;
    };

}
