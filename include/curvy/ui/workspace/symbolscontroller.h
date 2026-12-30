#pragma once

#include "curvy/document/selectionmodel.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/geometry.h>

#include <string>

namespace curvy {

    class SymbolBar;
    class SymbolsPanel;

    // DG-55, docs/images-symbols-undo-plan.md: symbol.make, symbol.edit, symbol.done and symbol.detach, what the Symbols panel asks for, and the
    // bar on the canvas while a symbol is edited in place. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class SymbolsController : public newui::Controller {
    public:
        SymbolsController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, SymbolsPanel& panel, SymbolBar& bar);

        void registerCommands();

        // The selected objects become a symbol, and its instance the selection.
        void make();
        // Opens the selected instance's symbol in place, or `symbol` at the first instance that leads to it.
        void edit();
        bool edit(const NodeRef& symbol);
        void done();
        // The selected instances become plain objects, which are the selection then; one undo step.
        void detach();
        // Asks first when it has instances.
        void remove(const NodeRef& symbol);
        // An instance with its origin at a point of the document, where drawing would go; it becomes the selection. False when refused (said).
        bool place(const NodeRef& symbol, const BLPoint& at);
        // The bar follows the selection model; hidden while the graph covers the canvas.
        void refresh();

        // Asks a yes or no question: title, question, answer.
        newui::Delegate<SymbolsController, const std::string&, const std::string&, bool&> confirm;
        newui::Delegate<SymbolsController, bool&> graphShown;
        newui::Delegate<SymbolsController> onFocusReleased;

    private:
        NodeRef selectedInstance() const;
        void refused(const std::string& what, const std::string& why);

        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
        SymbolsPanel& panel_;
        SymbolBar& bar_;
    };

}
