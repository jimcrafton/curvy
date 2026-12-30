#include "curvy/ui/assets/assetscontroller.h"

#include <pyPythonNode.h>
#include "curvy/ui/assets/assetpropertiesdialog.h"
#include "curvy/ui/assets/assetpropertiesdialogsession.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/userassetlibrary.h"

#include <jitnodes/graph/assetLibrary.h>
#include <newui/dialogs.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>
#include <newui/runloop.h>
#include <newui/system.h>

#include <cctype>
#include <chrono>
#include <cmath>
#include <fstream>
#include <vector>

namespace curvy {

    using namespace newui;

    AssetsController::AssetsController(WorkspaceContext& context, GraphView& graph, const SettingsController& settings, AssetManagerPanel& panel,
                                       AssetManagerModel& model)
        : context_(context), graph_(graph), settings_(settings), model_(model), panel_(panel) {
        AssetManagerHooks hooks;
        hooks.network = [this]() { return &context_.document.network(); };
        hooks.addInstance = [this](const std::string& type) { return addInstance(type); };
        hooks.updateInstances = [this](const std::string& type, std::size_t& count) { return updateInstances(type, count); };
        hooks.unlockSelected = [this]() { return unlockSelectedInstance(); };
        model_.setHooks(std::move(hooks));
        connectPanel();
        connect(graph_.onPasted, [this](GraphView&, std::uint32_t scope, const std::vector<NodeRef>& pasted) {
            if (!events_) {
                return SyncReturn::Handled;
            }
            std::vector<jitnodes::NodeId> ids;
            for (const NodeRef& ref : pasted) {
                ids.push_back(ref.id);
            }
            const std::string errors = events_->fireCreatedFor(context_.document, &graph_.selectionModel(), scope, ids, "pasted");
            if (!errors.empty()) {
                context_.model.say(errors);
            }
            return SyncReturn::Handled;
        });
        wireAssetEvents();
    }

    void AssetsController::beforeDestruction() {
        model_.setHooks({});   // the model lives on with the panel
        jitnodes::python::setPythonNodePolicy(nullptr);
        jitnodes::python::setPythonNodeInterruptCheck(nullptr);
        if (libraryListener_ != 0) {
            jitnodes::AssetLibrary::instance().removeListener(libraryListener_);
            libraryListener_ = 0;
        }
        if (pythonNodeTrust_) {
            pythonNodeTrust_->setRefusedNotice({});
        }
        context_.loop.cancelPosts(this);
    }

    void AssetsController::releaseScripting() {
        events_.reset();
        jitnodes::python::setPythonNodePolicy(nullptr);
        jitnodes::python::setPythonNodeInterruptCheck(nullptr);
        pythonNodeTrust_.reset();
        if (libraryListener_ != 0) {
            jitnodes::AssetLibrary::instance().removeListener(libraryListener_);
            libraryListener_ = 0;
        }
    }

    void AssetsController::setConsole(ScriptConsole* console) {
        releaseScripting();
        console_ = console;
        if (console == nullptr) {
            return;
        }
        events_ = std::make_unique<AssetEvents>(console);
        events_->installMigrationHook();
        events_->remember(context_.document);
        installedSeen_.clear();
        for (const jitnodes::AssetEntry& entry : jitnodes::AssetLibrary::instance().list()) {
            installedSeen_[entry.name] = entry.version;   // what is registered now was installed before anything could listen
        }
        // The library changes on the main thread only (scripts reach it through callOnMain), but a change can come in the middle of
        // other work such as a document load: a task looks at what changed once that work is out of the way.
        libraryListener_ = jitnodes::AssetLibrary::instance().addListener([this, loop = &context_.loop]() {
            if (installFlushQueued_) {
                return;
            }
            installFlushQueued_ = true;
            loop->post(this, [this]() {
                flushInstalledEvents();
            });
        });
        wirePythonNodeTrust();
        events_->addTrustedFolder(executableDirectory() / "Resources" / "assets");
        events_->addTrustedFolder(userAssetsFolder());
        events_->addTrustedFolder(userInputAssetsFolder());
        events_->setTrustFile(userAssetsFolder().parent_path() / "trustedAssets.txt");
        events_->setTrustPrompt([this](const std::string& asset, const std::vector<std::string>& scripts) {
            std::string list;
            for (const std::string& name : scripts) {
                list += (list.empty() ? "" : ", ") + name;
            }
            const DialogResult answer = Dialog::showMessageBox(context_.frame.frameHandle(),
                "The asset \"" + asset + "\" comes with Python code (" + list + ") that would run on your document. Only allow it when you trust where it came from.\n\nAllow it to run?",
                "Run asset scripts?", MessageBoxButtons::YesNo, MessageBoxIcon::Warning);
            return answer == DialogResult::Yes;
        });
    }

