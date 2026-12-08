#pragma once

#include "curvy/scripting/assetevents.h"
#include "curvy/ui/assets/assetmanagermodel.h"
#include "curvy/ui/assets/assetmanagerpanel.h"
#include "curvy/scripting/assetpropertiessession.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/scripting/pythonnodetrust.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/callback.h>
#include <newui/controllers.h>
#include <newui/delegate.h>

#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace curvy {

    class ScriptConsole;

    // The assets: what the Assets panel and its model ask for, the asset folders, the graph edits on instances, the Asset Properties
    // dialog, the Python events of asset instances and the trust gate of `python` node code. Both of those need a script console
    // (setConsole). Owned by the root view; whoever owns what it is given frees it first. It is built before the DocumentsController, so
    // that one is freed first: a load it cancels may still be calling the migration hook.
    // @reflect ignore=true
    class AssetsController : public newui::Controller {
    public:
        // The panel and its model are made before this; the model's hooks are this controller's until it goes.
        AssetsController(WorkspaceContext& context, GraphView& graph, const SettingsController& settings, AssetManagerPanel& panel,
                         AssetManagerModel& model);

        // The events and the trust gate are made new for each console; null removes them.
        void setConsole(ScriptConsole* console);
        // Loads the shipped and the user's asset folders into the library (the first folder that failed is said).
        void installFolders();

        AssetManagerPanel& panel() const { return panel_; }
        AssetManagerModel& assetModel() const { return model_; }
        void refreshModel();
        AssetEvents* events() const { return events_.get(); }                    // null without a console
        PythonNodeTrust* pythonNodeTrust() const { return pythonNodeTrust_.get(); }   // likewise
        // The user wrote or allowed this code, so it may run.
        void trustNodeCode(const std::string& code);

        // `assets` folder next to the settings file: where a new asset is saved by default and where the editor looks for the user's own.
        std::filesystem::path userAssetsFolder() const;
        std::filesystem::path userInputAssetsFolder() const;

        // onInstalled for the assets registered or re-registered since the last call. The library's change notice queues it on the run loop;
        // this is the part that runs there.
        void flushInstalledEvents();
        void fireLoadedEvents();          // onCreated('loaded') for the instances of a document that was just opened
        void reportMigrationProblems();   // what onVersionUpdated scripts did wrong while a document loaded or instances were updated
        // The document is shown: its wiring and parameters are what later changes are compared with.
        void rememberDocument();
        // Around an undo or redo: the instances there now, then the events for what the step changed. The errors, or "".
        std::set<NodeRef> instancesBeforeStep() const;
        std::string fireAfterStep(const std::set<NodeRef>& instancesBefore);
        // Brings the document's instances of an asset up to the installed version (one undo step); an error message or "".
        std::string updateInstances(const std::string& type, std::size_t& count);

        // The `+` of the Assets panel: opens the Asset Properties dialog on the selected subnet, or on a blank asset when none is selected.
        void newAsset();
        // The Edit... button: opens it on the selected asset.
        void editAsset();

        // Whether the timeline is playing, which onFrameChanged is told. Unset: no.
        newui::Callback<bool()> timelinePlaying;
        // The panel asked for something only the input asset library does ("edit", or a LibraryController::run command) on an asset.
        newui::Delegate<AssetsController, const std::string&, const std::string&> onLibraryActionRequested;

    protected:
        void beforeDestruction() override;

    private:
        void connectPanel();
        void wirePythonNodeTrust();   // the gate in front of the code of `python` nodes (pythonnodetrust.h)
        void wireAssetEvents();       // the document hooks behind onDeleted, onFrameChanged, onInputChanged and onParamChanged
        void releaseScripting();
        std::string migrationNotes();   // the migration problems as text ("" when there are none); asks to allow assets whose script was not trusted
        void markViews();
        // The graph edits behind the Assets panel's buttons; each is one undo step and returns an error message or "".
        std::string addInstance(const std::string& type);
        std::string unlockSelectedInstance();
        void openProperties(AssetPropertiesSession& session, bool replaceSubnet);
        void replaceSubnetWithInstance(const NodeRef& subnet, const std::string& type);

        WorkspaceContext& context_;
        GraphView& graph_;
        const SettingsController& settings_;
        AssetManagerModel& model_;   // the panel's, which outlives this
        AssetManagerPanel& panel_;
        ScriptConsole* console_ = nullptr;   // the application's, outlives the window
        std::unique_ptr<AssetEvents> events_;
        std::unique_ptr<PythonNodeTrust> pythonNodeTrust_;
        std::optional<std::size_t> deleteMark_;   // the undo depth when onDeleted started, until the delete's step is recorded
        std::string deleteErrors_;
        std::map<std::string, int> installedSeen_;   // asset name -> version already announced with onInstalled
        int libraryListener_ = 0;
        bool installFlushQueued_ = false;
    };

}
