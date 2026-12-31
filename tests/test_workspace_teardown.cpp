#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/ui/workspace/docklayout.h"

#include <jitnodes/graph/assetLibrary.h>

#include <newui/runloop.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>

// Closing the workspace in the states that have something to unhook: nothing may crash, hang or call into what is gone. Every case runs
// for both ways a window closes (destroyed by Windows, or its frame freed), which take the same order. A use after free may pass
// unnoticed in a normal build, so these are also worth running with AddressSanitizer.
namespace {

    class WorkspaceTeardownTest : public curvytest::WorkspaceTest, public ::testing::WithParamInterface<bool> {
    protected:
        std::filesystem::path folder() const {
            return std::filesystem::temp_directory_path() / ("curvyTeardown-" + std::to_string(::GetCurrentProcessId()));
        }

        std::string settingsPath() const override {
            return (folder() / "settings.json").u8string();
        }

        curvy::ScriptConsole* startupConsole() override {
            return &curvytest::sharedConsole();
        }

        void SetUp() override {
            std::filesystem::remove_all(folder());
            std::filesystem::create_directories(folder());
            WorkspaceTest::SetUp();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            curvytest::sharedConsole().setMainThreadPoster(nullptr);
            std::filesystem::remove_all(folder());
        }

        CloseOrder order() const {
            return GetParam() ? CloseOrder::WindowDestroyed : CloseOrder::FrameFreed;
        }

        // Runs what has been posted to this thread's run loop, with the loop running (timers need it).
        static void inRunLoop(const std::function<void()>& task) {
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([&loop, &task]() {
                task();
                loop.quit();
            });
            loop.run();
        }

        static void runPosted() {
            inRunLoop([]() {});
        }

        // Closes the idle window as order() says. When the window is destroyed, what was already posted still reaches the controller
        // before it is freed, as it does when the app closes.
        void close() {
            if (order() == CloseOrder::WindowDestroyed) {
                destroyWindow();
                runPosted();
            }
            freeFrame();
            expectNothingLeftListening();
        }

        // What the controller subscribed to outside the window must not reach it any more.
        void expectNothingLeftListening() {
            const jitnodes::AssetDefinition late = jitnodes::AssetDefinition::fromText(
                "{ format: 'jitnodes-asset', version: 1, type: 'teardownLate', inputs: 1, promote: {},\n"
                "  graph: { display: 2, nodes: [\n"
                "    { id: 1, type: 'subnetInput', name: 'in', floats: { index: 0 }, inputs: [] },\n"
                "    { id: 2, type: 'transform', name: 'xf', inputs: [1] } ] } }");
            jitnodes::AssetLibrary::instance().apply(late);
            runPosted();
            jitnodes::AssetLibrary::instance().uninstall("teardownLate");
            EXPECT_FALSE(curvytest::sharedConsole().running());
        }

