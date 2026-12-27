#pragma once

#include "curvy/ui/workspace/panel.h"
#include "curvy/ui/panels/artboardlist.h"
#include "curvy/ui/panels/fontstab.h"
#include "curvy/ui/panels/metadatatab.h"
#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/subview.h>

#include <string>
#include <vector>

namespace curvy {

    // The Document panel of the right dock (docs/mockups/dockPanels.html): a Panel (the chrome) whose body is a TabControl with a Document tab (name,
    // active artboard's size in the document's unit, colour mode, the units, which can be changed here, and the ArtboardList), a Swatches tab, which is empty until the owner puts a SwatchesTab into swatchPage() (and keeps it no longer than the
    // document), a Metadata tab (MetadataTab, docs/io-plan.md MD-2) and a Fonts tab (FontsTab). A Library tab comes later. It is only the view.
    // @reflect ignore=true
    class DocumentPanel : public Panel {
    public:
        explicit DocumentPanel(SketchDocument& document);

        // Reads the document again (after New or Open, which change it without telling the panel).
        void refresh();

        newui::TabControl& tabs() { return *tabs_; }
        // The page of the Swatches tab, for the owner's SwatchesTab.
        newui::SubView& swatchPage() { return *swatchPage_; }
        MetadataTab& metadata() { return *metadata_; }
        FontsTab& fonts() { return *fonts_; }
        ArtboardList& artboards() { return *artboards_; }
        std::string nameText() const;
        std::string pageText() const;

        // Called with the size of the Swatches page whenever the panel is laid out, and when that tab is chosen.
        newui::Delegate<DocumentPanel, float, float> layoutSwatches;
        // How tall the Swatches content wants to be (the owner's SwatchesTab knows it). The panel asks for that much height while that tab shows, up to a
        // limit, and the page scrolls beyond it. Nobody answers: the Document tab's height.
        newui::Delegate<DocumentPanel, float&> swatchesContentHeight;
        // Sets the panel's preferred height for the tab that shows (a no-op once the user has resized the panel). Call it when the content's height changed.
        void fitHeight();
        newui::Delegate<DocumentPanel> swatchesShown;

    private:
        void layoutParts();
        // Narrows the tab headers evenly when they are wider than the panel together.
        void fitTabs(float width);
        void showPage();
        // The artboard list and the page's size again, as the document has them.
        void showArtboards();

        SketchDocument& document_;
        ArtboardList* artboards_ = nullptr;
        newui::TabControl* tabs_ = nullptr;
        newui::SubView* swatchPage_ = nullptr;
        newui::SubView* metadataPage_ = nullptr;
        MetadataTab* metadata_ = nullptr;
        newui::SubView* fontsPage_ = nullptr;
        FontsTab* fonts_ = nullptr;
        std::vector<float> tabWidths_;   // what each header takes when there is room
        std::vector<newui::Label*> rows_;   // caption, value, caption, value, ...
        newui::Label* name_ = nullptr;
        newui::Label* page_ = nullptr;
        newui::Label* mode_ = nullptr;
        newui::DropDownList* lengthUnit_ = nullptr;   // the document's units, edited here
        newui::DropDownList* angleUnit_ = nullptr;
        bool refreshing_ = false;
    };

}
