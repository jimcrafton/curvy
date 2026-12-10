#pragma once

#include "curvy/document/sketchdocument.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/ui/swatches/swatchstrip.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy {

    // Connects a SwatchStrip to the document's palettes: shows them (with the automatic Recent palette first), and turns the strip's requests into
    // document edits, each one undo step. The strip shows the document's active palette, or Recent when that is picked. The colour the "+" tile saves
    // and "Replace with current colour" uses is the one given to setCurrent. A refused edit is reported through onMessage and the strip is read again.
    // Made with createOwned on the view that holds the strip; the document must outlive it.
    // @reflect ignore=true
    class SwatchPaletteController : public newui::Controller {
    public:
        SwatchPaletteController(SketchDocument& document, SwatchStrip& strip);

        // Reads the palettes, the active one and the swatches into the strip again. The document calls this for edits, undo and redo; the owner calls
        // it when the strip is shown (New and Open change the palettes without telling anyone).
        void refresh();
        void setCurrent(const Swatch& color);
        bool showingRecent() const { return recent_; }
        // The swatches the strip shows now.
        const std::vector<Swatch>& shown() const;

        // A swatch was chosen: the owner applies its colour.
        newui::Delegate<SwatchPaletteController, const Swatch&> onUse;
        // Something to tell the user (a refused edit, a swatch saved).
        newui::Delegate<SwatchPaletteController, const std::string&> onMessage;
        // What needs a file dialog or the selection, which the strip's owner has: the palette menu's "Import palette..." and "New palette from image...",
        // and "Select shapes using this" (the nodes of the colour rows that use the swatch).
        newui::Delegate<SwatchPaletteController> onImportPalette;
        newui::Delegate<SwatchPaletteController> onPaletteFromImage;
        newui::Delegate<SwatchPaletteController, const std::vector<NodeRef>&> onSelectUsers;

    private:
        void connectStrip();
        void guarded(const std::function<void()>& edit);
        void say(const std::string& message);

        SketchDocument& document_;
        SwatchStrip& strip_;
        Swatch current_;
        bool recent_ = false;
        bool refreshing_ = false;
    };

}