    void AssetsController::trustNodeCode(const std::string& code) {
        if (pythonNodeTrust_) {
            pythonNodeTrust_->trust(code);
        }
    }

    std::filesystem::path AssetsController::userInputAssetsFolder() const {
        return userassetlibrary::userFolder(settings_.path().empty() ? Settings::defaultPath() : settings_.path());
    }

    std::filesystem::path AssetsController::userAssetsFolder() const {
        const std::string settingsFile = settings_.path().empty() ? Settings::defaultPath() : settings_.path();
        return std::filesystem::u8path(settingsFile).parent_path() / "assets";
    }

    void AssetsController::refreshModel() {
        model_.refresh();
    }

    void AssetsController::installFolders() {
        std::string firstError;
        userassetlibrary::setFolders(userInputAssetsFolder(), executableDirectory() / "Resources" / "inputassets");
        userassetlibrary::seedDefaults(executableDirectory() / "Resources" / "inputassets", userInputAssetsFolder());
        for (const std::filesystem::path& folder : {executableDirectory() / "Resources" / "assets", userAssetsFolder(), userInputAssetsFolder()}) {
            const std::string error = model_.installFolder(folder.u8string());
            if (firstError.empty()) {
                firstError = error;
            }
        }
        model_.refresh();
        if (!firstError.empty()) {
            context_.model.say(firstError);
        }
    }

