#pragma once

#include "curvy/ui/timeline/animlayerlist.h"
#include "curvy/ui/workspace/panel.h"

#include <newui/geometry.h>
#include <newui/subview.h>

namespace curvy {

    // The "Anim Layers" panel of the right dock (AN-19, layout C; docs/mockups/animLayersPanel.html): the layer list (AnimLayerList) in
    // the panel's body. Collapsed by default; the Animate workspace shows it, Draw hides it (AnimLayersController).
    // @reflect ignore=true
    class AnimLayersPanel : public Panel {
    public:
        explicit AnimLayersPanel(SketchDocument& document);

        AnimLayerList& list() { return *list_; }
        // Shows the table again and asks for the height the rows need.
        void refresh();

    private:
        void layoutList();

        AnimLayerList* list_ = nullptr;
    };

    // The popup of the timeline bar's layer chooser: the same list in a card over the canvas, just above the bar. The canvas owns it; it
    // starts hidden. A choice of a layer, Esc or a press outside it closes it (AnimLayersController).
    // @reflect ignore=true
    class AnimLayersCard : public newui::SubView {
    public:
        static constexpr float kWidth = 340.0f;

        explicit AnimLayersCard(SketchDocument& document);

        AnimLayerList& list() { return *list_; }
        // Opens it with its bottom left at `bottomLeft` (the parent's coordinates), kept inside the parent.
        void open(const newui::Point& bottomLeft);
        void close();
        bool isOpen() const { return open_; }
        // Whether a point of the parent's coordinates lies on the open card.
        bool contains(const newui::Point& pt) const;
        // Shows the table again, keeping the bottom edge where it is.
        void refresh();
        void paint(BLContext& ctx) override;

    private:
        AnimLayerList* list_ = nullptr;
        newui::Point bottomLeft_;
        bool open_ = false;
    };

}
