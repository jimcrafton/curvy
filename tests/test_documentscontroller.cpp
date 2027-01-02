#include "testsupport.h"

#include "curvy/ui/workspace/activitycontroller.h"
#include "curvy/ui/workspace/activitypanel.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace {

    class DocumentsControllerTest : public curvytest::WorkspaceTest {
    protected:
        void TearDown() override {
            WorkspaceTest::TearDown();
            std::filesystem::remove(file_);
        }

        curvy::DocumentsController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::DocumentsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no DocumentsController");
        }

        void record(newui::Delegate<curvy::DocumentsController>& delegate, const char* name) {
            delegate += [this, name](curvy::DocumentsController&) {
                events_.push_back(name);
                return newui::SyncReturn::Handled;
            };
        }

        void recordAll() {
            record(controller().onShowing, "showing");
            record(controller().onShown, "shown");
            record(controller().onPageChanged, "page");
            record(controller().onOpened, "opened");
        }

        // Starts `task` with the run loop running and returns once nothing is busy and no background task runs or waits.
        void runUntilIdle(const std::function<void()>& task) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &task]() {
                task();
                loop.postDelayed(std::chrono::milliseconds(20), [this, &loop]() {
                    if (window().busy() || tasks().pending() > 0) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }

        curvy::TaskCenter& tasks() { return window().activity().tasks(); }
        curvy::MessageLog& log() { return window().activity().log(); }

        // A document with a layer and an output node rendering frames 0..`end` into `folder`, emptied first.
        curvy::NodeRef makeRenderable(const std::filesystem::path& folder, float end) {
            window().newDocument("Render", 30.0f, 20.0f);
            curvy::SketchDocument& document = window().document();
            document.addLayer();
            std::filesystem::remove_all(folder);
            const curvy::NodeRef output = document.ensureOutputNode((folder / "b.$F4.exr").u8string());
            document.node(output).setFloat("end", end);
            return output;
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        const std::filesystem::path file_ = curvytest::tempFile("curvyDocumentsController.curvy");
        std::vector<std::string> events_;
    };

}

TEST_F(DocumentsControllerTest, aFileOfSeveralPagesAsksWhichToOpenOrPlace) {
    const std::filesystem::path pdf = curvytest::tempFile("curvyThreePages.pdf");
    std::ofstream(pdf, std::ios::binary) << "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                                            "2 0 obj << /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 /MediaBox [0 0 90 80] >> endobj\n"
                                            "3 0 obj << /Type /Page /Contents 6 0 R >> endobj\n4 0 obj << /Type /Page /Contents 6 0 R >> endobj\n"
                                            "5 0 obj << /Type /Page /Contents 6 0 R >> endobj\n"
                                            "6 0 obj << /Length 12 >>\nstream\n0 0 9 9 re f\nendstream\nendobj\ntrailer << /Root 1 0 R >>\n";
    const std::string name = pdf.filename().u8string();
    std::vector<std::size_t> asked;
    std::vector<int> answer{2, 3};
    bool goOn = false;
    newui::Connection asking = controller().askPages.add(
        [&](curvy::DocumentsController&, const std::string& file, std::size_t count, std::vector<int>& pages, bool& go) {
            EXPECT_EQ(file, name);
            asked.push_back(count);
            pages = answer;
            go = goOn;
            return newui::SyncReturn(newui::SyncReturn::Handled);
        });
    const auto layerNames = [this]() {
        std::vector<std::string> names;
        for (const curvy::NodeRef& layer : window().document().childrenOf()) {
            names.push_back(window().document().node(layer).name());
        }
        return names;
    };

    runUntilIdle([this, &pdf]() { controller().importFile(pdf.u8string()); });
    EXPECT_EQ(said(), "Open cancelled");
    EXPECT_EQ(asked, std::vector<std::size_t>{3});

    goOn = true;
    runUntilIdle([this, &pdf]() { controller().importFile(pdf.u8string()); });
    EXPECT_EQ(said(), "Opened " + name);
    EXPECT_EQ(layerNames(), std::vector<std::string>({"Page_2", "Page_3"}));
    EXPECT_FLOAT_EQ(window().document().pageWidth(), 90.0f);
    EXPECT_EQ(window().document().artboards().size(), 2u);

    answer = {1};
    runUntilIdle([this, &pdf]() { controller().placeFile(pdf.u8string(), BLPoint(20.0, 20.0)); });
    EXPECT_EQ(said(), "Placed " + name);
    EXPECT_EQ(layerNames(), std::vector<std::string>({"Page_2", "Page_3", "Page_1"}));
    EXPECT_EQ(asked.size(), 3u);
    asking.disconnect();
    std::filesystem::remove(pdf);
}

TEST_F(DocumentsControllerTest, anExportOfEachArtboardAsksBeforeItReplacesFiles) {
    const std::filesystem::path folder = curvytest::tempFile("curvyExportEach");
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    window().newDocument("Each", 60.0f, 40.0f);
    window().document().addArtboard(BLRect(100.0, 0.0, 30.0, 20.0), "Back");
    std::vector<std::string> asked;
    bool replace = false;
    newui::Connection asking = controller().askReplaceFiles.add([&](curvy::DocumentsController&, const std::string& question, bool& answer) {
        asked.push_back(question);
        answer = replace;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    curvy::FormatOptions options;
    options.set("artboard", std::string("each"));
    const std::string target = (folder / "card.svg").u8string();
    const auto exportIt = [&]() { runUntilIdle([&]() { controller().exportFile(target, options); }); };

    exportIt();
    EXPECT_TRUE(asked.empty()) << "nothing to replace";
    EXPECT_EQ(said(), "Exported 2 files, card-Artboard 1.svg the first");
    const std::filesystem::path back = folder / "card-Back.svg";
    ASSERT_TRUE(std::filesystem::exists(back));
    EXPECT_FALSE(std::filesystem::exists(folder / "card.svg"));

    std::ofstream(back, std::ios::trunc) << "mine";
    exportIt();
    EXPECT_EQ(asked, std::vector<std::string>({"2 of the 2 files already exist (card-Artboard 1.svg and card-Back.svg). Replace them?"}));
    EXPECT_EQ(said(), "Export cancelled");
    EXPECT_EQ(std::filesystem::file_size(back), 4u);

    replace = true;
    exportIt();
    EXPECT_GT(std::filesystem::file_size(back), 4u);
    asking.disconnect();
    std::filesystem::remove_all(folder);
}

TEST_F(DocumentsControllerTest, anExportAsksAboutPicturesBeforeItWrites) {
    using curvy::exportcheckdialog::Answer;
    using curvy::exportcheckdialog::Choice;
    window().newDocument("Sky", 200.0f, 200.0f);
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    curvy::SketchDocument::PathLook look;
    look.fill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
    const curvy::NodeRef halo = document.addShape(layer, "rect", {{"x", 5000.0f}, {"y", 5000.0f}, {"width", 50.0f}, {"height", 50.0f}}, look);
    document.addArtboard(BLRect(4950.0, 4950.0, 200.0, 200.0), "Far");
    document.renameObject(document.itemOf(halo), "Halo");
    curvy::Gradient conic;
    conic.stops = curvy::Gradient::startingStops(1.0f, 0.0f, 0.0f, 1.0f);
    conic.kind = curvy::Gradient::Kind::Conic;
    document.setShapeGradient(halo, curvy::SketchDocument::LookKind::Fill, conic);

    const std::filesystem::path svg = curvytest::tempFile("curvyExportCheck.svg");
    const std::filesystem::path pdf = curvytest::tempFile("curvyExportCheck.pdf");
    std::filesystem::remove(svg);
    std::vector<int> asked;
    Choice answer;
    newui::Connection asking = controller().askPictures.add(
        [&](curvy::DocumentsController&, const std::string& file, const curvy::DrawnPictures& pictures, Choice& choice) {
            EXPECT_EQ(svg.filename().u8string(), file);
            EXPECT_EQ(std::vector<std::string>{"1 conic gradient, drawn as a picture: Halo"}, pictures.warnings());
            EXPECT_FALSE(std::filesystem::exists(svg));
            asked.push_back(choice.resolution);
            const int resolution = answer.resolution;
            choice.answer = answer.answer;
            choice.resolution = resolution;
            return newui::SyncReturn(newui::SyncReturn::Handled);
        });
    const auto exportTo = [&](const std::filesystem::path& file) {
        curvy::FormatOptions options;
        if (file == svg) {
            options.set("artboard", std::string("active"));
            document.setActiveArtboard(document.artboards().back());
        }
        runUntilIdle([&]() { controller().exportFile(file.u8string(), options); });
    };

    exportTo(pdf);
    EXPECT_TRUE(asked.empty()) << "PDF keeps it";
    EXPECT_TRUE(std::filesystem::remove(pdf));

    exportTo(svg);
    EXPECT_EQ("Export cancelled", said());
    EXPECT_FALSE(std::filesystem::exists(svg));

    answer.answer = Answer::Show;
    exportTo(svg);
    EXPECT_EQ("Export cancelled: Halo is selected", said());
    EXPECT_FALSE(std::filesystem::exists(svg));
    EXPECT_TRUE(window().graph().selectionModel().contains(document.itemOf(halo)));
    const BLRect seen = window().canvas().visibleRect();
    EXPECT_TRUE(seen.x <= 5000.0 && seen.y <= 5000.0 && seen.x + seen.w >= 5050.0 && seen.y + seen.h >= 5050.0) << "it is in view";

    answer.answer = Answer::Export;
    exportTo(svg);
    ASSERT_TRUE(std::filesystem::exists(svg));
    const auto size = std::filesystem::file_size(svg);
    std::filesystem::remove(svg);
    answer.resolution = 600;
    exportTo(svg);
    ASSERT_TRUE(std::filesystem::exists(svg));
    EXPECT_GT(std::filesystem::file_size(svg), size) << "drawn again with more pixels";
    EXPECT_EQ((std::vector<int>{144, 144, 144, 144}), asked) << "and not asked again";
    asking.disconnect();
    std::filesystem::remove(svg);
}

TEST_F(DocumentsControllerTest, aNewDocumentIsAboutToBeShownAndChangesThePage) {
    recordAll();
    window().newDocument("New", 612.0f, 792.0f);
    EXPECT_EQ(events_, std::vector<std::string>({"showing", "page"}));
}

TEST_F(DocumentsControllerTest, anOpenSaysEachStepInOrderAndBringsTheSavedGraphViewBack) {
    window().newDocument("Round", 612.0f, 792.0f);
    window().showGraph(true);
    std::filesystem::remove(file_);
    runUntilIdle([this]() { window().saveFile(file_.u8string()); });
    ASSERT_TRUE(std::filesystem::exists(file_));
    window().showGraph(false);

    recordAll();
    runUntilIdle([this]() { window().openFile(file_.u8string()); });
    EXPECT_EQ(events_, std::vector<std::string>({"showing", "shown", "page", "opened"}));
    EXPECT_TRUE(window().graphShown());
    EXPECT_EQ(said(), "Opened " + file_.filename().u8string());
}

TEST_F(DocumentsControllerTest, aSaveAndAnOpenPutTheFileFirstInTheRecentDocumentsAndTheSaveWritesASnapshot) {
    int told = 0;
    controller().onRecentDocumentsChanged += [&told](curvy::DocumentsController&) {
        ++told;
        return newui::SyncReturn::Handled;
    };
    const std::filesystem::path olderFile = curvytest::tempFile("curvyDocumentsOlder.curvy");   // the recent documents drop a file that is gone
    std::ofstream(olderFile).put('x');
    const std::string older = olderFile.u8string();
    settings_.recentDocuments = {older};
    window().newDocument("Recent", 612.0f, 792.0f);
    std::filesystem::remove(file_);
    runUntilIdle([this]() { window().saveFile(file_.u8string()); });
    ASSERT_TRUE(std::filesystem::exists(file_));
    const std::string full = std::filesystem::absolute(file_).lexically_normal().u8string();
    EXPECT_EQ(settings_.recentDocuments, (std::vector<std::string>{full, older}));
    EXPECT_EQ(told, 1);
    const std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(file_.u8string());
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->snapshot.height(), curvy::kSnapshotSide) << "a portrait page: its height is the longest side";

    settings_.recentDocuments = {older, full};
    runUntilIdle([this]() { window().openFile(file_.u8string()); });
    EXPECT_EQ(settings_.recentDocuments, (std::vector<std::string>{full, older}));
    EXPECT_EQ(told, 2);
    std::filesystem::remove(olderFile);
}

TEST_F(DocumentsControllerTest, theTopBarShowsTheUnsavedDotWhileThereAreChangesAndASaveTakesItAway) {
    auto* dot = dynamic_cast<newui::Label*>(frame_.rootView().findView("documentUnsaved"));
    ASSERT_NE(nullptr, dot);
    window().newDocument("Dot", 612.0f, 792.0f);
    EXPECT_EQ("", dot->text()) << "a new document has nothing to save";
    window().document().addLayer();
    EXPECT_TRUE(window().document().isModified());
    EXPECT_EQ("\xE2\x80\xA2", dot->text());
    EXPECT_TRUE(window().workspace().documentUnsaved());
    std::filesystem::remove(file_);
    runUntilIdle([this]() { window().saveFile(file_.u8string()); });
    ASSERT_TRUE(std::filesystem::exists(file_));
    EXPECT_EQ("", dot->text());
    window().document().addLayer();
    EXPECT_EQ("\xE2\x80\xA2", dot->text()) << "and comes back with the next change";
}

TEST_F(DocumentsControllerTest, whileBusyNothingElseOpensOrSavesOrCloses) {
    window().newDocument("Busy", 612.0f, 792.0f);
    controller().setBusy(true, "A script is running");
    EXPECT_TRUE(window().busy());
    EXPECT_FALSE(controller().canClose());
    EXPECT_EQ(said(), "A script is running - wait for it to finish, or press Esc to cancel");
    std::filesystem::remove(file_);
    window().saveFile(file_.u8string());
    EXPECT_FALSE(std::filesystem::exists(file_));
    window().runCommand("file.save");
    EXPECT_FALSE(std::filesystem::exists(file_));
    controller().setBusy(false, "A script is running");
    EXPECT_FALSE(window().busy());
    EXPECT_TRUE(controller().canClose());
}


TEST_F(DocumentsControllerTest, theNodePanelsRenderButtonRendersTheShownOutputNodeOnTheBackgroundTask) {
    window().newDocument("Render", 30.0f, 20.0f);
    curvy::SketchDocument& document = window().document();
    document.addLayer();
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyRenderButton";
    std::filesystem::remove_all(folder);
    const curvy::NodeRef output = document.ensureOutputNode((folder / "b.$F4.exr").u8string());
    document.node(output).setFloat("end", 1.0f);
    window().graph().selectionModel().set(output);
    curvy::NodePanel& panel = window().nodePanel();
    ASSERT_TRUE(panel.rendersToDisk());
    auto* button = dynamic_cast<newui::Button*>(panel.findView("graphRenderButton"));
    ASSERT_NE(button, nullptr);
    const double time = document.time();

    runUntilIdle([button]() { button->onClick(*button); });
    EXPECT_TRUE(std::filesystem::exists(folder / "b.0000.exr"));
    EXPECT_TRUE(std::filesystem::exists(folder / "b.0001.exr"));
    EXPECT_FALSE(std::filesystem::exists(folder / "b.0002.exr"));
    EXPECT_EQ(said(), "Rendered 2 of 2 frames to " + folder.u8string());
    EXPECT_DOUBLE_EQ(document.time(), time);
    std::filesystem::remove_all(folder);
}

TEST_F(DocumentsControllerTest, aRenderLeavesTheDocumentFreeAndLogsItsOutcome) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyRenderFree";
    makeRenderable(folder, 1.0f);
    const std::size_t logged = log().messages().size();

    bool freeWhileRendering = false;
    std::filesystem::remove(file_);
    runUntilIdle([this, &freeWhileRendering]() {
        window().runCommand("file.renderOutput");
        freeWhileRendering = tasks().pending() == 1 && !window().busy();
        window().saveFile(file_.u8string());   // refused while busy: a render must not make it so
    });
    EXPECT_TRUE(freeWhileRendering);
    EXPECT_TRUE(std::filesystem::exists(file_));
    EXPECT_TRUE(std::filesystem::exists(folder / "b.0001.exr"));
    ASSERT_EQ(log().messages().size(), logged + 1);
    const curvy::LogMessage& message = log().messages().back();
    EXPECT_EQ(message.severity, curvy::Severity::info);
    EXPECT_EQ(message.source, "render");
    EXPECT_EQ(message.text, "Rendered 2 of 2 frames to " + folder.u8string());
    EXPECT_EQ(tasks().tasks().back().state, curvy::TaskState::done);
    std::filesystem::remove_all(folder);
}

TEST_F(DocumentsControllerTest, aSecondRenderWaitsForTheFirst) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyRenderQueue";
    makeRenderable(folder, 0.0f);
    std::size_t pendingAfterBoth = 0;
    std::string saidAfterBoth;
    runUntilIdle([this, &pendingAfterBoth, &saidAfterBoth]() {
        window().runCommand("file.renderOutput");
        window().runCommand("file.renderOutput");
        pendingAfterBoth = tasks().pending();
        saidAfterBoth = said();
    });
    EXPECT_EQ(pendingAfterBoth, 2u);
    EXPECT_EQ(saidAfterBoth, "Rendering 1 frame - queued");
    const std::vector<curvy::TaskInfo> list = tasks().tasks();
    ASSERT_GE(list.size(), 2u);
    EXPECT_EQ(list[list.size() - 2].state, curvy::TaskState::done);
    EXPECT_EQ(list.back().state, curvy::TaskState::done);
    std::filesystem::remove_all(folder);
}

