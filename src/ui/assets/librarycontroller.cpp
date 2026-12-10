#include "curvy/ui/assets/librarycontroller.h"

#include "curvy/scripting/scriptconsole.h"

#include <jitnodes/graph/serialize.h>
#include <newui/keyboard_constants.h>
#include <newui/runloop.h>

#include <vector>

namespace curvy {

    using namespace newui;

    LibraryController::LibraryController(WorkspaceContext& context, GraphController& graph, CanvasInputController& input,
                                         DocumentsController& documents)
        : context_(context), graph_(graph), input_(input) {
        banner_ = dynamic_cast<SubView*>(graph_.overlay().findView("libraryBanner"));
        unpublished_ = dynamic_cast<Label*>(graph_.overlay().findView("libraryUnpublished"));
        publish_ = dynamic_cast<Button*>(graph_.overlay().findView("libraryPublishButton"));
        if (publish_ != nullptr) {
            connect(publish_->onClick, [this](Control&) {
                run("publish");
                graph_.focus();
                return SyncReturn::Handled;
            });
        }
        if (auto* back = dynamic_cast<Button*>(graph_.overlay().findView("libraryBackLink"))) {
            connect(back->onClick, [this](Control&) {
                closeGraph();
                graph_.focus();
                return SyncReturn::Handled;
            });
        }
        connect(graph_.onSelectionShown, [this](GraphController&) {
            refreshPublishState();
            return SyncReturn::Handled;
        });
        connect(input_.onStrokeRecorded, [this](CanvasInputController&, const StrokeData& stroke) {
            lastStroke_ = stroke;
            return SyncReturn::Handled;
        });
        connect(input_.onEditInputAsset, [this](CanvasInputController&, const std::string& type) {
            editInputAsset(type);
            return SyncReturn::Handled;
        });
        // The graph view goes back to the document before another one is shown.
        connect(documents.onShowing, [this](DocumentsController&) {
            closeGraph();
            return SyncReturn::Handled;
        });
    }

    void LibraryController::registerCommands(CommandsController& commands) {
        commands.add(*this, "library.show", "Show the input asset library graph", "Library", [this] { showGraph(); });
        commands.add(*this, "library.back", "Back to the document graph", "Library", [this] { closeGraph(); }).bindings = {{"graph", vkLeftArrow, kmAlt}};
        commands.add(*this, "library.newAsset", "New input asset", "Library", [this] { run("new"); });
        commands.add(*this, "library.publish", "Publish the selected input asset", "Library", [this] { run("publish"); });
        commands.add(*this, "library.revert", "Revert the selected input asset to its published version", "Library", [this] { run("revert"); });
        commands.add(*this, "library.duplicate", "Duplicate the selected input asset", "Library", [this] { run("duplicate"); });
        commands.add(*this, "library.restoreDefault", "Restore the shipped version of the selected input asset", "Library", [this] { run("restore"); });
        commands.add(*this, "library.updateStrokes", "Update strokes made with the selected input asset", "Library", [this] { updateStrokesOfSelectedAsset(); });
    }

    void LibraryController::showBanner(bool shown) {
        if (banner_ != nullptr && banner_->isVisible() != shown) {
            banner_->setVisible(shown);
            if (View* main = banner_->parent()) {
                main->updateLayout();
                main->style().markDirty();
            }
        }
    }

    void LibraryController::ensureDocument() {
        if (!library_) {
            std::filesystem::path folder;
            inputAssetsFolder.syncCallFirst(*this, folder);
            library_ = createOwned<LibraryDocument>(folder, folder.parent_path() / "library.curvy");
            if (!library_->loadGraph()) {
                context_.model.say("The library graph did not load");
            }
        }
    }

    void LibraryController::showGraph() {
        if (!context_.model.documentOpen()) {
            context_.model.say("Open or start a document first");
            return;
        }
        ensureDocument();
        shown_ = true;
        graph_.view().setDocument(library_);
        graph_.nodePanel().setGraphDocument(library_);
        if (previewStrip_ == nullptr) {
            if (auto* main = dynamic_cast<SubView*>(graph_.overlay().findView("graphMain"))) {
                previewStrip_ = new GeneratorPreviewStrip();
                main->addChild(previewStrip_);
            }
        }
        libraryChanged_ = library_->onGraphChanged.add([this](GraphDocument&) {
            refreshPreviewStrip();
            refreshPublishState();
            return SyncReturn::Handled;
        });
        selectionChanged_ = graph_.view().selectionModel().onChanged.add([this](Model&) {
            refreshPreviewStrip();
            refreshPublishState();
            return SyncReturn::Handled;
        });
        if (previewStrip_ != nullptr) {
            previewStrip_->setLastStroke(lastStroke_);
            previewStrip_->setShown(true);
        }
        refreshPreviewStrip();
        graph_.show(true);
        showBanner(true);
        refreshPublishState();
        context_.model.say("Input asset library graph: Back to document (Alt+Left) returns");
    }

    void LibraryController::closeGraph() {
        if (!shown_) {
            return;
        }
        if (library_ && !library_->saveGraph()) {
            context_.model.say("The library graph did not save");
        }
        shown_ = false;
        showBanner(false);
        libraryChanged_.disconnect();
        selectionChanged_.disconnect();
        if (previewStrip_ != nullptr) {
            previewStrip_->setShown(false);
        }
        graph_.view().setDocument(&context_.document);
        graph_.nodePanel().setGraphDocument(nullptr);
        graph_.view().style().markDirty();
    }

