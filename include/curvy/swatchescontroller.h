#pragma once

#include "curvy/documentpanel.h"
#include "curvy/graphcontroller.h"
#include "curvy/panelscontroller.h"
#include "curvy/swatchestab.h"
#include "curvy/swatchpalettecontroller.h"
#include "curvy/workspacecontext.h"

#include <newui/componentref.h>
#include <newui/controllers.h>

#include <memory>
#include <vector>

namespace curvy {

    // Swatches and palettes: the Swatches tab of the Document panel, and what its menus and those of the Node panel's colour card ask of the
    // workspace (the file dialogs, and the selection). Owned by the root view; whoever owns what it is given frees it first. It needs the
    // panels, so it is built after them and goes before them.
    // @reflect ignore=true
    class SwatchesController : public newui::Controller {
    public:
        SwatchesController(WorkspaceContext& context, GraphController& graph, PanelsController& panels, DocumentPanel& documentPanel);

        SwatchesTab& tab() { return *tab_; }

    private:
        void wireTab();
        void wireActions(SwatchPaletteController& swatches);
        // "Use as fill" in the Swatches tab: the selected shape's fill takes the swatch's colour (one undo step).
        void applyToSelection(const Swatch& swatch);
        void importPalette();
        void paletteFromImage();
        void selectColorUsers(const std::vector<NodeRef>& users);

        WorkspaceContext& context_;
        GraphController& graph_;
        PanelsController& panels_;
        newui::ComponentRef<DocumentPanel> documentPanel_;
        std::unique_ptr<SwatchesTab> tab_;   // its views belong to the Document panel; it listens to the document
    };

}