TEST_F(DocumentsControllerTest, closingWithARenderGoingAsksAndCancelsOnYes) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyRenderClose";
    makeRenderable(folder, 0.0f);
    std::vector<std::string> asked;
    bool answer = false;
    newui::Connection asking = controller().askStopTasks.add([&asked, &answer](curvy::DocumentsController&, const std::string& question, bool& stop) {
        asked.push_back(question);
        stop = answer;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    bool keptOnNo = false;
    bool closedOnYes = false;
    // confirmStopTasks, not canClose: the new document has unsaved edits, and that question would come first as a real dialog.
    runUntilIdle([this, &answer, &keptOnNo, &closedOnYes]() {
        window().runCommand("file.renderOutput");
        window().runCommand("file.renderOutput");
        keptOnNo = !controller().confirmStopTasks() && tasks().pending() == 2;
        answer = true;
        closedOnYes = controller().confirmStopTasks();
    });
    asking.disconnect();
    EXPECT_TRUE(keptOnNo);
    EXPECT_TRUE(closedOnYes);
    ASSERT_EQ(asked.size(), 2u);
    EXPECT_EQ(asked[0], "Rendering 1 frame is still running and 1 more is queued. Stop and close anyway?");
    // The queued render is dropped; the running one may have finished its one frame before it saw the cancel.
    const std::vector<curvy::TaskInfo> list = tasks().tasks();
    ASSERT_GE(list.size(), 2u);
    const curvy::TaskInfo& queued = list[list.size() - 2].id > list.back().id ? list[list.size() - 2] : list.back();
    EXPECT_EQ(queued.state, curvy::TaskState::cancelled);
    bool warned = false;
    for (const curvy::LogMessage& message : log().messages()) {
        if (message.severity == curvy::Severity::warning && message.text == "Rendering 1 frame cancelled") {
            warned = true;
        }
    }
    EXPECT_TRUE(warned);
    std::filesystem::remove_all(folder);
}

TEST(ActivityStatus, theTextsOfThePaneAndTheBadge) {
    curvy::TaskInfo running;
    running.label = "Rendering 24 frames";
    EXPECT_EQ(curvy::ActivityController::taskPaneLabel(running, 0), "Rendering 24 frames");
    EXPECT_EQ(curvy::ActivityController::taskPaneLabel(running, 2), "Rendering 24 frames (+2 queued)");
    EXPECT_EQ(curvy::ActivityController::taskPanePercent(-1.0f), "");
    EXPECT_EQ(curvy::ActivityController::taskPanePercent(0.425f), "42%");
    EXPECT_EQ(curvy::ActivityController::badgeText(1), "1 problem");
    EXPECT_EQ(curvy::ActivityController::badgeText(3), "3 problems");
}

TEST_F(DocumentsControllerTest, theTaskPaneShowsWhileARenderRunsAndItsCancelStopsIt) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyRenderPane";
    makeRenderable(folder, 200.0f);
    newui::View* pane = frame_.rootView().findView("taskPane");
    auto* label = dynamic_cast<newui::Label*>(frame_.rootView().findView("taskLabel"));
    auto* cancel = dynamic_cast<newui::Label*>(frame_.rootView().findView("taskCancel"));
    ASSERT_NE(pane, nullptr);
    ASSERT_NE(label, nullptr);
    ASSERT_NE(cancel, nullptr);
    EXPECT_FALSE(pane->isVisible());

    bool shown = false;
    std::string text;
    runUntilIdle([&]() {
        window().runCommand("file.renderOutput");
        window().runCommand("file.renderOutput");
        shown = pane->isVisible();
        text = label->text();
        tasks().cancel(tasks().tasks().back().id);   // the queued one
        cancel->onClick(*cancel);                    // the running one
    });
    EXPECT_TRUE(shown);
    EXPECT_EQ(text, "Rendering 201 frames (+1 queued)");
    EXPECT_FALSE(pane->isVisible());
    const std::vector<curvy::TaskInfo> list = tasks().tasks();
    ASSERT_GE(list.size(), 2u);
    EXPECT_EQ(list[list.size() - 2].state, curvy::TaskState::cancelled);
    EXPECT_EQ(list.back().state, curvy::TaskState::cancelled);
    EXPECT_FALSE(std::filesystem::exists(folder / "b.0200.exr"));
    std::filesystem::remove_all(folder);
}

