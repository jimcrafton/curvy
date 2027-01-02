#include "curvy/ui/workspace/documentscontroller.h"

#include "curvy/ui/dialogs/exportoptionsdialog.h"
#include "curvy/ui/dialogs/newdocumentdialog.h"
#include "curvy/ui/dialogs/pdfpagesdialog.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/renderjob.h"
#include "curvy/io/drawingimport.h"

#include <jitnodes/graph/subnet.h>
#include <newui/dialogs.h>
#include <newui/dragndrop.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        struct PageSize {
            const char* command;
            const char* name;
            float width, height;
        };
        const PageSize kPages[] = {
            {"new.letter", "Letter", 612, 792}, {"new.a4", "A4", 595, 842}, {"new.fullhd", "Full HD", 1920, 1080}, {"new.square", "Square 1080", 1080, 1080}};

        FileDialogOptions saveAsOptions(const std::string& documentName, bool folderChosen) {
            FileDialogOptions options;
            options.title = "Save As";
            options.filters.push_back({"curvy documents", "*.curvy"});
            options.filters.push_back({"curvy documents, pictures in a folder beside", "*.curvy"});
            options.filter = folderChosen ? 1 : 0;
            options.defaultExtension = "curvy";
            options.defaultFileName = documentName + ".curvy";
            return options;
        }

        std::string stemOf(const std::string& path) {
            return std::filesystem::u8path(path).stem().u8string();
        }

    }

    DocumentsController::DocumentsController(WorkspaceContext& context, GraphView& graph, TimelineController& timeline)
        : context_(context), graph_(graph), timeline_(timeline) {
        connect(context_.document.onModifiedChanged, [this](newui::Document&) {
            if (!busy_) {   // a save or load flips the flag on its worker thread; its completion callback sets the title
                showTitle();
            }
            return SyncReturn::Handled;
        });
        context_.documents.setUnsavedChangesHandler([this](newui::Document&) {
            const DialogResult result = Dialog::showMessageBox(context_.frame.frameHandle(), "Save changes to " + context_.document.name() + "?", "Unsaved changes",
                                                              MessageBoxButtons::YesNoCancel, MessageBoxIcon::Warning);
            if (result == DialogResult::Yes) {
                context_.document.setViewState(captureView());
                return newui::UnsavedChangesChoice::Save;
            }
            return result == DialogResult::No ? newui::UnsavedChangesChoice::Discard : newui::UnsavedChangesChoice::Cancel;
        });
        context_.documents.setSavePathProvider([this](newui::Document&) {
            return askSavePath();
        });
        auto drops = std::make_unique<DropTarget>();
        connect(drops->onFilesDropped, [this](DropTarget&, const std::vector<std::wstring>& dropped) {
            std::vector<std::string> files;
            for (const std::wstring& file : dropped) {
                files.push_back(std::filesystem::path(file).u8string());
            }
            placeDropped(files, context_.canvas.toDocument(context_.canvas.screenToLocal(UIInputManager::instance().pointerScreenPosition())));
            return SyncReturn(SyncReturn::Handled);
        });
        context_.canvas.setDropTarget(std::move(drops));
    }

    void DocumentsController::beforeDestruction() {
        // The job's last act is a post to this controller: it must have ended before the queued posts are cancelled.
        task_.cancel();
        while (!task_.waitFor(std::chrono::seconds(30))) {
        }
        context_.loop.cancelPosts(this);
        cancelTimer();
        context_.document.setTaskProgress(nullptr);   // the progress goes with this controller, the document stays
        // These are plain functions that outlive this controller's connections.
        context_.documents.setUnsavedChangesHandler({});
        context_.documents.setSavePathProvider({});
    }

    void DocumentsController::registerFileCommands(CommandRegistry& commands) {
        commands.add(*this, "file.open", "Open", "File", [this] { openFile(); });
        commands.add(*this, "file.save", "Save", "File", [this] { saveFile(); });
        CommandRegistry::Entry& saveAs = commands.add(*this, "file.saveAs", "Save as...", "File", [this] { saveFileAs(); });
        saveAs.enabled = [this] { return context_.model.documentOpen(); };
        saveAs.bindings = {{"global", vkLetterS, kmCtrl | kmShift}};
        commands.add(*this, "file.import", "Import a drawing (SVG, ...) as a new document", "File", [this] { importFile(); });
        commands.add(*this, "file.place", "Place a drawing or a picture in this document", "File", [this] { placeFile(); }).enabled = [this] {
            return context_.model.documentOpen();
        };
        commands.add(*this, "file.placeImage", "Place a picture", "File", [this] { placePictures(); }).enabled = [this] { return context_.model.documentOpen(); };
        commands.add(*this, "file.placeLinkedImage", "Place a picture linked to its file", "File", [this] { placePictures({}, true); }).enabled = [this] {
            return context_.model.documentOpen();
        };
        commands.add(*this, "file.export", "Export to another format (SVG, ...)", "File", [this] { exportDialog(); });
        commands.add(*this, "file.importSvg", "Import SVG as a new document", "File", [this] { importFile(std::string(), "svg"); });
        commands.add(*this, "file.importPdf", "Import PDF / AI as a new document", "File", [this] { importFile(std::string(), "pdf"); });
        commands.add(*this, "file.exportSvg", "Export SVG", "File", [this] { exportDialog("svg"); });
        commands.add(*this, "file.exportPdf", "Export PDF", "File", [this] { exportDialog("pdf"); });
        commands.add(*this, "dialog.new", "New document...", "File", [this] { newDocumentDialog(); });
        commands.add(*this, "dialog.setup", "Document setup...", "File", [this] { documentSetup(); });
        commands.add(*this, "file.renderOutput", "Render output to disk", "File", [this] { renderOutput(); });
    }

    std::string DocumentsController::defaultOutputPath() {
        const SketchDocument& document = context_.document;
        if (document.hasFilePath()) {
            return RenderJob::defaultPath(document.filePath());
        }
        FileDialogOptions options;
        options.title = "Render frames to";
        options.filters.push_back({"OpenEXR frames", "*.exr"});
        options.filters.push_back({"PNG frames", "*.png"});
        options.defaultExtension = "exr";
        options.defaultFileName = document.name() + ".exr";
        std::string chosen;
        if (!Dialog::showSaveFile(context_.frame.frameHandle(), options, chosen) || chosen.empty()) {
            return {};
        }
        // The frame number goes before the extension: shot.exr renders shot.0001.exr, shot.0002.exr ...
        const std::filesystem::path picked = std::filesystem::u8path(chosen);
        const std::string extension = picked.has_extension() ? picked.extension().u8string() : std::string(".exr");
        return (picked.parent_path() / std::filesystem::u8path(picked.stem().u8string() + ".$F4" + extension)).u8string();
    }

    void DocumentsController::renderOutput(const NodeRef& node) {
        if (refuseWhileBusy()) {
            return;
        }
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to render");
            return;
        }
        SketchDocument& document = context_.document;
        if (node.valid() && node.scope != 0) {
            context_.model.say("Cannot render: an output node inside a layer or group is not rendered");
            return;
        }
        NodeRef output = node.valid() ? node : document.outputNode();
        if (!output.valid()) {
            const std::string path = defaultOutputPath();
            if (path.empty()) {
                return;
            }
            try {
                output = document.ensureOutputNode(path);
            } catch (const std::exception& problem) {
                context_.model.say(std::string("Cannot render: ") + problem.what());
                return;
            }
        }
        std::shared_ptr<RenderJob> job;
        try {
            job = std::make_shared<RenderJob>(document, output.id);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Cannot render: ") + problem.what());
            return;
        }
        const std::size_t total = job->frames().size();
        const std::string folder = std::filesystem::u8path(job->firstPath()).parent_path().u8string();
        const std::string label = "Rendering " + std::to_string(total) + (total == 1 ? " frame" : " frames");
        WorkspaceModel& model = context_.model;
        MessageLog& log = context_.log;
        // The work has its own copy of the graph, so the document stays free. The outcome reaches only the model and the log, which
        // outlive the task center, so a render may finish after this controller is gone.
        context_.tasks.enqueue("render", label,
                               [job, total, folder](TaskProgress& progress) {
                                   TaskResult result;
                                   std::vector<std::string> written;
                                   try {
                                       written = job->run(&progress);
                                   } catch (const std::exception& problem) {
                                       result.state = TaskState::failed;
                                       result.message = "Render stopped: " + std::string(problem.what());
                                       return result;
                                   }
                                   const std::string count = std::to_string(written.size()) + " of " + std::to_string(total);
                                   if (progress.cancelled()) {
                                       result.state = TaskState::cancelled;
                                       result.message = "Render cancelled after " + count + " frames";
                                   } else {
                                       result.message = "Rendered " + count + " frames to " + folder;
                                   }
                                   return result;
                               },
                               [&model, &log](const TaskInfo& info) {
                                   const Severity severity = info.state == TaskState::failed ? Severity::error
                                                             : info.state == TaskState::cancelled ? Severity::warning
                                                                                                  : Severity::info;
                                   const std::string text = info.message.empty() ? info.label + " " + taskStateName(info.state) : info.message;
                                   log.add(severity, "render", text);
                                   model.say(text);
                               });
        context_.model.say(context_.tasks.pending() > 1 ? label + " - queued" : label);
    }

    void DocumentsController::registerPageCommands(CommandRegistry& commands) {
        for (const PageSize& page : kPages) {
            commands.add(*this, page.command, std::string("New ") + page.name, "File", [this, &page] { newDocument(page.name, page.width, page.height); });
        }
    }

    std::string DocumentsController::fileNameOf(const std::string& path) {
        return std::filesystem::u8path(path).filename().u8string();
    }

    void DocumentsController::showTitle() {
        const bool open = context_.model.documentOpen();
        context_.frame.setTitle(open ? "curvy - " + context_.document.name() + (recovered_ ? " (recovered)" : "") + (context_.document.isModified() ? " *" : "")
                                     : "curvy");
        context_.model.setDocumentUnsaved(open && context_.document.isModified());
    }

    bool DocumentsController::confirmDiscard() {
        onBeforeDiscard(*this);
        if (!context_.model.documentOpen() || !context_.document.isModified()) {
            return true;
        }
        return context_.documents.confirmDiscardChanges(context_.document);
    }

    bool DocumentsController::canClose() {
        return !refuseWhileBusy() && confirmDiscard() && confirmStopTasks();
    }

    bool DocumentsController::confirmStopTasks() {
        const std::size_t pending = context_.tasks.pending();
        if (pending == 0) {
            return true;
        }
        const std::optional<TaskInfo> running = context_.tasks.current();
        std::string question = (running ? running->label : std::string("A task")) + " is still running";
        if (pending > 1) {
            question += " and " + std::to_string(pending - 1) + (pending == 2 ? " more is queued" : " more are queued");
        }
        question += ". Stop and close anyway?";
        bool stop = false;
        if (!askStopTasks.syncCallFirst(*this, question, stop).handled()) {
            stop = Dialog::showMessageBox(context_.frame.frameHandle(), question, "Background work", MessageBoxButtons::YesNo,
                                          MessageBoxIcon::Warning) == DialogResult::Yes;
        }
        if (stop) {
            context_.tasks.cancelAll();
        }
        return stop;
    }

    // The file dialog has asked about `chosen` itself.
    bool DocumentsController::confirmReplaceFiles(const std::string& chosen, const std::vector<std::string>& paths) {
        std::vector<std::string> existing;
        for (const std::string& path : paths) {
            std::error_code problem;
            if (path != chosen && std::filesystem::exists(std::filesystem::u8path(path), problem)) {
                existing.push_back(fileNameOf(path));
            }
        }
        if (existing.empty()) {
            return true;
        }
        const std::string question = existing.size() == 1
                                         ? existing.front() + " already exists. Replace it?"
                                         : std::to_string(existing.size()) + " of the " + std::to_string(paths.size()) + " files already exist (" +
                                               existing.front() + (existing.size() == 2 ? " and " + existing.back() : ", ...") + "). Replace them?";
        bool replace = false;
        if (!askReplaceFiles.syncCallFirst(*this, question, replace).handled()) {
            replace = Dialog::showMessageBox(context_.frame.frameHandle(), question, "Export", MessageBoxButtons::YesNo, MessageBoxIcon::Warning) ==
                      DialogResult::Yes;
        }
        return replace;
    }

    void DocumentsController::setBusy(bool busy, const std::string& label) {
        busy_ = busy;
        busyLabel_ = label;
    }

    bool DocumentsController::refuseWhileBusy() {
        if (busy_) {
            context_.model.say(busyLabel_ + " - wait for it to finish, or press Esc to cancel");
        }
        return busy_;
    }

    // ---- Open and save, on a worker ----

    void DocumentsController::runTask(const std::string& label, std::function<bool()> work, std::function<void(bool)> finish) {
        busy_ = true;
        busyLabel_ = label;
        taskPercent_ = -1;
        context_.document.setTaskProgress(&task_.progress());
        context_.model.say(label + " - Esc cancels");
        const bool started = task_.start([this, work = std::move(work), finish = std::move(finish)](TaskProgress&) {
            bool ok = false;
            try {
                ok = work();
            } catch (...) {
            }
            context_.loop.post(this, [this, ok, finish]() {
                finishTask(ok, finish);
            });
        });
        if (!started) {
            busy_ = false;
            context_.document.setTaskProgress(nullptr);
            return;
        }
        timer_ = context_.loop.postDelayed(std::chrono::milliseconds(33), [this]() { return tickTask(); });
    }

    bool DocumentsController::tickTask() {
        if (!busy_) {
            timer_ = RunLoop::kInvalidTimerHandle;
            return true;
        }
        const float fraction = task_.progress().fraction();
        const int percent = fraction < 0.0f ? -1 : int(fraction * 100.0f);
        if (percent != taskPercent_) {
            taskPercent_ = percent;
            context_.model.say(busyLabel_ + (percent < 0 ? std::string() : " " + std::to_string(percent) + "%") + " - Esc cancels");
        }
        return false;
    }

    void DocumentsController::finishTask(bool ok, const std::function<void(bool)>& finish) {
        task_.waitFor(std::chrono::seconds(10));   // the worker posted this as its last act: it is ending
        cancelTimer();
        busy_ = false;
        context_.document.setTaskProgress(nullptr);
        if (finish) {
            finish(ok);
        }
    }

    void DocumentsController::cancelTimer() {
        if (timer_ != RunLoop::kInvalidTimerHandle) {
            context_.loop.cancelDelayed(timer_);
            timer_ = RunLoop::kInvalidTimerHandle;
        }
    }

    void DocumentsController::showDocument() {
        onShowing(*this);
        context_.canvas.setDocument(&context_.document);
        graph_.setDocument(&context_.document);
        context_.model.setDocument(true, context_.document.name());
        onShown(*this);
        onPageChanged(*this);
        showTitle();
        timeline_.documentShown();
        applyView(context_.document.viewState());
        context_.canvas.style().markDirty();
    }

    ViewState DocumentsController::captureView() {
        ViewState view;
        if (!context_.model.documentOpen()) {
            return view;
        }
        const CanvasView& canvas = context_.canvas;
        if (!canvas.centered()) {
            view.canvas = CanvasViewState{canvas.zoom(), canvas.panX(), canvas.panY()};
        }
        view.graph = graph_.state();
        bool shown = false;
        graphShown.syncCallFirst(*this, shown);
        view.graph->open = shown;
        view.activeLayer = graph_.selectionModel().activeLayer();
        for (const PointSelection& part : graph_.selectionModel().points()) {
            PointsViewState points;
            points.path.push_back(part.node.id);
            for (NodeRef up = context_.document.parentOfScope(part.node.scope); up.valid(); up = context_.document.parentOfScope(up.scope)) {
                points.path.insert(points.path.begin(), up.id);
            }
            for (const std::size_t anchor : part.anchors) {
                points.anchors.push_back(std::uint32_t(anchor));
            }
            view.points.push_back(std::move(points));
        }
        return view;
    }

    void DocumentsController::applyView(const ViewState& view) {
        if (view.canvas) {
            context_.canvas.setZoom(view.canvas->zoom);
            context_.canvas.setPan(view.canvas->panX, view.canvas->panY);
        } else {
            context_.canvas.zoomToFit(1.0f);
        }
        if (view.graph) {
            graph_.restore(*view.graph);
        }
        showGraph.syncCall(*this, view.graph && view.graph->open);
        graph_.selectionModel().setActiveLayer(view.activeLayer);
        std::vector<PointSelection> chosen;
        for (const PointsViewState& points : view.points) {
            NodeRef node(0, points.path.front());
            for (std::size_t i = 1; i < points.path.size() && context_.document.hasNode(node); ++i) {
                const bool holds = dynamic_cast<const jitnodes::SubnetNode*>(&context_.document.node(node)) != nullptr;
                node = holds ? NodeRef(context_.document.scopeOfSubnet(node), points.path[i]) : kNoNode;
            }
            if (context_.document.hasNode(node)) {
                chosen.push_back(PointSelection{node, std::set<std::size_t>(points.anchors.begin(), points.anchors.end())});
            }
        }
        graph_.selectionModel().setPoints(chosen);
        graph_.selectionModel().prune();
    }

    void DocumentsController::openFile(const std::string& path) {
        if (refuseWhileBusy()) {
            return;
        }
        std::string file = path;
        if (file.empty()) {
            FileDialogOptions options;
            options.title = "Open";
            std::string readable = "*.curvy";
            const std::vector<FileFilter> formats = context_.formats.openFilters();
            for (std::size_t i = 1; i < formats.size(); ++i) {   // the first is the formats' own "All readable files"
                readable += ";" + formats[i].patterns;
            }
            options.filters.push_back({"Drawings", readable});
            options.filters.push_back({"curvy documents", "*.curvy"});
            for (std::size_t i = 1; i < formats.size(); ++i) {
                options.filters.push_back({formats[i].name, formats[i].patterns});
            }
            options.filters.push_back({"All Files", "*.*"});
            if (!Dialog::showOpenFile(context_.frame.frameHandle(), options, file) || file.empty()) {
                return;
            }
        }
        if (context_.formats.reads(file)) {
            importFile(file);
            return;
        }
        if (!confirmDiscard()) {
            return;
        }
        // The worker rewrites the document, so the canvas lets go of it until the load is over.
        const bool wasOpen = context_.model.documentOpen();
        const ViewState previousView = captureView();
        context_.document.removeView(&context_.canvas);
        context_.document.removeView(&graph_);
        context_.canvas.setDocument(nullptr);
        graph_.setDocument(nullptr);
        runTask("Opening " + fileNameOf(file), [this, file]() { return context_.document.load(file); }, [this, file, wasOpen, previousView](bool ok) {
            context_.document.addView(&context_.canvas);
            context_.document.addView(&graph_);
            if (ok) {
                recovered_ = false;
                showDocument();
                context_.model.say("Opened " + fileNameOf(file));
                useRecentDocument(file);
                onOpened(*this);
                offerObjectRepair();
            } else {
                if (wasOpen) {
                    context_.document.setViewState(previousView);
                    showDocument();   // a refused or cancelled load leaves the document as it was
                }
                if (task_.progress().cancelled()) {
                    context_.model.say("Open cancelled");
                } else {
                    const std::string problem = "Could not open " + fileNameOf(file) + ": " + context_.document.lastError();
                    context_.log.error("file", problem);
                    context_.model.say(problem);
                }
            }
        });
    }

    void DocumentsController::offerObjectRepair() {
        const auto& problems = context_.document.objectProblems();
        if (problems.empty()) {
            return;
        }
        std::string text = std::to_string(problems.size()) + (problems.size() == 1 ? " layer or group in this file is damaged:\n\n" : " layers and groups in this file are damaged:\n\n");
        for (std::size_t i = 0; i < problems.size() && i < 5; ++i) {
            text += problems[i].text + "\n";
        }
        if (problems.size() > 5) {
            text += "and " + std::to_string(problems.size() - 5) + " more\n";
        }
        text += "\nRepair them? Repairing changes their structure, which may undo something that was done on purpose. You can undo it afterwards.";
        if (Dialog::showMessageBox(context_.frame.frameHandle(), text, "Damaged objects", MessageBoxButtons::YesNo, MessageBoxIcon::Warning) == DialogResult::Yes) {
            context_.document.repairObjectProblems();
            context_.model.say("Repaired the damaged objects");
        } else {
            context_.model.say("Opened " + std::to_string(problems.size()) + " damaged object(s) without repairing them");
        }
    }

    // ---- Other formats (docs/io-plan.md IO-2) ----

    void DocumentsController::reportOutcome(const std::string& done, const std::vector<std::string>& warnings) {
        for (const std::string& warning : warnings) {
            context_.log.add(Severity::warning, "file", done + ": " + warning);
        }
        if (warnings.empty()) {
            context_.model.say(done);
        } else {
            context_.model.say(done + " with " + std::to_string(warnings.size()) + (warnings.size() == 1 ? " warning" : " warnings") + ": see the log");
        }
    }

    void DocumentsController::placePictures(const std::vector<std::string>& files, bool linked, std::optional<BLPoint> at) {
        if (refuseWhileBusy()) {
            return;
        }
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to place a picture in");
            return;
        }
        const NodeRef planned = context_.document.drawingTarget(graph_.selectionModel(), false);
        if (planned.valid() && context_.document.itemLocked(planned)) {
            context_.model.say("'" + context_.document.itemLabel(planned) + "' is locked: unlock it to place a picture in it");
            return;
        }
        const BLPoint target = at ? *at : placePoint();   // before the file dialog moves the pointer
        std::vector<std::string> chosen = files;
        if (chosen.empty()) {
            FileDialogOptions options;
            options.title = linked ? "Place a linked picture" : "Place a picture";
            options.filters.push_back({"Pictures", pictures::filePatterns()});
            options.filters.push_back({"All Files", "*.*"});
            std::string file;
            if (!Dialog::showOpenFile(context_.frame.frameHandle(), options, file) || file.empty()) {
                return;
            }
            chosen.push_back(file);
        }
        struct Read {
            std::vector<PictureHandle> pictures;
            std::vector<std::string> problems;
        };
        auto read = std::make_shared<Read>();
        const std::string what = chosen.size() == 1 ? fileNameOf(chosen.front()) : std::to_string(chosen.size()) + " pictures";
        TaskProgress& progress = task_.progress();
        runTask("Placing " + what,
                [chosen, linked, read, &progress]() {
                    for (std::size_t i = 0; i < chosen.size() && !progress.cancelled(); ++i) {
                        std::string problem;
                        PictureHandle picture = linked ? pictures::link(chosen[i], &problem) : pictures::embed(chosen[i], &problem);
                        if (picture != nullptr) {
                            read->pictures.push_back(std::move(picture));
                        } else {
                            read->problems.push_back(fileNameOf(chosen[i]) + " was not placed: " + problem);
                        }
                        progress.set(float(i + 1) / float(chosen.size()));
                    }
                    return !read->pictures.empty();
                },
                [this, what, read, target](bool) {
                    if (task_.progress().cancelled()) {
                        context_.model.say("Place cancelled");
                        return;
                    }
                    if (read->pictures.empty()) {
                        for (const std::string& problem : read->problems) {
                            context_.log.error("file", problem);
                        }
                        context_.model.say(read->problems.empty() ? "Nothing to place" : read->problems.front());
                        return;
                    }
                    SketchDocument& document = context_.document;
                    std::vector<NodeRef> placed;
                    try {
                        const std::size_t mark = document.undoStack().depth();
                        const NodeRef parent = document.drawingTarget(graph_.selectionModel());
                        const jitnodes::Matrix2D inverse = document.contentToDocument(parent).inverse();
                        for (std::size_t i = 0; i < read->pictures.size(); ++i) {
                            constexpr double kStep = 20.0;
                            const auto [x, y] = inverse.apply(target.x + kStep * double(i), target.y + kStep * double(i));
                            placed.push_back(document.addImage(parent, read->pictures[i], document.placedPictureBox(*read->pictures[i], BLPoint(x, y))));
                        }
                        document.undoStack().mergeSince(mark, "Place " + what);
                    } catch (const std::exception& problem) {
                        context_.model.say("Could not place " + what + ": " + problem.what());
                        return;
                    }
                    graph_.selectionModel().selectNodes(placed, SelectionModel::Combine::Replace);
                    reportOutcome("Placed " + what, read->problems);
                });
    }

    void DocumentsController::placeDropped(const std::vector<std::string>& files, const BLPoint& at) {
        std::vector<std::string> images;
        for (const std::string& file : files) {
            if (pictures::isPictureFile(file)) {
                images.push_back(file);
            }
        }
        if (!images.empty()) {
            placePictures(images, false, at);
            return;
        }
        for (const std::string& file : files) {
            if (context_.formats.reads(file)) {
                placeFile(file, at);
                return;
            }
        }
        context_.model.say(files.empty() ? "Nothing to place" : "Cannot place " + fileNameOf(files.front()) + ": it is neither a picture nor a drawing curvy reads");
    }

    std::string DocumentsController::askImportFile(const std::string& title, const std::string& formatId, bool withPictures) {
        FileDialogOptions options;
        options.title = title;
        const FileFormat* only = formatId.empty() ? nullptr : context_.formats.format(formatId);
        for (const FileFilter& filter : context_.formats.openFilters()) {
            if (only == nullptr || filter.name == only->info().name) {
                options.filters.push_back({filter.name, filter.patterns});
            }
        }
        if (withPictures) {
            if (!options.filters.empty()) {
                options.filters.front().pattern += ";" + pictures::filePatterns();   // the first lists everything that can be read
            }
            options.filters.push_back({"Pictures", pictures::filePatterns()});
        }
        options.filters.push_back({"All Files", "*.*"});
        std::string file;
        return Dialog::showOpenFile(context_.frame.frameHandle(), options, file) ? file : std::string();
    }

    void DocumentsController::reportImportFailure(const IoResult& result, const std::string& cancelled, const std::string& failed) {
        if (result.cancelled || task_.progress().cancelled()) {
            context_.model.say(cancelled);
            return;
        }
        const std::string problem = failed + ": " + result.problem;
        context_.log.error("file", problem);
        context_.model.say(problem);
    }

    BLPoint DocumentsController::placePoint() const {
        const CanvasView& canvas = context_.canvas;
        const Rect client = canvas.getClientBounds();
        const Point pointer = canvas.screenToLocal(UIInputManager::instance().pointerScreenPosition());
        if (client.contains(pointer)) {
            const BLPoint at = canvas.toDocument(pointer);
            if (context_.document.artboardAt(at)) {
                return at;
            }
        }
        return canvas.toDocument(Point(client.left() + client.width() * 0.5f, client.top() + client.height() * 0.5f));
    }

    void DocumentsController::placeFile(const std::string& path, std::optional<BLPoint> at) {
        if (refuseWhileBusy()) {
            return;
        }
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to place a drawing in");
            return;
        }
        const BLPoint target = at ? *at : placePoint();   // before the file dialog moves the pointer
        const std::string file = path.empty() ? askImportFile("Place", std::string(), true) : path;
        if (file.empty()) {
            return;
        }
        if (pictures::isPictureFile(file)) {
            placePictures({file}, false, target);
            return;
        }
        choosePages(file, "Placing ", "Place cancelled", [this, file, target](const FormatOptions& options) { startPlace(file, options, target); });
    }

    void DocumentsController::choosePages(const std::string& file, const std::string& doing, const std::string& cancelled,
                                          std::function<void(const FormatOptions&)> next) {
        if (!context_.formats.hasPages(file)) {
            next(FormatOptions());
            return;
        }
        auto count = std::make_shared<std::size_t>(0);
        const FormatRegistry& formats = context_.formats;
        TaskProgress& progress = task_.progress();
        runTask(doing + fileNameOf(file),
                [&formats, &progress, file, count]() {
                    *count = formats.pageCount(file, progress);
                    return true;
                },
                [this, file, cancelled, count, next = std::move(next)](bool) {
                    FormatOptions options;
                    bool go = !task_.progress().cancelled();
                    if (go && *count > 1) {
                        std::vector<int> pages;
                        if (!askPages.syncCallFirst(*this, fileNameOf(file), *count, pages, go).handled()) {
                            go = pdfpagesdialog::run(context_.frame, fileNameOf(file), *count, pages);
                        }
                        options.set("pages", pages);
                    }
                    if (go) {
                        next(options);   // a file that cannot be read goes on too: the reader says why
                    } else {
                        context_.model.say(cancelled);
                    }
                });
    }

    void DocumentsController::startPlace(const std::string& file, const FormatOptions& options, BLPoint target) {
        SketchDocument* scratch = createOwned<SketchDocument>();
        auto drawing = std::make_shared<ImportedDrawing>();
        const FormatRegistry& formats = context_.formats;
        TaskProgress& progress = task_.progress();
        runTask("Placing " + fileNameOf(file),
                [&formats, &progress, scratch, file, options, drawing]() {
                    *drawing = readDrawing(formats, file, *scratch, options, progress);
                    return drawing->result.ok;
                },
                [this, scratch, file, drawing, target](bool ok) {
                    const std::string name = fileNameOf(file);
                    scratch->free();
                    std::vector<NodeRef> placed;
                    if (ok) {
                        try {
                            placed = placeDrawing(context_.document, *drawing, file, target);
                        } catch (const std::exception& problem) {
                            ok = false;
                            drawing->result.problem = problem.what();
                        }
                    }
                    if (!ok) {
                        reportImportFailure(drawing->result, "Place cancelled", "Could not place " + name);
                        return;
                    }
                    if (placed.empty()) {
                        reportOutcome("Nothing to place in " + name, drawing->result.warnings);
                        return;
                    }
                    graph_.selectionModel().selectNodes(placed, SelectionModel::Combine::Replace);
                    reportOutcome("Placed " + name, drawing->result.warnings);
                    if (drawing->hasMetadata) {
                        context_.log.add(Severity::info, "file", "Placed " + name + ": its title, authors and other metadata were not added to the document");
                    }
                });
    }

    void DocumentsController::importFile(const std::string& path, const std::string& formatId) {
        if (refuseWhileBusy()) {
            return;
        }
        const std::string file = path.empty() ? askImportFile("Import", formatId) : path;
        if (file.empty() || !confirmDiscard()) {
            return;
        }
        choosePages(file, "Opening ", "Open cancelled", [this, file](const FormatOptions& options) { startImport(file, options); });
    }

    void DocumentsController::startImport(const std::string& file, const FormatOptions& options) {
        // The reader fills a scratch document nothing shows; the shown document is not touched until it has finished.
        SketchDocument* scratch = createOwned<SketchDocument>();
        auto result = std::make_shared<IoResult>();
        const FormatRegistry& formats = context_.formats;
        TaskProgress& progress = task_.progress();
        runTask("Opening " + fileNameOf(file),
                [&formats, &progress, scratch, file, options, result]() {
                    *result = formats.importFile(file, *scratch, options, progress);
                    return result->ok;
                },
                [this, scratch, file, result](bool ok) {
                    if (ok) {
                        try {
                            context_.document.adoptImport(*scratch, stemOf(file));
                        } catch (const std::exception& problem) {
                            ok = false;
                            result->problem = problem.what();
                        }
                    }
                    scratch->free();
                    if (ok) {
                        recovered_ = false;
                        showDocument();
                        reportOutcome("Opened " + fileNameOf(file), result->warnings);
                        onOpened(*this);
                    } else {
                        reportImportFailure(*result, "Open cancelled", "Could not open " + fileNameOf(file));
                    }
                });
    }

    void DocumentsController::exportDialog(const std::string& formatId) {
        if (refuseWhileBusy()) {
            return;
        }
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to export");
            return;
        }
        const FileFormat* only = formatId.empty() ? nullptr : context_.formats.format(formatId);
        std::vector<FileFilter> formats;
        for (const FileFilter& filter : context_.formats.exportFilters()) {
            if (only == nullptr || filter.name == only->info().name) {
                formats.push_back(filter);
            }
        }
        if (formats.empty()) {
            context_.model.say("No format can be exported");
            return;
        }
        FileDialogOptions options;
        options.title = "Export";
        for (const FileFilter& filter : formats) {
            options.filters.push_back({filter.name, filter.patterns});
        }
        const std::string extension = formats.front().patterns.substr(formats.front().patterns.find('.') + 1);
        options.defaultExtension = extension.substr(0, extension.find(';'));
        options.defaultFileName = context_.document.name() + "." + options.defaultExtension;
        std::string file;
        if (!Dialog::showSaveFile(context_.frame.frameHandle(), options, file) || file.empty()) {
            return;
        }
        FileFormat* format = context_.formats.writerFor(file);
        if (format == nullptr) {
            context_.model.say("No format writes " + fileNameOf(file) + ": give it one of the extensions the dialog lists");
            return;
        }
        FormatOptions& remembered = exportOptions_[format->info().id];
        const std::vector<FormatOption> described = format->exporter()->exportOptions();
        const bool hasFrame = std::any_of(described.begin(), described.end(), [](const FormatOption& option) {
            return option.key == "frame" && std::holds_alternative<int>(option.defaultValue);
        });
        const int current = int(std::llround(context_.document.network().time() * context_.document.frameRate()));
        FormatOptions shown = remembered;
        if (hasFrame && shown.get<int>("frame", -1) < 0) {
            shown.set("frame", current);   // the dialog shows the frame number; -1 (the current frame) stays for the CLI and Python
        }
        if (!described.empty() && !exportoptionsdialog::run(context_.frame, format->info().name + " options", fileNameOf(file), described, shown)) {
            return;
        }
        remembered = shown;
        if (hasFrame && shown.get<int>("frame", -1) == current) {
            remembered.set("frame", -1);   // left at the current frame: the next export follows the document's frame
        }
        exportFile(file, shown);
    }

    void DocumentsController::exportFile(const std::string& path, const FormatOptions& options) {
        if (refuseWhileBusy()) {
            return;
        }
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to export");
            return;
        }
        if (!confirmReplaceFiles(path, context_.formats.exportPaths(context_.document, path, options))) {
            context_.model.say("Export cancelled");
            return;
        }
        startExport(path, options, false);
    }

    void DocumentsController::startExport(const std::string& path, const FormatOptions& options, bool pictures) {
        auto prepared = std::make_shared<PreparedExport>();
        const FormatRegistry& formats = context_.formats;
        TaskProgress& progress = task_.progress();
        SketchDocument& document = context_.document;
        runTask("Exporting " + fileNameOf(path),
                [&formats, &progress, &document, path, options, pictures, prepared]() {
                    document.runLocked([&](const SketchDocument& locked) { *prepared = formats.prepareExport(locked, path, options, progress); });
                    if (pictures || prepared->result.pictures.empty()) {
                        prepared->result = formats.writeExport(*prepared);
                    }
                    return prepared->result.ok;
                },
                [this, path, options, pictures, prepared](bool ok) {
                    if (ok && !pictures && !prepared->result.pictures.empty()) {
                        checkPictures(path, options, prepared);
                    } else {
                        reportExport(path, prepared->result);
                    }
                });
    }

    void DocumentsController::checkPictures(const std::string& path, const FormatOptions& options, const std::shared_ptr<PreparedExport>& prepared) {
        const DrawnPictures& pictures = prepared->result.pictures;
        const FormatInfo& format = context_.formats.writerFor(path)->info();
        const int drawnAt = options.get<int>(Exporter::kPictureResolution, Exporter::kDefaultResolution);
        exportcheckdialog::Choice choice;
        choice.resolution = drawnAt;
        if (!askPictures.syncCallFirst(*this, fileNameOf(path), pictures, choice).handled()) {
            choice = exportcheckdialog::run(context_.frame, format.name, fileNameOf(path), pictures, drawnAt);
        }
        if (choice.answer == exportcheckdialog::Answer::Show && choice.shown < pictures.entries().size()) {
            const std::string shown = showShape(pictures.entries()[choice.shown].key);
            context_.model.say(shown.empty() ? std::string("Export cancelled") : "Export cancelled: " + shown + " is selected");
            return;
        }
        if (choice.answer != exportcheckdialog::Answer::Export) {
            context_.model.say("Export cancelled");
            return;
        }
        if (choice.resolution != drawnAt) {
            exportOptions_[format.id].set(Exporter::kPictureResolution, choice.resolution);
            FormatOptions changed = options;
            changed.set(Exporter::kPictureResolution, choice.resolution);
            startExport(path, changed, true);
            return;
        }
        const FormatRegistry& formats = context_.formats;
        runTask("Exporting " + fileNameOf(path),
                [&formats, prepared]() {
                    prepared->result = formats.writeExport(*prepared);
                    return prepared->result.ok;
                },
                [this, path, prepared](bool) { reportExport(path, prepared->result); });
    }

    void DocumentsController::reportExport(const std::string& path, const IoResult& result) {
        showTitle();
        if (result.ok) {
            const std::size_t count = result.files.size();
            reportOutcome(count > 1 ? "Exported " + std::to_string(count) + " files, " + fileNameOf(result.files.front()) + " the first"
                                    : "Exported " + fileNameOf(count == 1 ? result.files.front() : path),
                          result.warnings);
        } else if (result.cancelled || task_.progress().cancelled()) {
            context_.model.say("Export cancelled");
        } else {
            const std::string problem = "Could not export " + fileNameOf(path) + ": " +
                                        (result.problem.empty() ? std::string("the document is busy") : result.problem);
            context_.log.error("file", problem);
            context_.model.say(problem);
        }
    }

    std::string DocumentsController::showShape(const std::string& key) {
        SketchDocument& document = context_.document;
        const NodeRef made = document.nodeForShapeKey(key);
        const NodeRef object = made.valid() ? document.itemOf(made) : kNoNode;
        SelectionModel& selection = graph_.selectionModel();
        if (!object.valid() || !selection.reveal(object)) {
            return std::string();
        }
        showGraph(*this, false);
        if (const jitnodes::GeometryHandle artwork = document.artwork()) {
            std::vector<jitnodes::ShapeRange> shapes;
            for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
                if (selection.isShapeKeySelected(std::string(shape.key))) {
                    shapes.push_back(shape);
                }
            }
            if (const std::optional<BLBox> box = ArtworkPainter::boundsOf(*artwork, shapes, 0.0, 0.0, 1.0)) {
                context_.canvas.showBox(*box);
            }
        }
        return objectLabel(document.node(object));
    }

    std::string DocumentsController::askSavePath() {
        SketchDocument& document = context_.document;
        std::size_t kind = 0;
        std::string file;
        if (!Dialog::showSaveFile(context_.frame.frameHandle(), saveAsOptions(document.name(), document.pictureStorage() == SketchDocument::PictureStorage::Folder),
                                  file, &kind)) {
            return std::string();
        }
        document.setPictureStorage(kind == 1 ? SketchDocument::PictureStorage::Folder : SketchDocument::PictureStorage::Package);
        return file;
    }

    void DocumentsController::saveFileAs() {
        if (refuseWhileBusy()) {
            return;
        }
        const std::string file = askSavePath();
        if (!file.empty()) {
            saveFile(file);
        }
    }

    void DocumentsController::saveFile(const std::string& path) {
        if (refuseWhileBusy()) {
            return;
        }
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to save");
            return;
        }
        std::string file = path;
        if (file.empty() && context_.document.hasFilePath()) {
            file = context_.document.filePath();
        }
        if (file.empty()) {
            file = askSavePath();
            if (file.empty()) {
                return;
            }
        }
        context_.document.setViewState(captureView());
        context_.document.setSnapshot(encodePng(renderPageSnapshot(context_.document)));
        runTask("Saving " + fileNameOf(file), [this, file]() { return context_.document.save(file); }, [this, file](bool ok) {
            if (ok) {
                recovered_ = false;
            }
            showTitle();
            if (ok) {
                context_.model.say("Saved " + fileNameOf(file));
                useRecentDocument(file);
                onSaved(*this);
            } else if (task_.progress().cancelled()) {
                context_.model.say("Save cancelled");
            } else {
                const std::string problem = "Could not save " + fileNameOf(file) + ": " + context_.document.lastError();
                context_.log.error("file", problem);
                context_.model.say(problem);
            }
        });
    }

    void DocumentsController::saveCopy(const std::string& path) {
        if (busy_ || !context_.model.documentOpen() || path.empty()) {
            return;
        }
        context_.document.setViewState(captureView());
        runTask("Autosaving " + context_.document.name(), [this, path]() { return context_.document.saveCopy(path); }, [this, path](bool ok) {
            if (ok) {
                context_.model.say("Autosaved " + context_.document.name());
            } else if (!task_.progress().cancelled()) {
                const std::string problem = "Could not autosave " + context_.document.name() + ": " + context_.document.lastError();
                context_.log.error("file", problem);
                context_.model.say(problem);
            } else {
                context_.model.say("Autosave cancelled");
            }
            onCopySaved(*this, path, ok);
        });
    }

    void DocumentsController::saveCopyNow(const std::string& path) {
        if (busy_ || !context_.model.documentOpen() || path.empty()) {
            return;
        }
        context_.document.setViewState(captureView());
        const bool ok = context_.document.saveCopy(path);
        if (!ok) {
            const std::string problem = "Could not autosave " + context_.document.name() + ": " + context_.document.lastError();
            context_.log.error("file", problem);
            context_.model.say(problem);
        }
        onCopySaved(*this, path, ok);
    }

    void DocumentsController::recoverFile(const std::string& copy, const std::string& asPath) {
        if (refuseWhileBusy() || !confirmDiscard()) {
            return;
        }
        const bool wasOpen = context_.model.documentOpen();
        const ViewState previousView = captureView();
        context_.document.removeView(&context_.canvas);
        context_.document.removeView(&graph_);
        context_.canvas.setDocument(nullptr);
        graph_.setDocument(nullptr);
        const std::string shown = asPath.empty() ? fileNameOf(copy) : fileNameOf(asPath);
        runTask("Recovering " + shown, [this, copy, asPath]() { return context_.document.recover(copy, asPath); },
                [this, copy, shown, wasOpen, previousView](bool ok) {
            context_.document.addView(&context_.canvas);
            context_.document.addView(&graph_);
            if (ok) {
                recovered_ = true;
                showDocument();
                context_.model.say("Recovered " + shown + ": save it to keep it");
            } else {
                if (wasOpen) {
                    context_.document.setViewState(previousView);
                    showDocument();
                }
                const std::string problem = "Could not recover " + shown + ": " + context_.document.lastError();
                context_.log.error("file", problem);
                context_.model.say(problem);
            }
            onRecovered(*this, copy, ok);
        });
    }

    void DocumentsController::useRecentDocument(const std::string& file) {
        std::error_code problem;
        const std::filesystem::path full = std::filesystem::absolute(std::filesystem::u8path(file), problem);
        context_.settings.addRecentDocument(problem ? file : full.lexically_normal().u8string());
        onRecentDocumentsChanged(*this);
    }

    // ---- New and setup ----

    void DocumentsController::newDocument(const std::string& name, float width, float height) {
        NewDocumentModel settings;
        settings.loadSetup(double(width), double(height), 72.0, ColorSpace::RGB, PageBackground::White, context_.settings.defaultUnits.length);
        settings.setName(name);
        startDocument(settings);
    }

    void DocumentsController::startDocument(const NewDocumentModel& settings) {
        if (!confirmDiscard()) {
            return;
        }
        recovered_ = false;
        onShowing(*this);
        const newui::Color page = settings.background() == PageBackground::Transparent ? newui::Color(1.0f, 1.0f, 1.0f, 0.0f) : newui::Color(1.0f, 1.0f, 1.0f, 1.0f);
        context_.document.newBlank(settings.name(), float(settings.widthPoints()), float(settings.heightPoints()), float(settings.ppi()), settings.colorMode(), page,
                                   DocumentUnits{settings.unit(), context_.settings.defaultUnits.angle}, context_.settings.defaultAuthor);
        context_.canvas.setDocument(&context_.document);
        graph_.setDocument(&context_.document);
        context_.canvas.zoomToFit(1.0f);
        context_.model.setDocument(true, settings.name());
        onPageChanged(*this);
        showTitle();
        timeline_.documentShown();
        context_.canvas.style().markDirty();
        context_.model.say("New " + settings.name());
    }

    bool DocumentsController::newDocumentDialog() {
        NewDocumentModel settings;
        if (!newdocdialog::run(context_.frame, settings)) {
            return false;
        }
        startDocument(settings);
        return true;
    }

    bool DocumentsController::documentSetup() {
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to set up");
            return false;
        }
        SketchDocument& document = context_.document;
        const newui::Color white(1.0f, 1.0f, 1.0f, 1.0f);
        PageBackground background = PageBackground::White;
        if (document.pageTransparent()) {
            background = PageBackground::Transparent;
        } else if (!(document.pageColor() == white)) {
            background = PageBackground::CurrentFill;
        }
        NewDocumentModel settings;
        settings.loadSetup(double(document.pageWidth()), double(document.pageHeight()), double(document.ppi()), document.colorMode(), background,
                           document.units().length);
        settings.setName(document.name());
        if (!newdocdialog::runSetup(context_.frame, settings, true)) {
            return false;
        }
        if (!settings.name().empty()) {
            document.setName(settings.name());
        }
        document.setPageSize(float(settings.widthPoints()), float(settings.heightPoints()));
        context_.canvas.zoomToFit(1.0f);
        document.setPpi(float(settings.ppi()));
        document.setUnits(DocumentUnits{settings.unit(), document.units().angle});
        document.setColorMode(settings.colorMode());
        switch (settings.background()) {
            case PageBackground::Transparent:
                document.setPageColor(newui::Color(1.0f, 1.0f, 1.0f, 0.0f));
                break;
            case PageBackground::CurrentFill:
                if (background != PageBackground::CurrentFill) {   // an existing custom color stays when it is unchanged
                    document.setPageColor(white);
                }
                break;
            default:
                document.setPageColor(white);
                break;
        }
        context_.model.setDocument(true, document.name());
        onPageChanged(*this);
        showTitle();
        context_.canvas.style().markDirty();
        context_.model.say("Document setup changed");
        return true;
    }

}