    void LibraryController::refreshPublishState() {
        if (!shown_ || !library_ || unpublished_ == nullptr || publish_ == nullptr) {
            return;
        }
        const NodeRef target = library_->publishTarget(graph_.view().selectionModel().primary(), graph_.view().scope());
        const bool publishable = target.valid() && library_->hasUnpublishedChanges(target);
        std::string others;
        for (const NodeRef& changed : library_->unpublished()) {
            if (!(changed == target)) {
                others += (others.empty() ? "" : ", ") + library_->node(changed).name();
            }
        }
        std::string text;
        if (publishable) {
            text = "\xE2\x97\x8F " + library_->node(target).name() + " has unpublished changes";
        } else if (!others.empty()) {
            text = "\xE2\x97\x8F Unpublished: " + others + (target.valid() ? "" : " (select one)");
        } else if (target.valid()) {
            text = library_->node(target).name() + " is published";
        }
        unpublished_->setText(text);
        publish_->setEnabled(publishable);
        unpublished_->style().markDirty();
        publish_->style().markDirty();
    }

    void LibraryController::refreshPreviewStrip() {
        if (previewStrip_ == nullptr || !shown_ || !library_) {
            return;
        }
        const NodeRef selected = graph_.view().selectionModel().primary();
        jitnodes::NodeId subject = jitnodes::invalidNodeId;
        if (selected.valid() && library_->hasNode(selected)) {
            // A node inside an asset's subnet stands for that asset: the strip shows the top-level subnet that holds the selection.
            const std::vector<jitnodes::NodeId>& path = library_->scopePath(selected.scope);
            if (!path.empty()) {
                subject = path.front();
            } else if (library_->node(selected).childNetwork() != nullptr) {
                subject = selected.id;
            }
        }
        previewStrip_->setSubject(&library_->network(), subject);
    }

    void LibraryController::run(const std::string& what, const std::string& assetName) {
        if (assetName.empty() && (!shown_ || !library_)) {
            context_.model.say("Show the library graph first");
            return;
        }
        ensureDocument();
        NodeRef selected;
        if (assetName.empty()) {
            selected = graph_.view().selectionModel().primary();
            if (what == "publish") {
                selected = library_->publishTarget(selected, graph_.view().scope());
            }
        } else if (what != "restore") {
            selected = library_->openAsset(assetName);
            if (!selected.valid()) {
                context_.model.say(library_->lastMessage());
                return;
            }
        }
        std::string problem;
        std::string done;
        if (what == "new") {
            library_->newAsset("newInput");
            done = "New input asset added";
        } else if (what == "publish") {
            problem = library_->publish(selected);
            done = "Published " + library_->assetOf(selected);
            const std::size_t outdated = problem.empty() ? jitnodes::outdatedAssetInstances(context_.document.network(), library_->assetOf(selected)) : 0;
            if (outdated > 0) {
                done += "; " + std::to_string(outdated) + " in the document use an older version (command: Update strokes made with the selected input asset)";
            }
        } else if (what == "revert") {
            problem = library_->revert(selected);
            done = "Reverted to the published asset";
        } else if (what == "restore") {
            const std::string type = assetName.empty() ? library_->assetOf(selected) : assetName;
            problem = type.empty() ? std::string("Select a published input asset first") : library_->restoreDefault(executableDirectory() / "Resources" / "inputassets", type);
            done = "Restored the shipped " + type;
        } else if (what == "duplicate") {
            const NodeRef copy = library_->duplicate(selected);
            problem = copy.valid() ? std::string() : library_->lastMessage();
            done = "Duplicated";
        }
        if (problem.empty()) {
            library_->saveGraph();
        }
        onAssetsChanged(*this);
        graph_.view().style().markDirty();
        refreshPublishState();
        context_.model.say(problem.empty() ? done : problem);
    }

    void LibraryController::editInputAsset(const std::string& type) {
        // The Edit button of the options card calls this from its own click handler, and closing the card deletes that button, so while the
        // run loop is pumping the work waits until the handler has returned.
        if (context_.loop.isRunning()) {
            context_.loop.post(this, [this, type]() {
                showInputAsset(type);
            });
        } else {
            showInputAsset(type);
        }
    }

    void LibraryController::beforeDestruction() {
        context_.loop.cancelPosts(this);
        libraryChanged_.disconnect();
        if (shown_) {
            graph_.view().setDocument(&context_.document);
            graph_.nodePanel().setGraphDocument(nullptr);
        }
    }

    void LibraryController::showInputAsset(const std::string& type) {
        input_.closeOptionsCard();
        showGraph();
        if (!shown_ || !library_) {
            return;
        }
        const NodeRef subnet = library_->openAsset(type);
        if (!subnet.valid()) {
            context_.model.say(library_->lastMessage());
            return;
        }
        graph_.view().selectionModel().set(subnet);
        graph_.view().style().markDirty();
    }

    void LibraryController::updateStrokesOfSelectedAsset() {
        const NodeRef selected = graph_.view().selectionModel().primary();
        std::string type;
        if (shown_ && library_) {
            type = library_->assetOf(selected);
        } else if (context_.model.documentOpen()) {
            type = context_.document.strokeAssetOf(selected);
        }
        if (type.empty()) {
            context_.model.say(shown_ ? "Select a published input asset first" : "Select a stroke made with an input asset first");
            return;
        }
        std::size_t count = 0;
        std::string problem;
        updateInstances.syncCallFirst(*this, type, count, problem);
        context_.model.say(!problem.empty() ? problem : std::to_string(count) + " strokes updated to the current " + type);
    }

}