TEST_F(DocumentsControllerTest, theBadgeCountsUnseenProblemsAndAClickSaysTheLatest) {
    auto* badge = dynamic_cast<newui::Label*>(frame_.rootView().findView("logBadge"));
    ASSERT_NE(badge, nullptr);
    log().markSeen();
    EXPECT_FALSE(badge->isVisible());
    log().info("test", "fine");
    EXPECT_FALSE(badge->isVisible());
    log().warning("test", "frame 3 was slow");
    log().error("test", "disk full");
    EXPECT_TRUE(badge->isVisible());
    EXPECT_EQ(badge->text(), "2 problems");
    badge->onClick(*badge);
    EXPECT_FALSE(badge->isVisible());
    EXPECT_EQ(log().unseen(), 0u);
    EXPECT_EQ(said(), "disk full");
}

TEST(ActivityPanelTexts, statesFiltersAndTheClock) {
    curvy::TaskInfo task;
    task.state = curvy::TaskState::running;
    EXPECT_EQ(curvy::ActivityPanel::stateText(task), "running");
    task.fraction = 0.5f;
    EXPECT_EQ(curvy::ActivityPanel::stateText(task), "running 50%");
    task.state = curvy::TaskState::failed;
    EXPECT_EQ(curvy::ActivityPanel::stateText(task), "failed");
    using Filter = curvy::ActivityPanel::Filter;
    EXPECT_TRUE(curvy::ActivityPanel::passes(Filter::All, curvy::Severity::info));
    EXPECT_FALSE(curvy::ActivityPanel::passes(Filter::Problems, curvy::Severity::info));
    EXPECT_TRUE(curvy::ActivityPanel::passes(Filter::Problems, curvy::Severity::warning));
    EXPECT_FALSE(curvy::ActivityPanel::passes(Filter::Errors, curvy::Severity::warning));
    EXPECT_TRUE(curvy::ActivityPanel::passes(Filter::Errors, curvy::Severity::error));
    const std::string clock = curvy::ActivityPanel::clockText(std::chrono::system_clock::now());
    ASSERT_EQ(clock.size(), 8u);
    EXPECT_EQ(clock[2], ':');
    EXPECT_EQ(clock[5], ':');
}

