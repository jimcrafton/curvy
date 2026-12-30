#include "curvy/ui/workspace/symbolscontroller.h"

#include "curvy/document/objectnode.h"
#include "curvy/ui/canvas/symbolbar.h"
#include "curvy/ui/panels/symbolspanel.h"

#include <exception>
#include <vector>

namespace curvy {

    using namespace newui;

    SymbolsController::SymbolsController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, SymbolsPanel& panel,
                                         SymbolBar& bar)
        : context_(context), selection_(selection), commands_(commands), panel_(panel), bar_(bar) {
        connect(panel_.onMessage, [this](SymbolsPanel&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(panel_.onMakeRequested, [this](SymbolsPanel&) {
            commands_.run("symbol.make");
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(panel_.onEditRequested, [this](SymbolsPanel&, const NodeRef& symbol) {
            edit(symbol);
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(panel_.onDeleteRequested, [this](SymbolsPanel&, const NodeRef& symbol) {
            remove(symbol);
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(panel_.onRenameEnded, [this](SymbolsPanel&) {
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(panel_.onDropped, [this](SymbolsPanel&, const NodeRef& symbol, const Point& screen) {
            const Point at = context_.canvas.screenToLocal(screen);
            bool graph = false;
            graphShown.syncCallFirst(*this, graph);
            if (!graph && !context_.canvas.isCameraView() && context_.canvas.getClientBounds().contains(at)) {
                place(symbol, context_.canvas.toDocument(at));
            } else {
                context_.model.say("Drop the symbol on the page for an instance");
            }
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar_.onDone, [this](SymbolBar&) {
            done();
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(selection_.onChanged, [this](Model&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {   // a rename, or an undo that took the instance
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.document.onEditNote, [this](GraphDocument&, const std::string& note) {
            context_.model.say(note);
            context_.log.info("symbols", note);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(context_.canvas.onSizeChanged, [this](View&, const Size&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void SymbolsController::registerCommands() {
        const auto open = [this] { return context_.model.documentOpen() && !context_.document.isLocked(); };
        const auto instance = [this, open] { return open() && selectedInstance().valid(); };
        commands_.add(*this, "symbol.make", "Make a symbol of the selected objects", "Object", [this] { make(); }).enabled = [this, open] {
            return open() && selection_.document() == &context_.document && !selection_.empty();
        };
        commands_.add(*this, "symbol.edit", "Edit the symbol of the selected instance in place", "Object", [this] { edit(); }).enabled = instance;
        commands_.add(*this, "symbol.done", "Leave the symbol being edited", "Object", [this] { done(); }).enabled = [this, open] {
            return open() && selection_.editedSymbol().valid();
        };
        commands_.add(*this, "symbol.detach", "Detach the selected instances from their symbol", "Object", [this] { detach(); }).enabled = instance;
    }

    NodeRef SymbolsController::selectedInstance() const {
        if (selection_.document() != &context_.document) {
            return kNoNode;
        }
        for (const NodeRef& node : selection_.items()) {
            const NodeRef item = context_.document.hasNode(node) ? context_.document.itemOf(node) : kNoNode;
            if (item.valid() && context_.document.isInstance(item)) {
                return item;
            }
        }
        return kNoNode;
    }

    void SymbolsController::refused(const std::string& what, const std::string& why) {
        const std::string text = what + ": " + why;
        context_.log.warning("symbols", text);
        context_.model.say(text);
    }

    void SymbolsController::make() {
        try {
            const NodeRef instance = context_.document.makeSymbol(selection_.items());
            selection_.selectNodes({instance}, SelectionModel::Combine::Replace);
            context_.model.say("Made the symbol " + context_.document.itemLabel(instance) + ": double-click an instance to edit it");
        } catch (const std::exception& problem) {
            refused("Could not make a symbol", problem.what());
        }
    }

    void SymbolsController::edit() {
        const NodeRef instance = selectedInstance();
        if (!instance.valid()) {
            context_.model.say("Select an instance of a symbol to edit it");
        } else if (selection_.enterSymbol(instance)) {
            context_.model.say("Editing " + context_.document.itemLabel(instance) + ", Esc leaves it");
        } else {
            edit(context_.document.definitionOf(instance));
        }
    }

    bool SymbolsController::edit(const NodeRef& symbol) {
        if (!context_.document.isSymbol(symbol)) {
            return false;
        }
        const std::vector<NodeRef> way = context_.document.wayInto(symbol);
        const std::string name = objectLabel(context_.document.node(symbol));
        if (way.empty() || !selection_.enterSymbol(way)) {
            context_.model.say(name + " has no instance to edit it at: drag it onto the page first");
            return false;
        }
        context_.model.say("Editing " + name + ", Esc leaves it");
        return true;
    }

    void SymbolsController::done() {
        if (selection_.leaveSymbol()) {
            context_.model.say("Left the symbol");
        }
    }

    void SymbolsController::detach() {
        SketchDocument& document = context_.document;
        std::vector<NodeRef> instances;
        for (const NodeRef& node : selection_.items()) {
            const NodeRef item = document.hasNode(node) ? document.itemOf(node) : kNoNode;
            if (item.valid() && document.isInstance(item)) {
                instances.push_back(item);
            }
        }
        if (instances.empty()) {
            context_.model.say("Select an instance of a symbol to detach it");
            return;
        }
        UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        std::vector<NodeRef> made;
        try {
            for (const NodeRef& instance : instances) {
                const std::vector<NodeRef> objects = document.detachInstance(instance);
                made.insert(made.end(), objects.begin(), objects.end());
            }
            undo.mergeSince(mark, instances.size() == 1 ? "Detach Instance" : "Detach Instances");
        } catch (const std::exception& problem) {
            undo.rollbackTo(mark);
            refused("Could not detach", problem.what());
            return;
        }
        selection_.selectNodes(made, SelectionModel::Combine::Replace);
        context_.model.say("Detached: " + std::to_string(made.size()) + (made.size() == 1 ? " object" : " objects"));
    }

    void SymbolsController::remove(const NodeRef& symbol) {
        SketchDocument& document = context_.document;
        if (!document.isSymbol(symbol)) {
            return;
        }
        const std::string name = objectLabel(document.node(symbol));
        const std::size_t used = document.instancesOf(symbol).size();
        if (used > 0) {
            bool yes = false;
            confirm.syncCallFirst(*this, "Delete symbol",
                                  "The symbol " + name + " has " + std::to_string(used) + (used == 1 ? " instance" : " instances") +
                                      ". Delete it and turn " + (used == 1 ? "that into plain objects?" : "those into plain objects?"),
                                  yes);
            if (!yes) {
                return;
            }
        }
        try {
            document.deleteSymbol(symbol);
            context_.model.say("Deleted the symbol " + name);
        } catch (const std::exception& problem) {
            refused("Could not delete " + name, problem.what());
        }
    }

    bool SymbolsController::place(const NodeRef& symbol, const BLPoint& at) {
        SketchDocument& document = context_.document;
        UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        try {
            const NodeRef target = document.drawingTarget(selection_);
            const auto inside = document.contentToDocument(target).inverse().apply(at.x, at.y);
            const NodeRef made = document.addInstance(symbol, target, float(inside.first), float(inside.second));
            undo.mergeSince(mark, "Add Instance");
            selection_.selectNodes({made}, SelectionModel::Combine::Replace);
            context_.model.say("Added an instance of " + objectLabel(document.node(symbol)));
        } catch (const std::exception& problem) {
            undo.rollbackTo(mark);
            refused("Could not add an instance", problem.what());
            return false;
        }
        return true;
    }

    void SymbolsController::refresh() {
        bool graph = false;
        graphShown.syncCallFirst(*this, graph);
        const NodeRef symbol = !graph && selection_.document() == &context_.document ? selection_.editedSymbol() : kNoNode;
        bar_.show(symbol.valid() && context_.document.hasNode(symbol) ? objectLabel(context_.document.node(symbol)) : std::string());
    }

}
