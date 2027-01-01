#pragma once

#include "curvy/document/graphdocument.h"
#include "curvy/ui/swatches/gradientbar.h"
#include "curvy/ui/widgets/keydiamond.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <optional>
#include <string>

namespace curvy {

    // The Node panel's section for how a fill or stroke node is painted (docs/mockups/nodePanelGradient.html,
    // Resources/nodePanelGradient.newui): the kind, and for a gradient its stops: the bar, their key, and the selected one's colour and offset.
    // The gradient's other numbers are ordinary rows of the panel. Every change is one undo step.
    // @reflect ignore=true
    class GradientSection : public newui::SubView {
    public:
        // Throws std::runtime_error when Resources/nodePanelGradient.newui does not load.
        GradientSection();

        // Shows this node of the graph; the section hides when it is no fill or stroke.
        void show(GraphDocument& graph, const NodeRef& node);
        // The stops at another time.
        void followTime();
        // Whether what is shown is a gradient.
        bool gradientShown() const { return isVisible() && barRow_->isVisible(); }

        void chooseKind(Gradient::Kind kind);
        GradientBar& bar() { return *bar_; }
        // The selected stop.
        const GradientStop& stop() const { return bar_->stops().at(bar_->selected()); }
        // Its colour; it no longer follows a swatch. Without an undo step: for the colour card's drag.
        void setStopColorLive(const newui::Color& color);
        // As typed: a colour (#RRGGBB, #RRGGBBAA), an offset in percent. One undo step; a text that is neither is refused.
        void setStopColor(const std::string& text);
        void setStopOffset(const std::string& text);
        std::string stopColorText() const;
        std::string stopOffsetText() const;
        void removeStop() { bar_->removeSelected(); }
        // Keys the stops at the current time, or takes that key away.
        void toggleKey();
        KeyDiamond& key() { return *key_; }
        newui::DropDownList& kindList() { return *kind_; }
        newui::View& swatch() { return *swatch_; }

        newui::Delegate<GradientSection> onEdited;
        newui::Delegate<GradientSection, const std::string&> onRefused;
        // The swatch was clicked: the owner opens a colour card for the selected stop.
        newui::Delegate<GradientSection> onColourRequested;
        // Another stop is the selected one, or it changed.
        newui::Delegate<GradientSection> onStopShown;

    private:
        bool valid() const;
        void showStop();
        void writeStops(const Gradient::Stops& stops);
        void commitStops(const Gradient::Stops& stops, const std::string& what);
        void fitHeight();

        GraphDocument* graph_ = nullptr;
        NodeRef node_;
        std::optional<jitnodes::GraphSnapshot> before_;
        bool changed_ = false;
        bool filling_ = false;
        newui::SubView* content_ = nullptr;
        newui::View* barRow_ = nullptr;
        newui::View* stopRow_ = nullptr;
        newui::DropDownList* kind_ = nullptr;
        KeyDiamond* key_ = nullptr;
        GradientBar* bar_ = nullptr;
        newui::View* swatch_ = nullptr;
        newui::TextField* color_ = nullptr;
        newui::TextField* offset_ = nullptr;
        newui::Button* delete_ = nullptr;
    };

}