TEST_F(DocumentsControllerTest, theActivityPanelFollowsTheLogAndFiltersIt) {
    curvy::ActivityPanel& panel = window().activityPanel();
    log().clear();
    EXPECT_EQ(panel.messageRowCount(), 0u);
    log().info("render", "Rendered 2 of 2 frames");
    log().warning("render", "Render cancelled after 1 of 2 frames");
    log().error("file", "Could not save a.curvy");
    ASSERT_EQ(panel.messageRowCount(), 3u);
    EXPECT_EQ(panel.messageRow(2)->text, "Could not save a.curvy");
    panel.setFilter(curvy::ActivityPanel::Filter::Problems);
    EXPECT_EQ(panel.messageRowCount(), 2u);
    panel.setFilter(curvy::ActivityPanel::Filter::Errors);
    ASSERT_EQ(panel.messageRowCount(), 1u);
    EXPECT_EQ(panel.messageRow(0)->source, "file");
    panel.setFilter(curvy::ActivityPanel::Filter::All);
    auto* clear = dynamic_cast<newui::Button*>(panel.findView("activityClearLog"));
    ASSERT_NE(clear, nullptr);
    clear->onClick(*clear);
    EXPECT_TRUE(log().messages().empty());
    EXPECT_EQ(panel.messageRowCount(), 0u);
}