    void AssetsController::connectPanel() {
        connect(panel_.onMessage, [this](AssetManagerPanel&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn::Handled;
        });
        connect(panel_.onNewRequested, [this](AssetManagerPanel&) {
            newAsset();
            return SyncReturn::Handled;
        });
        connect(panel_.onEditRequested, [this](AssetManagerPanel&) {
            editAsset();
            return SyncReturn::Handled;
        });
        connect(panel_.onAssetActionRequested, [this](AssetManagerPanel&, const std::string& what, const std::string& name) {
            onLibraryActionRequested(*this, what, name);
            return SyncReturn::Handled;
        });
        connect(panel_.presentMenu, [this](AssetManagerPanel&, const std::vector<PanelMenuEntry>& entries, const Point& screen) {
            popupMenu(context_.frame, entries, screen);
            return SyncReturn::Handled;
        });
        connect(panel_.onSaveToLibraryRequested, [this](AssetManagerPanel&) {
            const std::string name = model_.selected();
            if (name.empty()) {
                return SyncReturn::Handled;
            }
            std::error_code ignored;
            std::filesystem::create_directories(userAssetsFolder(), ignored);
            FileDialogOptions options;
            options.title = "Save asset to the library";
            options.filters.push_back({"Asset files", "*.asset.json"});
            options.defaultFileName = name + ".asset.json";
            options.initialDirectory = userAssetsFolder().u8string();
            std::string file;
            if (Dialog::showSaveFile(context_.frame.frameHandle(), options, file) && !file.empty()) {
                const std::string error = model_.saveToLibrary(file);
                context_.model.say(error.empty() ? "Saved " + name + " to " + file : error);
            }
            return SyncReturn::Handled;
        });
        connect(panel_.onLoadFileRequested, [this](AssetManagerPanel&) {
            FileDialogOptions options;
            options.title = "Load asset";
            options.filters.push_back({"Asset files", "*.asset.json"});
            options.filters.push_back({"All Files", "*.*"});
            std::string file;
            if (Dialog::showOpenFile(context_.frame.frameHandle(), options, file) && !file.empty()) {
                const std::string error = model_.installFile(file);
                context_.model.say(error.empty() ? "Loaded " + file : error);
            }
            return SyncReturn::Handled;
        });
        connect(panel_.onLoadFolderRequested, [this](AssetManagerPanel&) {
            FileDialogOptions options;
            options.title = "Load assets from a folder";
            std::string folder;
            if (Dialog::showBrowseForFolder(context_.frame.frameHandle(), options, folder) && !folder.empty()) {
                std::size_t loaded = 0;
                const std::string error = model_.installFolder(folder, &loaded);
                context_.model.say(error.empty() ? "Loaded " + std::to_string(loaded) + " asset(s) from " + folder : error);
            }
            return SyncReturn::Handled;
        });
        connect(panel_.onCollapsedChanged, [this](Panel&) {
            refreshModel();   // what was skipped while it was collapsed
            return SyncReturn::Handled;
        });
        // The instance counts follow the graph.
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            if (!panel_.collapsed()) {
                refreshModel();
            }
            return SyncReturn::Handled;
        });
    }

    void AssetsController::markViews() {
        graph_.style().markDirty();
        context_.canvas.style().markDirty();
    }

    std::string AssetsController::addInstance(const std::string& type) {
        SketchDocument& document = context_.document;
        try {
            const std::size_t mark = document.undoStack().depth();
            const NodeRef selected = graph_.selectionModel().primary();
            const bool wire = selected.valid() && document.hasNode(selected);
            const NodeRef added = document.addGraphNode(type, std::string(), wire ? selected.scope : 0u);
            if (wire && document.node(added).inputCount() > 0) {
                document.connectGraphNodes(selected, added, 0);
            }
            std::string eventError;
            if (events_) {
                eventError = events_->fireCreated(document, &graph_.selectionModel(), added, "added");
            }
            document.undoStack().mergeSince(mark, "Add " + type);
            if (!eventError.empty()) {
                context_.model.say(eventError);
            }
            graph_.selectionModel().set(added);
            markViews();
        } catch (const std::exception& e) {
            return e.what();
        }
        return {};
    }

    void AssetsController::reportMigrationProblems() {
        const std::string text = migrationNotes();
        if (!text.empty()) {
            context_.model.say(text);
        }
    }

    std::string AssetsController::migrationNotes() {
        if (!events_) {
            return {};
        }
        std::string text = events_->takeMigrationProblems();
        // The load could not ask, so ask now: an allowed asset runs its script the next time an instance is brought up to date.
        bool allowedNow = false;
        for (const std::string& asset : events_->takeUntrustedAssets()) {
            allowedNow = events_->askTrust(asset) || allowedNow;
        }
        if (allowedNow) {
            text += (text.empty() ? "" : "\n") + std::string("Allowed: its migration script runs the next time instances are brought up to date.");
        }
        return text;
    }

    void AssetsController::wirePythonNodeTrust() {
        pythonNodeTrust_ = std::make_unique<PythonNodeTrust>();
        PythonNodeTrust* trust = pythonNodeTrust_.get();
        trust->setTrustFile(userAssetsFolder().parent_path() / "trustedPythonNodes.txt");
        trust->setPrompt([this](std::size_t count) {
            const DialogResult answer = Dialog::showMessageBox(context_.frame.frameHandle(),
                std::to_string(count) + (count == 1 ? " Python node in this document has" : " Python nodes in this document have") +
                    " code that has not been allowed yet. The code can do anything a program can do. Only allow it when you trust where it came from.\n\nAllow it to run?",
                "Run Python node code?", MessageBoxButtons::YesNo, MessageBoxIcon::Warning);
            return answer == DialogResult::Yes;
        });
        // A cook refuses on a worker thread; the question is asked from the run loop, and the views recook once it is allowed.
        trust->setRefusedNotice([this, loop = &context_.loop]() {
            loop->post(this, [this]() {
                if (!pythonNodeTrust_) {
                    return;
                }
                if (pythonNodeTrust_->askPending()) {
                    markViews();
                } else {
                    context_.model.say("Python nodes with code that is not allowed stay disabled");
                }
            });
        });
        jitnodes::python::setPythonNodePolicy([trust](const jitnodes::Node& node) { return trust->allows(node.getString("code")); });
        // A node runs while the canvas draws, on the main thread: Esc (in this application) stops a runaway one, as it stops a script.
        jitnodes::python::setPythonNodeTimeLimit(std::chrono::seconds(context_.settings.pythonNodeSeconds));
        jitnodes::python::setPythonNodeInterruptCheck([]() {
            return newui::isKeyDown(newui::vkEscape) && newui::isApplicationActive();
        });
    }

    void AssetsController::wireAssetEvents() {
        SketchDocument& document = context_.document;
        const auto idle = [this]() { return events_ && console_ != nullptr && !console_->running(); };
        connect(document.afterEdit, [this, idle](auto&&, const std::string& description) {
            if (!idle()) {
                return SyncReturn::Handled;
            }
            newui::UndoStack& stack = context_.document.undoStack();
            const std::size_t mark = stack.depth() - 1;   // the edit's own step: what the scripts change joins it
            const std::string errors = events_->fireChanges(context_.document, &graph_.selectionModel());
            if (stack.depth() > mark + 1) {
                stack.mergeSince(mark, description);
            }
            if (!errors.empty()) {
                context_.model.say(errors);
            }
            return SyncReturn::Handled;
        });
        connect(document.beforeRemove, [this, idle](auto&&, const std::vector<NodeRef>& nodes) {
            deleteMark_.reset();
            deleteErrors_.clear();
            if (!idle()) {
                return SyncReturn::Handled;
            }
            deleteMark_ = context_.document.undoStack().depth();
            deleteErrors_ = events_->fireDeletedFor(context_.document, &graph_.selectionModel(), nodes);
            return SyncReturn::Handled;
        });
        connect(document.afterRemove, [this](auto&&) {
            if (deleteMark_ && context_.document.undoStack().depth() > *deleteMark_ + 1) {
                context_.document.undoStack().mergeSince(*deleteMark_, "Delete");   // the scripts' steps and the delete are one
            }
            deleteMark_.reset();
            if (!deleteErrors_.empty()) {
                context_.model.say(deleteErrors_);
                deleteErrors_.clear();
            }
            return SyncReturn::Handled;
        });
        connect(document.onTimeMoved, [this, idle](GraphDocument&) {
            if (!idle()) {
                return SyncReturn::Handled;   // the previous call is still running
            }
            SketchDocument& moved = context_.document;
            const std::size_t mark = moved.undoStack().depth();
            const int frame = int(std::lround(moved.time() * moved.network().fps()));
            bool playing = false;
            timelinePlaying.syncCallFirst(*this, playing);
            const std::string errors = events_->fireFrameChanged(moved, &graph_.selectionModel(), frame, playing);
            moved.undoStack().mergeSince(mark, "Asset events");
            if (!errors.empty()) {
                context_.model.say(errors);
            }
            return SyncReturn::Handled;
        });
    }

    void AssetsController::flushInstalledEvents() {
        installFlushQueued_ = false;
        if (!events_ || console_ == nullptr) {
            return;
        }
        if (console_->running()) {
            return;   // asset changes made by a script are not announced to the assets' own scripts
        }
        std::vector<std::string> fresh;
        for (const jitnodes::AssetEntry& entry : jitnodes::AssetLibrary::instance().list()) {
            const auto seen = installedSeen_.find(entry.name);
            if (seen == installedSeen_.end() || seen->second != entry.version) {
                installedSeen_[entry.name] = entry.version;
                fresh.push_back(entry.name);
            }
        }
        if (!context_.model.documentOpen()) {
            return;
        }
        std::string errors;
        const std::size_t mark = context_.document.undoStack().depth();
        for (const std::string& name : fresh) {
            const std::string error = events_->fireInstalled(context_.document, &graph_.selectionModel(), name);
            if (!error.empty()) {
                errors += (errors.empty() ? "" : "\n") + error;
            }
        }
        context_.document.undoStack().mergeSince(mark, "Asset events");
        if (!errors.empty()) {
            context_.model.say(errors);
        }
    }

    void AssetsController::fireLoadedEvents() {
        if (!events_ || console_ == nullptr) {
            return;
        }
        if (console_->running()) {
            // A script opened the document and is still running: the events wait for it to end (the interpreter is busy until then).
            context_.loop.postDelayed(this, std::chrono::milliseconds(100), [this]() {
                fireLoadedEvents();
                return true;   // true ends the timer
            });
            return;
        }
        const std::size_t mark = context_.document.undoStack().depth();
        const std::string errors = events_->fireCreatedInDocument(context_.document, &graph_.selectionModel(), "loaded");
        context_.document.undoStack().mergeSince(mark, "Asset events");
        events_->remember(context_.document);
        if (!errors.empty()) {
            context_.model.say(errors);
        }
    }

    void AssetsController::rememberDocument() {
        if (events_) {
            events_->remember(context_.document);
        }
    }

    std::set<NodeRef> AssetsController::instancesBeforeStep() const {
        return events_ ? AssetEvents::instancesOf(context_.document) : std::set<NodeRef>();
    }

    std::string AssetsController::fireAfterStep(const std::set<NodeRef>& instancesBefore) {
        if (!events_) {
            return {};
        }
        // Instances this step brought back (the undo of a delete, or a redo of an add). A script that edits the document makes a new step,
        // which ends the redo history, so this runs inside one merged step only when something was asked of the document.
        newui::UndoStack& stack = context_.document.undoStack();
        const std::size_t mark = stack.depth();
        std::string errors = events_->fireChanges(context_.document, &graph_.selectionModel());   // wiring and parameters the step put back
        const std::string created = events_->fireCreatedForNew(context_.document, &graph_.selectionModel(), instancesBefore, "undo");
        errors += (errors.empty() || created.empty() ? "" : "\n") + created;
        stack.mergeSince(mark, "Asset events");
        return errors;
    }

    std::string AssetsController::updateInstances(const std::string& type, std::size_t& count) {
        count = 0;
        try {
            const jitnodes::GraphSnapshot before = context_.document.snapshotGraph();
            count = jitnodes::updateAssetInstances(context_.document.network(), type);
            if (count > 0) {
                context_.document.commitGraphEdit(before, "Update assets");
                markViews();
            }
        } catch (const std::exception& e) {
            return e.what();
        }
        const std::string notes = migrationNotes();
        return notes.empty() ? std::string() : "Updated the instances, but:\n" + notes;
    }

    std::string AssetsController::unlockSelectedInstance() {
        const NodeRef selected = graph_.selectionModel().primary();
        if (!selected.valid() || !context_.document.hasNode(selected)) {
            return "Select an asset instance in the graph first";
        }
        try {
            jitnodes::Network& network = context_.document.networkOf(selected.scope);
            if (context_.document.instanceNodeOf(selected) == selected) {
                return "That is an instance of a symbol: detach it (symbol.detach)";
            }
            if (!network.node(selected.id).isAssetInstance()) {
                return "The selected node is not an asset instance";
            }
            const jitnodes::GraphSnapshot before = context_.document.snapshotGraph();
            jitnodes::unlockAssetInstance(network, selected.id);
            context_.document.commitGraphEdit(before, "Unlock asset");
            markViews();
        } catch (const std::exception& e) {
            return e.what();
        }
        return {};
    }

    void AssetsController::replaceSubnetWithInstance(const NodeRef& subnet, const std::string& type) {
        jitnodes::Network& network = context_.document.networkOf(subnet.scope);
        const jitnodes::GraphSnapshot before = context_.document.snapshotGraph();
        const jitnodes::Node& old = network.node(subnet.id);
        std::unique_ptr<jitnodes::Node> fresh = jitnodes::NodeRegistry::instance().create(type);
        for (const std::string& name : old.floatNames()) {
            if (!fresh->hasFloat(name)) {
                continue;
            }
            fresh->setFloat(name, old.baseFloat(name));
            if (!old.expression(name).empty()) {
                fresh->setExpression(name, old.expression(name));
            } else if (!old.keyframes(name).empty()) {
                fresh->setKeyframes(name, old.keyframes(name));
            }
            for (const std::uint32_t layer : old.animLayersOf(name)) {
                if (!old.layerExpression(name, layer).empty()) {
                    fresh->setLayerExpression(name, layer, old.layerExpression(name, layer));
                } else {
                    fresh->setLayerKeyframes(name, layer, old.layerKeyframes(name, layer));
                }
            }
        }
        std::vector<jitnodes::NodeId> inputs;
        for (int i = 0; i < old.inputCount(); ++i) {
            inputs.push_back(network.inputOf(subnet.id, i));
        }
        inputs.resize(std::size_t(fresh->inputCount()), jitnodes::invalidNodeId);
        const bool placed = old.hasPosition();
        const float x = old.posX();
        const float y = old.posY();
        network.replaceNode(subnet.id, std::move(fresh), &inputs);
        if (placed) {
            network.node(subnet.id).setPosition(x, y);
        }
        context_.document.commitGraphEdit(before, "Create asset " + type);
        markViews();
    }

    void AssetsController::newAsset() {
        const AssetPropertiesSession::NetworkProvider network = [this]() { return &context_.document.network(); };
        const NodeRef selected = graph_.selectionModel().primary();
        if (selected.valid() && context_.document.hasNode(selected)) {
            jitnodes::Node& node = context_.document.node(selected);
            if (node.childNetwork() != nullptr && !node.isAssetInstance()) {
                std::string name = node.name();
                for (char& c : name) {
                    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
                        c = '_';
                    }
                }
                if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0]))) {
                    name = "asset" + name;
                }
                try {
                    AssetPropertiesSession session = AssetPropertiesSession::fromSubnet(context_.document.networkOf(selected.scope), selected.id, name, network);
                    openProperties(session, true);
                } catch (const std::exception& e) {
                    context_.model.say(e.what());
                }
                return;
            }
        }
        AssetPropertiesSession session = AssetPropertiesSession::blank(network);
        openProperties(session, false);
    }

    void AssetsController::editAsset() {
        const std::string name = model_.selected();
        if (name.empty()) {
            context_.model.say("Select an asset first");
            return;
        }
        try {
            AssetPropertiesSession session = AssetPropertiesSession::forAsset(name, [this]() { return &context_.document.network(); });
            openProperties(session, false);
        } catch (const std::exception& e) {
            context_.model.say(e.what());
        }
    }

    void AssetsController::openProperties(AssetPropertiesSession& session, bool replaceSubnet) {
        const NodeRef subnet = replaceSubnet ? graph_.selectionModel().primary() : NodeRef();
        assetpropsdialog::Callbacks callbacks;
        callbacks.chooseSavePath = [this](const std::string& suggestedName) {
            std::error_code ignored;
            std::filesystem::create_directories(userAssetsFolder(), ignored);
            FileDialogOptions options;
            options.title = "Save asset";
            options.filters.push_back({"Asset files", "*.asset.json"});
            options.defaultFileName = suggestedName;
            options.initialDirectory = userAssetsFolder().u8string();
            std::string file;
            return Dialog::showSaveFile(context_.frame.frameHandle(), options, file) ? file : std::string();
        };
        callbacks.matchSubnet = [this](AssetPropertiesSession& state) -> std::string {
            const NodeRef selected = graph_.selectionModel().primary();
            if (!selected.valid() || !context_.document.hasNode(selected)) {
                return "Select a subnet in the graph first";
            }
            return state.matchSubnet(context_.document.networkOf(selected.scope), selected.id);
        };
        callbacks.editContents = [this](const std::string& name) {
            const std::string error = addInstance(name);
            return error.empty() ? unlockSelectedInstance() : error;
        };
        callbacks.chooseFile = [this](std::string& name, std::string& text) {
            FileDialogOptions options;
            options.title = "Add a file to the asset";
            std::string file;
            if (!Dialog::showOpenFile(context_.frame.frameHandle(), options, file) || file.empty()) {
                return false;
            }
            std::ifstream in(std::filesystem::u8path(file), std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            name = std::filesystem::u8path(file).filename().string();
            return true;
        };
        callbacks.changed = [this]() {
            refreshModel();
            context_.model.say("Asset library updated");
        };
        const bool saved = assetpropsdialog::run(context_.frame, session, callbacks);
        refreshModel();
        if (saved && replaceSubnet && subnet.valid() && context_.document.hasNode(subnet) && session.kind() == AssetPropertiesSession::Kind::asset) {
            try {
                replaceSubnetWithInstance(subnet, session.working().name);
                refreshModel();
            } catch (const std::exception& e) {
                context_.model.say(e.what());
            }
        }
    }

}
