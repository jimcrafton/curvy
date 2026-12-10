#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/geometry.h>
#include <newui/subview.h>

#include <vector>

namespace curvy {

    // One cell of the picker: the setup box of one kind (1..3 points) and variant (1..3) in its perspective, like the picture in the reference
    // drawing. The picture is an SVG file (Resources/perspective/setup_<kind>_<variant>.svg, drawn from the same geometry as PerspectiveGizmo and
    // edited by hand from here on). Presses on it are the picker's choice.
    // @reflect ignore=true
    class PerspectiveThumb : public newui::SubView {
    public:
        PerspectiveThumb(int kind, int variant);

        int kind() const { return kind_; }
        int variant() const { return variant_; }
        void paint(BLContext& ctx) override;

    private:
        int kind_;
        int variant_;
        BLImage image_;   // Resources/perspective/setup_<kind>_<variant>.svg, rasterized on first paint
    };

    // The card the Perspective tool shows while the rig has no points, and again from its options ("Choose type..."): nine setups, a column per
    // point count and a row per variant (docs/perspective-setup.md). The frame is Resources/perspectivePicker.newui (from
    // docs/mockups/perspectivePicker.html); the cells are PerspectiveThumb views put into its pick_<kind>_<variant> placeholders. A press on a cell
    // closes the card and raises onPicked; Esc or a press outside closes it too (CanvasInputController).
    //
    // The card is a view: it loads its content as its own child and belongs to the view it is added to (the canvas), starting hidden.
    // @reflect ignore=true
    class PerspectivePicker : public newui::SubView {
    public:
        PerspectivePicker();

        // Opens the card centred in its parent; nothing happens without a parent.
        void show();
        void close();
        bool isOpen() const { return open_; }
        // Whether a point of the parent's coordinates lies on the open card.
        bool contains(const newui::Point& pt) const;
        // The cell of a setup, for the checks and automation.
        newui::View* cell(int kind, int variant) const;
        // Chooses a setup as a press on its cell would.
        void pick(int kind, int variant);

        // A setup was chosen (the card is already closed): the kind (1..3 points) and the variant (1..3).
        newui::Delegate<PerspectivePicker, int, int> onPicked;
        // The close button was pressed: the host puts focus back on the canvas.
        newui::Delegate<PerspectivePicker> onDismissed;

    private:
        newui::SubView* content_ = nullptr;
        std::vector<PerspectiveThumb*> cells_;
        bool open_ = false;
    };

}