TEST_F(DocumentsControllerTest, theActivityPanelListsTheRendersAndItsCancelStopsTheRunningOne) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyRenderPanel";
    makeRenderable(folder, 200.0f);
    curvy::ActivityPanel& panel = window().activityPanel();
    tasks().clearFinished();
    std::size_t rowsWhileRunning = 0;
    std::string stateWhileRunning;
    bool cancelled = false;
    runUntilIdle([&]() {
        window().runCommand("file.renderOutput");
        rowsWhileRunning = panel.taskRowCount();
        stateWhileRunning = panel.taskRowCount() > 0 ? curvy::ActivityPanel::stateText(*panel.taskRow(0)) : std::string();
        cancelled = panel.cancelSelected();
    });
    EXPECT_EQ(rowsWhileRunning, 1u);
    EXPECT_EQ(stateWhileRunning.rfind("running", 0), 0u);
    EXPECT_TRUE(cancelled);
    ASSERT_EQ(panel.taskRowCount(), 1u);
    EXPECT_EQ(panel.taskRow(0)->state, curvy::TaskState::cancelled);
    EXPECT_FALSE(panel.cancelSelected());

    auto* clearFinished = dynamic_cast<newui::Button*>(panel.findView("activityClearTasks"));
    ASSERT_NE(clearFinished, nullptr);
    clearFinished->onClick(*clearFinished);
    EXPECT_EQ(panel.taskRowCount(), 0u);
    std::filesystem::remove_all(folder);
}

