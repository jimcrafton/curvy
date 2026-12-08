#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/geometry.h>
#include <newui/subview.h>

#include <functional>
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
    // closes the card and calls the callback given to show(); Esc or a press outside closes it too (WorkspaceController).
    // @reflect ignore=true
    class PerspectivePicker {
    public:
        // `parent` is the view the card floats in (the canvas); it is centred there.
        explicit PerspectivePicker(newui::SubView& parent);
        PerspectivePicker(const PerspectivePicker&) = delete;
        PerspectivePicker& operator=(const PerspectivePicker&) = delete;

        void show(std::function<void(int kind, int variant)> onPick);
        void close();
        bool isOpen() const { return open_; }
        bool contains(const newui::Point& pt) const;
        newui::Rect bounds() const { return card_ != nullptr ? card_->bounds() : newui::Rect(); }
        // The cell of a setup, for the checks and automation.
        newui::View* cell(int kind, int variant) const;
        // Chooses a setup as a press on its cell would.
        void pick(int kind, int variant);

        // The close button was pressed: the host puts focus back on the canvas.
        std::function<void()> onDismissed;

    private:
        newui::SubView& parent_;
        newui::SubView* card_ = nullptr;
        std::vector<PerspectiveThumb*> cells_;
        std::function<void(int, int)> onPick_;
        bool open_ = false;
        // Last, so that it goes first: the card's views outlive the picker, which goes with its controller.
        newui::Connections connections_;
    };

}
