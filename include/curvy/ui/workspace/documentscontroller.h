#pragma once

#include "curvy/base/backgroundtask.h"
#include "curvy/ui/dialogs/exportcheckdialog.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/dialogs/newdocumentmodel.h"
#include "curvy/ui/timeline/timelinecontroller.h"
#include "curvy/document/viewstate.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/delegate.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The open document's life in the window: new, open, save and setup, the background task of a load or save (its progress is said in the
    // status bar), the title, and the unsaved-changes questions. While busy() nothing else may change the document. It does not own the
    // document. Owned by the root view; whoever owns what it is given frees it first. Freeing it cancels the task and waits for it.
    // @reflect ignore=true
    class DocumentsController : public newui::Controller {
    public:
        DocumentsController(WorkspaceContext& context, GraphView& graph, TimelineController& timeline);

        // file.open, file.save, file.import, file.place, file.export, dialog.new and dialog.setup.
        void registerFileCommands(CommandRegistry& commands);
        // The new.* page sizes.
        void registerPageCommands(CommandRegistry& commands);

        // Starts a blank document with an empty page of this size (points) and shows it; whatever was open is replaced.
        void newDocument(const std::string& name, float width, float height);
        // The New Document dialog, then a blank document with the choices made there; false when cancelled.
        bool newDocumentDialog();
        // The Document Setup dialog on the open document (its name, page size, resolution, color mode and background); false when
        // cancelled or nothing is open.
        bool documentSetup();

        // Opens / saves a .curvy file on a background thread: the hint bar shows the progress and Esc cancels. With an empty path the file
        // dialog is asked; save with no path writes to the document's own file, asking only when it has none. Open lists the readable
        // formats too: a file of one of them (by its extension, else its first bytes) is imported as importFile does.
        void openFile(const std::string& path = std::string());
        // Imports a file of another format (SVG, ...) as a new untitled, modified document (docs/io-plan.md IO-2): asks about the open
        // document's unsaved changes, reads the file into a scratch document on the worker (progress, Esc cancels), then the shown document
        // adopts it on this thread. The warnings go to the message log and the hint says how many. A cancel or failure leaves the open
        // document as it was. With an empty path the file dialog lists the formats that can be read, or only `formatId`'s when given.
        // A file of several pages (a PDF) is asked about first (askPages), here and in placeFile.
        void importFile(const std::string& path = std::string(), const std::string& formatId = std::string());
        // Places a file of another format into the open document (docs/io-plan.md IO-9): reads it into a scratch document on the worker
        // (progress, Esc cancels), then pastes its layers on top of the document's layers on this thread as one undo step, "Place
        // drawing.svg", and selects them. A picture file goes to placePictures instead. The middle of what it draws goes to `at` (document units); without it to the pointer when that is
        // over the page as this is called, else to the middle of the view. The page and metadata stay the document's own. With an empty path
        // the file dialog lists the formats that can be read.
        // @reflect ignore=true
        void placeFile(const std::string& path = std::string(), std::optional<BLPoint> at = std::nullopt);
        // DG-53: places picture files as images on top of the active layer or group, as one undo step ("Place photo.png"), and selects them:
        // read and decoded on the worker, embedded, or `linked` to their files. The first one's middle goes to `at` as for placeFile, each one
        // after it a little lower and further right. A file that is no picture is left out and said. No files: asks for one.
        // @reflect ignore=true
        void placePictures(const std::vector<std::string>& files = {}, bool linked = false, std::optional<BLPoint> at = std::nullopt);
        // What files dropped on the canvas do: the pictures among them are placed where they were dropped, else the first drawing is.
        // @reflect ignore=true
        void placeDropped(const std::vector<std::string>& files, const BLPoint& at);
        // Asks where to export (the file dialog lists the formats that can be written, or only `formatId`; the file's extension picks the
        // format), then the format's options in the export options dialog, then exports as exportFile does.
        void exportDialog(const std::string& formatId = std::string());
        // Writes the open document to `path` in the format its extension picks, with `options`, on the worker, the document locked for the
        // whole write (SketchDocument::runLocked): the document's own file and unsaved state stay as they are. The warnings go to the
        // message log; the outcome is said. Options that make a file per artboard ask first (askReplaceFiles) when some of them exist.
        // When it draws something as a picture that is asked about (askPictures) before a file is written.
        void exportFile(const std::string& path, const FormatOptions& options);
        void saveFile(const std::string& path = std::string());
        // Asks for a file and whether pictures go in a folder beside it, then saves there; the file is the document's from then on.
        void saveFileAs();
        // Writes the open document to `path` on the worker without making it the document's file: its own file, path and unsaved state stay
        // as they are (the autosave). Nothing happens while busy. Fires onCopySaved with how it went.
        void saveCopy(const std::string& path);
        // The same at once, on the calling thread: it is written when this returns. Only a failure is said.
        void saveCopyNow(const std::string& path);
        // Opens `copy` (an autosave) as the file it was made from: `asPath` becomes the document's file (empty: one never saved), it is marked
        // unsaved and its title says it was recovered until it is saved or replaced. Asks about the open document's unsaved changes first.
        // Fires onRecovered with how it went (not when the user kept the open document).
        void recoverFile(const std::string& copy, const std::string& asPath);
        // The open document came from recoverFile and was not saved since.
        bool recovered() const { return recovered_; }
        // file.renderOutput: queues a render of the document's image output node (SketchDocument::outputNode) to disk on the TaskCenter,
        // from a copy of the graph, so the document stays free meanwhile; the outcome is said and logged. Without an output node one is made first,
        // writing an EXR sequence next to the saved document (render/<name>.$F4.exr) or where a save dialog says. A valid `node` renders that
        // image output node of the root graph instead (the Node panel's Render frames to disk button).
        void renderOutput(const NodeRef& node = NodeRef());
        // After an open: when the file had damaged layers or groups, asks whether to repair them.
        void offerObjectRepair();
        // The canvas, graph view and panels show the document as it is now, with its saved view.
        void showDocument();

        // True when the open document has no unsaved edits, or the user saved or discarded them; false when they cancelled.
        bool confirmDiscard();
        // False, with the reason said, while an open or save runs, when the user keeps unsaved edits, or when they keep the background
        // tasks (renders) going.
        bool canClose();
        // True when no background task runs or is queued, or the user agreed to stop them (they are cancelled then).
        bool confirmStopTasks();
        // Asks the question confirmStopTasks puts (the answer: stop them); a Yes/No message box unless a listener (a test) returns Handled.
        newui::Delegate<DocumentsController, const std::string&, bool&> askStopTasks;
        // Asks which pages of a file to read: its name, how many it has, the page numbers chosen (empty: all) and whether to go on. The
        // page dialog (pdfpagesdialog) unless a listener (a test) returns Handled.
        newui::Delegate<DocumentsController, const std::string&, std::size_t, std::vector<int>&, bool&> askPages;
        // Asks whether an export that makes several files may replace those that exist (the question, the answer); a Yes/No message box
        // unless a listener (a test) returns Handled.
        newui::Delegate<DocumentsController, const std::string&, bool&> askReplaceFiles;
        // Asks about what an export to the file of this name draws as a picture; the choice has the resolution it was drawn at. The export check
        // (exportcheckdialog) unless a listener (a test) returns Handled.
        // @reflect ignore=true
        newui::Delegate<DocumentsController, const std::string&, const DrawnPictures&, exportcheckdialog::Choice&> askPictures;
        void showTitle();

        bool busy() const { return busy_; }
        // What is running; meaningful while busy().
        const std::string& busyLabel() const { return busyLabel_; }
        // For work that runs outside this controller (a script) and must keep the document to itself.
        void setBusy(bool busy, const std::string& label);
        // While busy: says what is running and returns true.
        bool refuseWhileBusy();
        bool confirmReplaceFiles(const std::string& chosen, const std::vector<std::string>& paths);
        void cancelTask() { task_.cancel(); }

        static std::string fileNameOf(const std::string& path);

        // Whether the graph view is on show, which the saved view remembers. Nobody answers: no.
        newui::Delegate<DocumentsController, bool&> graphShown;
        // Shows or hides the graph view as a saved view says.
        newui::Delegate<DocumentsController, bool> showGraph;
        // The document may be closed or replaced: what is being edited goes into it now, so that it counts as an unsaved change.
        newui::Delegate<DocumentsController> onBeforeDiscard;
        // The document is about to be shown.
        newui::Delegate<DocumentsController> onShowing;
        // The canvas and graph view show the document that is there now (a load, or a script that replaced it).
        newui::Delegate<DocumentsController> onShown;
        // The document's page, name or palettes may be others: what lists them reads them again.
        newui::Delegate<DocumentsController> onPageChanged;
        // A file was just opened by openFile, before the question about damaged objects.
        newui::Delegate<DocumentsController> onOpened;
        // Save or Save As wrote the document (its dates and file version are new), on the UI thread after the save's task.
        newui::Delegate<DocumentsController> onSaved;
        // A file was opened or saved and put first in Settings::recentDocuments: the settings file should be written.
        newui::Delegate<DocumentsController> onRecentDocumentsChanged;
        // saveCopy finished: the path written and whether it was.
        newui::Delegate<DocumentsController, const std::string&, bool> onCopySaved;
        // recoverFile finished: the copy read and whether it was.
        newui::Delegate<DocumentsController, const std::string&, bool> onRecovered;

    protected:
        void beforeDestruction() override;

    private:
        void startDocument(const NewDocumentModel& settings);
        // Puts `file` (made absolute) first in the recent documents and fires onRecentDocumentsChanged.
        void useRecentDocument(const std::string& file);
        // The file to import, asked for in a file dialog titled `title` listing the readable formats, or only `formatId`'s when given; empty
        // when cancelled.
        std::string askImportFile(const std::string& title, const std::string& formatId, bool withPictures = false);
        // Calls `next` with the options to read `file` with: at once, or, for a format with pages, after counting them on the worker and
        // asking which when there are several. Says `cancelled` instead when the user stops it. `doing` ("Opening ") heads the hint.
        void choosePages(const std::string& file, const std::string& doing, const std::string& cancelled,
                         std::function<void(const FormatOptions&)> next);
        // The save dialog; empty when cancelled. Its two file types say where embedded pictures go, and the choice is kept.
        std::string askSavePath();
        // The part of importFile and placeFile after every question is answered.
        void startImport(const std::string& file, const FormatOptions& options);
        void startPlace(const std::string& file, const FormatOptions& options, BLPoint target);
        // The part of exportFile after the question about files that exist. `pictures`: what is drawn as a picture was agreed to.
        void startExport(const std::string& path, const FormatOptions& options, bool pictures);
        void checkPictures(const std::string& path, const FormatOptions& options, const std::shared_ptr<PreparedExport>& prepared);
        void reportExport(const std::string& path, const IoResult& result);
        // Selects the object of a shape and brings it into view on the canvas; its label, empty when it is gone.
        std::string showShape(const std::string& key);
        // Says and logs why an import failed, or says `cancelled`.
        void reportImportFailure(const IoResult& result, const std::string& cancelled, const std::string& failed);
        // The pointer in document units when it is over the page, else the middle of the canvas.
        BLPoint placePoint() const;
        // Where a new output node writes: beside the saved document, else where the user picks; empty when they cancel.
        std::string defaultOutputPath();
        // The canvas and graph view as they are now, for the file's "view" section; applyView puts a saved one back (no canvas part: fitted;
        // no graph part: the canvas shows). Both need a document to be open.
        ViewState captureView();
        void applyView(const ViewState& view);
        // Runs `work` (a load or save of the document) on the worker, ticking the progress into the hint bar; `finish` runs on the UI
        // thread with whether it succeeded.
        void runTask(const std::string& label, std::function<bool()> work, std::function<void(bool)> finish);
        // The warnings of an import or export to the message log; the hint `done` ("Opened drawing.svg"), with how many there were.
        void reportOutcome(const std::string& done, const std::vector<std::string>& warnings);
        bool tickTask();
        void finishTask(bool ok, const std::function<void(bool)>& finish);
        void cancelTimer();

        WorkspaceContext& context_;
        GraphView& graph_;
        TimelineController& timeline_;
        BackgroundTask task_;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        bool busy_ = false;
        std::string busyLabel_;
        int taskPercent_ = -1;
        bool recovered_ = false;
        std::map<std::string, FormatOptions> exportOptions_;   // by format id: what the options dialog showed last, for this session
    };

}