TEST_F(DocumentsControllerTest, theCommandAndTheBadgeOpenTheActivityPanel) {
    curvy::DockLayout& layout = window().panels().layout();
    curvy::ActivityPanel& panel = window().activityPanel();
    layout.setUserHidden("activity", true);
    EXPECT_FALSE(layout.shown("activity"));
    window().runCommand("panels.activity");
    EXPECT_TRUE(layout.shown("activity"));
    EXPECT_FALSE(panel.collapsed());

    layout.setUserHidden("activity", true);
    log().error("file", "Could not open b.curvy");
    auto* badge = dynamic_cast<newui::Label*>(frame_.rootView().findView("logBadge"));
    ASSERT_NE(badge, nullptr);
    badge->onClick(*badge);
    EXPECT_TRUE(layout.shown("activity"));

    window().runCommand("tasks.cancelAll");
    EXPECT_EQ(said(), "No background task is running");
}

TEST_F(DocumentsControllerTest, aFailedSaveIsLoggedAsAnError) {
    window().newDocument("Unsaveable", 612.0f, 792.0f);
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvySaveIntoAFolder";
    std::filesystem::create_directories(folder);
    const std::size_t logged = log().messages().size();
    runUntilIdle([this, &folder]() { window().saveFile(folder.u8string()); });
    ASSERT_EQ(log().messages().size(), logged + 1);
    EXPECT_EQ(log().messages().back().severity, curvy::Severity::error);
    EXPECT_EQ(log().messages().back().source, "file");
    EXPECT_EQ(log().messages().back().text.rfind("Could not save", 0), 0u);
    EXPECT_EQ(said(), log().messages().back().text);
    std::filesystem::remove_all(folder);
}