        void startDocument() {
            window().newDocument("Teardown", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }
    };

}

TEST_P(WorkspaceTeardownTest, rightAfterStartup) {
    close();
}

TEST_P(WorkspaceTeardownTest, withEveryPanelShownAndTwoFloating) {
    startDocument();
    window().panels().setDockCollapsed(curvy::DockSide::Right, false);
    curvy::DockLayout& layout = window().panelLayout();
    for (const char* id : {"document", "node", "transform", "toolOptions", "select", "assets", "pyconsole", "pyeditor", "timeline"}) {
        ASSERT_NE(nullptr, layout.find(id)) << id;
        layout.setCollapsed(id, false);
    }
    layout.tearOff("document", 200.0f, 200.0f);
    layout.tearOff("node", 300.0f, 250.0f);
    frame_.rootView().updateLayout();
    ASSERT_TRUE(window().panels().floatingShowing("document"));
    ASSERT_TRUE(window().panels().floatingShowing("node"));
    close();
}

TEST_P(WorkspaceTeardownTest, afterPanelsWereClosed) {
    startDocument();
    window().panels().setDockCollapsed(curvy::DockSide::Right, false);
    curvy::DockLayout& layout = window().panelLayout();
    layout.tearOff("document", 200.0f, 200.0f);
    window().documentPanel().closeButton().onClick(window().documentPanel().closeButton());
    window().nodePanel().closeButton().onClick(window().nodePanel().closeButton());
    frame_.rootView().updateLayout();
    close();
}

TEST_P(WorkspaceTeardownTest, withTheLibraryGraphAndThePointTableOpen) {
    startDocument();
    window().runCommand("library.show");
    ASSERT_TRUE(window().libraryGraphShown());
    window().runCommand("library.newAsset");
    ASSERT_NE(nullptr, window().libraryDocument());
    ASSERT_FALSE(window().libraryDocument()->subnets().empty());
    window().graph().selectionModel().set(window().libraryDocument()->subnets().front());
    window().openPointTable();
    ASSERT_TRUE(window().graphShown());
    close();
}

TEST_P(WorkspaceTeardownTest, whileADocumentIsBeingSaved) {
    startDocument();
    for (int i = 0; i < 400; ++i) {
        window().document().addGraphNode("circle");
    }
    const std::string file = (folder() / "large.curvy").u8string();
    inRunLoop([this, &file]() {
        window().saveFile(file);
        EXPECT_TRUE(window().busy());
        closeWindow(order());   // nothing is pumped in between: the save's completion has not run
    });
    expectNothingLeftListening();
}

TEST_P(WorkspaceTeardownTest, whileAScriptIsRunning) {
    startDocument();
    const std::filesystem::path script = folder() / "forever.py";
    std::ofstream(script) << "while True:\n    doc.add_layer('x')\n";
    std::size_t layersAtClose = 0;
    curvytest::settleRunLoop();
    newui::RunLoop& loop = newui::RunLoop::current();
    loop.post([this, &loop, &script, &layersAtClose]() {
        window().runScriptFile(script.u8string(), {}, false);
        EXPECT_TRUE(curvytest::sharedConsole().running());
        const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        loop.postDelayed(std::chrono::milliseconds(50), [this, &loop, &layersAtClose, giveUp]() {
            layersAtClose = window().document().childrenOf().size();
            if (layersAtClose <= 1 && std::chrono::steady_clock::now() < giveUp) {
                return false;   // again
            }
            closeWindow(order());
            loop.quit();
            return true;
        });
    });
    loop.run();
    EXPECT_GT(layersAtClose, 1u) << "the script was editing the document when the window closed";
    expectNothingLeftListening();
}

TEST_P(WorkspaceTeardownTest, whileTheTimelineIsPlaying) {
    startDocument();
    curvytest::settleRunLoop();
    newui::RunLoop& loop = newui::RunLoop::current();
    bool closedWhilePlaying = false;
    loop.post([this, &loop, &closedWhilePlaying]() {
        window().runCommand("timeline.play");
        loop.postDelayed(std::chrono::milliseconds(100), [this, &loop, &closedWhilePlaying]() {
            closedWhilePlaying = window().timeline().isPlaying();
            closeWindow(order());
            loop.postDelayed(std::chrono::milliseconds(60), [&loop]() {   // a tick left behind would run now
                loop.quit();
                return true;
            });
            return true;
        });
    });
    loop.run();
    EXPECT_TRUE(closedWhilePlaying);
    expectNothingLeftListening();
}

TEST_P(WorkspaceTeardownTest, afterTheRunLoopEndedWithTheTimelinePlaying) {
    startDocument();
    curvytest::settleRunLoop();
    bool played = false;
    inRunLoop([this, &played]() {
        window().runCommand("timeline.play");
        played = window().timeline().isPlaying();
    });
    EXPECT_TRUE(played);
    close();
}

// The panels are made before the feature controllers that use them, and the root view frees what it owns last made first, so every
// controller goes before its panels; then the views, then the workspace controller.
TEST_P(WorkspaceTeardownTest, theRootViewFreesWhatItOwnsLastMadeFirstThenTheViewsThenTheController) {
    startDocument();
    const std::vector<newui::Component*> owned = frame_.rootView().components();
    ASSERT_GT(owned.size(), 20u);
    const auto position = [&owned](newui::Component* component) {
        return std::find(owned.begin(), owned.end(), component) - owned.begin();
    };
    EXPECT_LT(position(&window().panels()), position(&window().documentPanel()));
    EXPECT_LT(position(&window().timeline().panel()), position(&window().timeline()));
    EXPECT_LT(position(&window().nodePanel()), position(&window().timeline()));
    EXPECT_EQ(position(&window().timeline().view()), std::ptrdiff_t(owned.size())) << "the timeline goes with the view it sits in";
    EXPECT_LT(position(&window().assetPanel()), position(&window().timeline()));

    std::vector<newui::Component*> freed;
    const auto record = [&freed](newui::Component& component) {
        component.onFreeing().add([&freed](newui::Component& going) {
            freed.push_back(&going);
            return newui::SyncReturn::Handled;
        });
    };
    for (newui::Component* component : owned) {
        record(*component);
    }
    newui::Component* canvas = &window().canvas();
    newui::Component* timelineView = &window().timeline().view();
    newui::Component* controller = window_;
    record(*canvas);
    record(*timelineView);
    record(*controller);
    close();

    ASSERT_EQ(owned.size() + 3, freed.size());
    const std::vector<newui::Component*> lastMadeFirst(owned.rbegin(), owned.rend());
    EXPECT_TRUE(std::equal(lastMadeFirst.begin(), lastMadeFirst.end(), freed.begin()));
    const std::vector<newui::Component*> views(freed.begin() + std::ptrdiff_t(owned.size()), freed.end() - 1);
    EXPECT_NE(std::find(views.begin(), views.end(), canvas), views.end());
    EXPECT_NE(std::find(views.begin(), views.end(), timelineView), views.end()) << "after its controller, with the views";
    EXPECT_EQ(controller, freed.back());
}

// The document and the workspace model outlive the canvas and the graph view, so the workspace takes them off both before they go.
TEST_P(WorkspaceTeardownTest, theCanvasAndTheGraphViewLeaveTheModelsBeforeTheyGo) {
    startDocument();
    ASSERT_EQ(window().document().viewCount(), 2u);
    ASSERT_EQ(window().workspace().viewCount(), 1u);
    std::size_t documentViews = 99;
    std::size_t workspaceViews = 99;
    window().canvas().onFreeing().add([this, &documentViews, &workspaceViews](newui::Component&) {
        documentViews = window().document().viewCount();
        workspaceViews = window().workspace().viewCount();
        return newui::SyncReturn::Handled;
    });
    close();
    EXPECT_EQ(documentViews, 0u);
    EXPECT_EQ(workspaceViews, 0u);
}

INSTANTIATE_TEST_SUITE_P(CloseOrders, WorkspaceTeardownTest, ::testing::Bool(), [](const ::testing::TestParamInfo<bool>& info) {
    return std::string(info.param ? "windowDestroyed" : "frameFreed");
});
