#include "testsupport.h"

#include "curvy/documentscontroller.h"
#include "curvy/nodepanel.h"
#include "curvy/selectionmodel.h"
#include "curvy/sketchdocument.h"

#include <newui/controls.h>

#include <chrono>
#include <filesystem>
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

        // Starts `task` with the run loop running and returns once nothing is busy.
        void runUntilIdle(const std::function<void()>& task) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &task]() {
                task();
                loop.postDelayed(std::chrono::milliseconds(20), [this, &loop]() {
                    if (window().busy()) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        const std::filesystem::path file_ = curvytest::tempFile("curvyDocumentsController.curvy");
        std::vector<std::string> events_;
    };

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