// IO-9: file.place.
TEST_F(DocumentsControllerTest, aPlacedSvgIsCentredWhereAskedSelectedAndOneUndoStep) {
    const std::filesystem::path svg = curvytest::tempFile("curvyPlaced.svg");
    std::ofstream(svg) << R"~(<svg xmlns="http://www.w3.org/2000/svg" width="400" height="400"><title>Boxes</title>)~"
                          R"~(<rect id="box" x="10" y="20" width="40" height="80"/></svg>)~";
    window().newDocument("Mine", 612.0f, 792.0f);
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef own = document.addLayer("Own");
    const std::size_t depth = document.undoStack().depth();
    const std::uint64_t replaces = document.replaceCount();
    runUntilIdle([&]() { controller().placeFile(svg.u8string(), BLPoint(300.0, 200.0)); });

    EXPECT_EQ("Placed curvyPlaced.svg", said());
    EXPECT_EQ("Mine", document.name());
    EXPECT_EQ(replaces, document.replaceCount()) << "the open document stays";
    const std::vector<curvy::NodeRef> layers = document.itemsOf(curvy::kNoNode);
    ASSERT_EQ(2u, layers.size());
    EXPECT_EQ(own, layers[0]);
    EXPECT_EQ(std::vector<curvy::NodeRef>{layers[1]}, window().graph().selectionModel().items());
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(document.copyItems({layers[1]}), x0, y0, x1, y1));
    EXPECT_NEAR(300.0, (x0 + x1) * 0.5, 0.01);
    EXPECT_NEAR(200.0, (y0 + y1) * 0.5, 0.01);
    EXPECT_EQ(depth + 1, document.undoStack().depth());
    EXPECT_EQ("Place curvyPlaced.svg", document.undoStack().undoDescription());
    EXPECT_EQ("", document.metadata().title);
    ASSERT_FALSE(log().messages().empty());
    EXPECT_NE(std::string::npos, log().messages().back().text.find("metadata")) << "the log says the title was left out";
    document.undoStack().undo();
    EXPECT_EQ(std::vector<curvy::NodeRef>{own}, document.itemsOf(curvy::kNoNode));
    std::filesystem::remove(svg);
}

TEST_F(DocumentsControllerTest, placingNeedsAnOpenDocumentAndAFileThatReads) {
    const std::filesystem::path bad = curvytest::tempFile("curvyPlacedBad.svg");
    std::ofstream(bad) << "not a drawing";
    controller().placeFile(bad.u8string());
    EXPECT_FALSE(window().busy());
    EXPECT_EQ("Nothing is open to place a drawing in", said());
    window().newDocument("Mine", 612.0f, 792.0f);
    const std::size_t depth = window().document().undoStack().depth();
    runUntilIdle([&]() { controller().placeFile(bad.u8string()); });
    EXPECT_EQ(0u, said().find("Could not place curvyPlacedBad.svg: ")) << said();
    EXPECT_EQ(depth, window().document().undoStack().depth());
    EXPECT_FALSE(window().document().isModified());
    std::filesystem::remove(bad);
}
