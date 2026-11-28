#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/docklayout.h"

#include <jitnodes/graph/assetLibrary.h>

#include <newui/runloop.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>

// Closing the workspace in the states that have something to unhook: nothing may crash, hang or call into what is gone. Every case runs
// in both close orders. A use after free may pass unnoticed in a normal build, so these are also worth running with AddressSanitizer.
namespace {

    class WorkspaceTeardownTest : public curvytest::WorkspaceTest, public ::testing::WithParamInterface<bool> {
    protected:
        std::filesystem::path folder() const {
            return std::filesystem::temp_directory_path() / "curvyTeardown";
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
            return GetParam() ? CloseOrder::WindowFirst : CloseOrder::ControllerFirst;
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

        // Closes the idle window as order() says. When the window goes first, what was already posted still reaches the controller
        // before it is freed, as it does when the app closes.
        void close() {
            if (order() == CloseOrder::WindowFirst) {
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
    window().docks().setCollapsed(curvy::DockSide::Right, false);
    curvy::DockLayout& layout = window().panelLayout();
    for (const char* id : {"document", "node", "transform", "toolOptions", "select", "assets", "pyconsole", "pyeditor", "timeline"}) {
        ASSERT_NE(nullptr, layout.find(id)) << id;
        layout.setCollapsed(id, false);
    }
    layout.tearOff("document", 200.0f, 200.0f);
    layout.tearOff("node", 300.0f, 250.0f);
    frame_.rootView().updateLayout();
    ASSERT_TRUE(window().floatingPanels().showing("document"));
    ASSERT_TRUE(window().floatingPanels().showing("node"));
    close();
}

TEST_P(WorkspaceTeardownTest, afterPanelsWereClosed) {
    startDocument();
    window().docks().setCollapsed(curvy::DockSide::Right, false);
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
        loop.postDelayed(std::chrono::milliseconds(300), [this, &loop, &layersAtClose]() {
            layersAtClose = window().document().childrenOf().size();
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

TEST_P(WorkspaceTeardownTest, afterPanelsWereFreedOnTheirOwn) {
    startDocument();
    window().docks().setCollapsed(curvy::DockSide::Right, false);
    curvy::DockLayout& layout = window().panelLayout();
    layout.tearOff("node", 300.0f, 250.0f);
    layout.tearOff("transform", 340.0f, 270.0f);

    window().nodePanel().free();   // floating
    window().transformPanel().free();
    window().selectPanel().free();   // docked
    window().toolOptionsPanel().free();
    window().assetPanel().free();
    window().timeline().panel().free();
    for (const char* id : {"node", "transform", "select", "toolOptions", "assets", "timeline"}) {
        EXPECT_EQ(nullptr, window().rightDock().panel(id)) << id;
    }

    // What the window and the docks still do must pass the gaps by.
    layout.dock("node");
    layout.tearOff("transform", 200.0f, 200.0f);
    layout.setCollapsed("select", false);
    window().floatingPanels().hover("node", newui::Point(10.0f, 10.0f));
    window().floatingPanels().drop("transform", newui::Point(10.0f, 10.0f));
    window().runCommand("tool.pencil");
    window().document().addLayer();
    window().graph().selectionModel().set(window().document().addGraphNode("circle"));
    frame_.rootView().updateLayout();
    close();
}

TEST_P(WorkspaceTeardownTest, thePanelsStopCallingAControllerThatIsGone) {
    startDocument();
    curvy::NodePanel& node = window().nodePanel();
    curvy::DocumentPanel& documentPanel = window().documentPanel();
    for (newui::Component* panel : {static_cast<newui::Component*>(&node), static_cast<newui::Component*>(&documentPanel),
                                    static_cast<newui::Component*>(&window().assetPanel())}) {
        EXPECT_EQ(panel->owner(), &frame_.rootView());
    }
    curvy::AssetManagerPanel& assets = window().assetPanel();
    ASSERT_FALSE(node.onEdited.empty());
    ASSERT_TRUE(static_cast<bool>(node.onCheckPython));
    ASSERT_TRUE(static_cast<bool>(documentPanel.swatchesContentHeight));
    ASSERT_TRUE(static_cast<bool>(assets.presentMenu));

    window_->free();   // alone: the window and its panels stay
    window_ = nullptr;

    EXPECT_TRUE(node.onEdited.empty());
    EXPECT_TRUE(node.onRefused.empty());
    EXPECT_TRUE(node.onCommand.empty());
    EXPECT_FALSE(static_cast<bool>(node.onCheckPython));
    EXPECT_FALSE(static_cast<bool>(documentPanel.swatchesContentHeight));
    EXPECT_TRUE(assets.onNewRequested.empty());
    EXPECT_FALSE(static_cast<bool>(assets.presentMenu));
    if (order() == CloseOrder::WindowFirst) {
        destroyWindow();
    }
    freeFrame();
}

INSTANTIATE_TEST_SUITE_P(CloseOrders, WorkspaceTeardownTest, ::testing::Bool(), [](const ::testing::TestParamInfo<bool>& info) {
    return std::string(info.param ? "windowFirst" : "controllerFirst");
});
