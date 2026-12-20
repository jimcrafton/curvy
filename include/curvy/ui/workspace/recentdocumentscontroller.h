#pragma once

#include "curvy/document/pagesnapshot.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/ui/workspace/recentdocumentsview.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <blend2d/blend2d.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class AutosaveController;
    class CommandsController;
    class DocumentsController;
    class SettingsController;
    class SketchDocument;

    // What the recent documents show and do (docs/shell-plan.md S8 stage 3): the list from Settings::recentDocuments (files that are gone
    // are dropped and the settings saved), each file's snapshot and saved time read from its meta (kept per path until the file changes;
    // a file whose meta has no snapshot gets one drawn from the file itself, and written into its meta), which one is open and unsaved; a
    // chosen document is opened as Open does, asking about unsaved changes first. + and the caret ask the workspace to show their menus.
    // Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class RecentDocumentsController : public newui::Controller {
    public:
        RecentDocumentsController(WorkspaceContext& context, DocumentsController& documents, const AutosaveController& autosave,
                                  CommandsController& commands, SettingsController& settings, RecentDocumentsView& view);

        // Reads the list and the files again (a file is read only when it changed since it was last read).
        void refresh();
        // Draws the snapshot of the first listed file whose meta has none, by loading it into a scratch document, and writes it into the
        // file's meta (storeSnapshotInFile), so later starts read it like any other; false when none is left. The file is left as it was,
        // the snapshot kept in memory only and tried again at the next start, when it is the open document, a running curvy keeps an
        // autosave of it, a load, save or autosave runs, or storeSnapshotInFile refuses it (read-only, another version, changed on disk).
        // Posted by refresh, not while a load or save runs; call refresh() after it to show what it drew.
        bool drawNextSnapshot();
        // What the last drawNextSnapshot did with the file: nothing when it did not try to write it.
        std::optional<StoredSnapshot> lastStored() const { return lastStored_; }
        // Opens `path`, unless it is the open document (then says so).
        void open(const std::string& path);

        // + : New... and Open...; the caret: every recent document, the open one ticked.
        std::vector<PanelMenuEntry> addMenuEntries();
        std::vector<PanelMenuEntry> listMenuEntries();

        // A menu to show at a screen point.
        newui::Delegate<RecentDocumentsController, const std::vector<PanelMenuEntry>&, const newui::Point&> onMenu;

    private:
        // @reflect ignore=true
        struct FileInfo {
            std::filesystem::file_time_type written;
            std::string saved;
            BLImage snapshot;
            bool toDraw = false;   // a curvy file whose meta has no snapshot: one is drawn from the file itself
        };
        const FileInfo& infoOf(const std::string& path);
        std::string currentPath() const;
        // Refreshes when the open document, its name or its unsaved state changed (the workspace model also fires for every hint).
        void documentStateChanged();
        // Posts drawNextSnapshot while a listed file needs a snapshot drawn: one file per post, so the window keeps painting between them.
        void drawSnapshotsLater();
        void beforeDestruction() override;

        WorkspaceContext& context_;
        DocumentsController& documents_;
        const AutosaveController& autosave_;
        CommandsController& commands_;
        SettingsController& settingsController_;
        RecentDocumentsView& view_;   // owned by the top bar
        std::map<std::string, FileInfo> files_;
        std::vector<std::string> listed_;
        SketchDocument* scratch_ = nullptr;   // owned; the file a snapshot is drawn from is loaded into it
        bool drawPosted_ = false;
        std::optional<StoredSnapshot> lastStored_;
        std::vector<std::string> shownSignature_;
        std::string shownDocument_;
        bool shownUnsaved_ = false;
    };

}
