#include "testsupport.h"

#include "pythonconsole.h"

#include "curvy/ui/assets/assetpropertiesdialogsession.h"

#include <jitnodes/graph/assetLibrary.h>
#include <jitnodes/graph/serialize.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>

namespace {

    using jitnodes::AssetDefinition;
    using jitnodes::AssetLibrary;

    std::string assetText(const std::string& name) {
        return "{ format: 'jitnodes-asset', version: 1, type: '" + name + "', inputs: 1, promote: { amount: 1 },\n"
               "  graph: { display: 2, nodes: [\n"
               "    { id: 1, type: 'subnetInput', name: 'in', floats: { index: 0 }, inputs: [] },\n"
               "    { id: 2, type: 'transform', name: 'xf', inputs: [1] } ] } }";
    }

    class AssetPanelTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Assets", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        void TearDown() override {
            for (const std::string& name : names_) {
                if (AssetLibrary::instance().has(name)) {
                    AssetLibrary::instance().uninstall(name);
                }
            }
            WorkspaceTest::TearDown();
            curvytest::sharedConsole().setMainThreadPoster(nullptr);   // a window that had the console gave it a poster of its own run loop
        }

        void addEmbedded(const std::string& name) {
            AssetLibrary::instance().apply(AssetDefinition::fromText(assetText(name)));
            names_.push_back(name);
        }

        // An asset with one promoted parameter, `amount`, and the given scripts (event -> Python source), with a console that runs them.
        void useConsole() {
            curvytest::sharedConsole().setMainThreadPoster([](std::function<void()>) {});
            window().setScriptConsole(&curvytest::sharedConsole());
            window().assetEvents()->setTrustPrompt([](const std::string&, const std::vector<std::string>&) { return true; });
        }

        void addScripted(const std::string& name, const std::string& scripts) {
            useConsole();
            applyVersion(name, 1, "amount", scripts);
        }

        // Registers (in memory) version `version` of an asset with one promoted parameter.
        void applyVersion(const std::string& name, int version, const std::string& param, const std::string& scripts) {
            AssetLibrary::instance().apply(AssetDefinition::fromText(
                "{ format: 'jitnodes-asset', version: 1, assetVersion: " + std::to_string(version) + ", type: '" + name + "', inputs: 1, promote: { " + param + ": 1 },\n"
                "  scripts: { " + scripts + " },\n"
                "  graph: { display: 2, nodes: [\n"
                "    { id: 1, type: 'subnetInput', name: 'in', floats: { index: 0 }, inputs: [] },\n"
                "    { id: 2, type: 'transform', name: 'xf', inputs: [1] } ] } }"));
            if (std::find(names_.begin(), names_.end(), name) == names_.end()) {
                names_.push_back(name);
            }
        }

        bool hasNamed(const std::string& name) {
            for (jitnodes::NodeId id : document().network().nodeIds()) {
                if (document().network().node(id).name() == name) {
                    return true;
                }
            }
            return false;
        }

        curvy::AssetManagerPanel& panel() { return window().assetPanel(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        std::size_t countOf(const std::string& type) {
            std::size_t count = 0;
            for (jitnodes::NodeId id : document().network().nodeIds()) {
                count += document().network().node(id).typeName() == type ? 1 : 0;
            }
            return count;
        }

        std::vector<std::string> names_;
    };

}

TEST_F(AssetPanelTest, thePanelIsInTheRightDockCollapsedAndListsTheBundledAssets) {
    EXPECT_EQ(panel().id(), "assets");
    EXPECT_EQ(window().rightDock().panel("assets"), &panel());
    ASSERT_NE(window().panelLayout().find("assets"), nullptr);
    EXPECT_TRUE(window().panelLayout().find("assets")->collapsed);
    const auto names = panel().shownNames();
    EXPECT_NE(std::find(names.begin(), names.end(), "wobbleAsset"), names.end());
    const auto titles = panel().shownTitles();
    EXPECT_NE(std::find(titles.begin(), titles.end(), "DEFORM"), titles.end());
    EXPECT_EQ(window().userAssetsFolder().filename().string(), "assets");
}

TEST_F(AssetPanelTest, selectingARowShowsTheDetailsAndEnablesWhatAppliesToIt) {
    EXPECT_EQ(panel().detail("name"), "No asset selected");
    EXPECT_FALSE(panel().buttonEnabled("addInstanceButton"));
    panel().clickRow("wobbleAsset");
    EXPECT_EQ(panel().detail("name"), "wobbleAsset  v1");
    EXPECT_EQ(panel().detail("label"), "Wobble");
    EXPECT_EQ(panel().detail("inputs"), "1");
    EXPECT_EQ(panel().detail("params"), "amount, speed");
    EXPECT_EQ(panel().detail("instances"), "0 in this document");
    EXPECT_NE(panel().detail("file").find("wobble.asset.json"), std::string::npos);
    EXPECT_TRUE(panel().buttonEnabled("addInstanceButton"));
    EXPECT_TRUE(panel().buttonEnabled("editButton"));
    EXPECT_TRUE(panel().buttonEnabled("reloadButton"));            // it has a file
    EXPECT_FALSE(panel().buttonEnabled("saveToLibraryButton"));    // and is not only embedded
    EXPECT_FALSE(panel().buttonEnabled("unlockButton"));           // no instance yet
    EXPECT_FALSE(panel().bannerShown());

    addEmbedded("apTestEmbedded");
    panel().clickRow("apTestEmbedded");
    EXPECT_EQ(panel().detail("file"), "Embedded in this document");
    EXPECT_TRUE(panel().buttonEnabled("saveToLibraryButton"));
    EXPECT_FALSE(panel().buttonEnabled("reloadButton"));
    const auto titles = panel().shownTitles();
    EXPECT_EQ(titles.back(), "EMBEDDED IN THIS DOCUMENT");
}

TEST_F(AssetPanelTest, searchAndCategoryNarrowTheList) {
    addEmbedded("apTestOther");
    panel().typeSearch("apTestOther");
    EXPECT_EQ(panel().shownNames(), (std::vector<std::string>{"apTestOther"}));
    panel().typeSearch("");
    EXPECT_GT(panel().shownNames().size(), 1u);
    panel().chooseCategory("Deform");
    const auto names = panel().shownNames();
    EXPECT_NE(std::find(names.begin(), names.end(), "wobbleAsset"), names.end());
    EXPECT_EQ(std::find(names.begin(), names.end(), "apTestOther"), names.end());
    panel().chooseCategory("All");
    panel().typeSearch("no such asset anywhere");
    EXPECT_TRUE(panel().shownNames().empty());
}

TEST_F(AssetPanelTest, addPutsAnInstanceInTheGraphWiredFromTheSelectedNodeAsOneUndoStep) {
    const curvy::NodeRef line = document().addGraphNode("line");
    selection().set(line);
    panel().setCollapsed(false);   // a collapsed panel does not follow the graph until it is opened
    panel().clickRow("wobbleAsset");
    const std::size_t depth = document().undoStack().depth();
    panel().clickButton("addInstanceButton");
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    ASSERT_EQ(countOf("wobbleAsset"), 1u);
    const curvy::NodeRef added = selection().primary();
    EXPECT_EQ(document().node(added).typeName(), "wobbleAsset");
    EXPECT_EQ(document().network().inputOf(added.id, 0), line.id);
    EXPECT_EQ(panel().detail("instances"), "1 in this document");
    EXPECT_TRUE(panel().buttonEnabled("unlockButton"));

    document().undoStack().undo();
    EXPECT_EQ(countOf("wobbleAsset"), 0u);
    EXPECT_EQ(panel().detail("instances"), "0 in this document");
}

TEST_F(AssetPanelTest, addRunsOnCreatedAndItsEditsJoinTheAddUndoStep) {
    curvytest::sharedConsole().setMainThreadPoster([](std::function<void()>) {});
    window().setScriptConsole(&curvytest::sharedConsole());
    ASSERT_NE(window().assetEvents(), nullptr);
    window().assetEvents()->setTrustPrompt([](const std::string&, const std::vector<std::string>&) { return true; });
    AssetLibrary::instance().apply(AssetDefinition::fromText(
        "{ format: 'jitnodes-asset', version: 1, type: 'evtAdd', inputs: 1, promote: {},\n"
        "  scripts: { onCreated: \"doc.add_node('null', 'after_' + kwargs['reason'])\" },\n"
        "  graph: { display: 2, nodes: [\n"
        "    { id: 1, type: 'subnetInput', name: 'in', floats: { index: 0 }, inputs: [] },\n"
        "    { id: 2, type: 'transform', name: 'xf', inputs: [1] } ] } }"));
    names_.push_back("evtAdd");

    panel().clickRow("evtAdd");
    const std::size_t depth = document().undoStack().depth();
    panel().clickButton("addInstanceButton");
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_EQ(countOf("null"), 1u);

    document().undoStack().undo();
    EXPECT_EQ(countOf("evtAdd"), 0u);
    EXPECT_EQ(countOf("null"), 0u);
}

TEST_F(AssetPanelTest, pastingAnInstanceRunsItsOnCreatedWithReasonPastedInsideThePasteStep) {
    curvytest::sharedConsole().setMainThreadPoster([](std::function<void()>) {});
    window().setScriptConsole(&curvytest::sharedConsole());
    ASSERT_NE(window().assetEvents(), nullptr);
    window().assetEvents()->setTrustPrompt([](const std::string&, const std::vector<std::string>&) { return true; });
    AssetLibrary::instance().apply(AssetDefinition::fromText(
        "{ format: 'jitnodes-asset', version: 1, type: 'evtCopy', inputs: 1, promote: {},\n"
        "  scripts: { onCreated: \"doc.add_node('null', 'after_' + kwargs['reason'])\" },\n"
        "  graph: { display: 2, nodes: [\n"
        "    { id: 1, type: 'subnetInput', name: 'in', floats: { index: 0 }, inputs: [] },\n"
        "    { id: 2, type: 'transform', name: 'xf', inputs: [1] } ] } }"));
    names_.push_back("evtCopy");
    std::string clipboard;
    const newui::ScopedConnection setting = window().graph().setClipboard.add([&](curvy::GraphView&, const std::string& text) {
        clipboard = text;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    const newui::ScopedConnection getting = window().graph().getClipboard.add([&](curvy::GraphView&, std::string& text) {
        text = clipboard;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });

    const curvy::NodeRef instance = document().addGraphNode("evtCopy");   // added with the API: no event
    selection().set(instance);
    ASSERT_TRUE(window().graph().copySelected());
    const std::size_t depth = document().undoStack().depth();
    ASSERT_TRUE(window().graph().pasteClipboard());
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_EQ(countOf("evtCopy"), 2u);
    bool found = false;
    for (jitnodes::NodeId id : document().network().nodeIds()) {
        found = found || document().network().node(id).name() == "after_pasted";
    }
    EXPECT_TRUE(found);

    document().undoStack().undo();
    EXPECT_EQ(countOf("evtCopy"), 1u);
    EXPECT_EQ(countOf("null"), 0u);
}

TEST_F(AssetPanelTest, undoingTheDeleteOfAnInstanceRunsItsOnCreatedWithReasonUndo) {
    curvytest::sharedConsole().setMainThreadPoster([](std::function<void()>) {});
    window().setScriptConsole(&curvytest::sharedConsole());
    ASSERT_NE(window().assetEvents(), nullptr);
    window().assetEvents()->setTrustPrompt([](const std::string&, const std::vector<std::string>&) { return true; });
    AssetLibrary::instance().apply(AssetDefinition::fromText(
        "{ format: 'jitnodes-asset', version: 1, type: 'evtUndo', inputs: 1, promote: {},\n"
        "  scripts: { onCreated: \"doc.add_node('null', 'after_' + kwargs['reason'])\" },\n"
        "  graph: { display: 2, nodes: [\n"
        "    { id: 1, type: 'subnetInput', name: 'in', floats: { index: 0 }, inputs: [] },\n"
        "    { id: 2, type: 'transform', name: 'xf', inputs: [1] } ] } }"));
    names_.push_back("evtUndo");
    auto hasNamed = [&](const std::string& name) {
        for (jitnodes::NodeId id : document().network().nodeIds()) {
            if (document().network().node(id).name() == name) {
                return true;
            }
        }
        return false;
    };

    const curvy::NodeRef instance = document().addGraphNode("evtUndo");   // added with the API: no event
    document().removeGraphNode(instance);
    ASSERT_EQ(countOf("evtUndo"), 0u);
    ASSERT_TRUE(window().undo());
    EXPECT_EQ(countOf("evtUndo"), 1u);
    EXPECT_TRUE(hasNamed("after_undo"));

    ASSERT_TRUE(window().undo());   // the script's edit is a step of its own: undoing it leaves the instance
    EXPECT_FALSE(hasNamed("after_undo"));
    EXPECT_EQ(countOf("evtUndo"), 1u);
}

TEST_F(AssetPanelTest, deletingAnInstanceRunsOnDeletedInsideTheDeleteStepAndUndoTakesBothBack) {
    addScripted("evtDel", "onDeleted: \"doc.add_node('null', 'saw_' + node.name())\"");
    const curvy::NodeRef instance = document().addGraphNode("evtDel", "gone");
    const std::size_t depth = document().undoStack().depth();
    document().removeGraphNode(instance);
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_EQ(countOf("evtDel"), 0u);
    EXPECT_TRUE(hasNamed("saw_gone"));

    document().undoStack().undo();
    EXPECT_EQ(countOf("evtDel"), 1u);
    EXPECT_FALSE(hasNamed("saw_gone"));
}

TEST_F(AssetPanelTest, wiringAndEditingAnInstanceRunOnInputChangedAndOnParamChangedInsideTheEditStep) {
    addScripted("evtWatch", "onInputChanged: \"doc.add_node('null', 'input_%d' % kwargs['index'])\",\n"
                            "onParamChanged: \"doc.add_node('null', 'param_%s_%g' % (kwargs['name'], kwargs['value']))\"");
    const curvy::NodeRef line = document().addGraphNode("line");
    const curvy::NodeRef instance = document().addGraphNode("evtWatch");
    EXPECT_FALSE(hasNamed("input_0")) << "adding is not a change of the input";

    std::size_t depth = document().undoStack().depth();
    document().connectGraphNodes(line, instance, 0);
    EXPECT_TRUE(hasNamed("input_0"));
    EXPECT_EQ(document().undoStack().depth(), depth + 1) << "the script's node is in the wiring step";

    depth = document().undoStack().depth();
    document().setGraphFloats(instance, {{"amount", 3.0f}}, "Edit amount");
    EXPECT_TRUE(hasNamed("param_amount_3"));
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
}

TEST_F(AssetPanelTest, movingTheTimeRunsOnFrameChangedWithTheFrameNumber) {
    addScripted("evtFrame", "onFrameChanged: \"doc.add_node('null', 'frame_%d_%s' % (kwargs['frame'], kwargs['playing']))\"");
    document().addGraphNode("evtFrame");
    const int frame = int(std::lround(2.0 * document().network().fps()));
    document().setTime(2.0);
    EXPECT_TRUE(hasNamed("frame_" + std::to_string(frame) + "_False"));
}

TEST_F(AssetPanelTest, onFrameChangedRunsOnceForEachFramePlaybackShowsAndIsToldItIsPlaying) {
    addScripted("evtPlay", "onFrameChanged: \"doc.add_node('null', 'frame_%d_%s' % (kwargs['frame'], kwargs['playing']))\"");
    document().addGraphNode("evtPlay");
    const std::size_t before = countOf("null");
    curvytest::settleRunLoop();
    newui::RunLoop& loop = newui::RunLoop::current();
    int reached = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    loop.post([this, &loop, &reached, end]() {
        window().runCommand("timeline.play");
        loop.postDelayed(std::chrono::milliseconds(5), [this, &loop, &reached, end]() {
            reached = window().timeline().frame();
            if (reached < 5 && std::chrono::steady_clock::now() < end) {
                return false;
            }
            window().runCommand("timeline.play");
            loop.quit();
            return true;
        });
    });
    loop.run();
    ASSERT_GE(reached, 5);
    // Playback keeps to the clock, so on a busy machine it skips frames: only those shown are announced.
    std::size_t shown = 0;
    for (int frame = 0; frame <= reached; ++frame) {
        shown += hasNamed("frame_" + std::to_string(frame) + "_True") ? 1 : 0;
        EXPECT_FALSE(hasNamed("frame_" + std::to_string(frame) + "_False"));
    }
    EXPECT_TRUE(hasNamed("frame_" + std::to_string(reached) + "_True"));
    EXPECT_EQ(countOf("null") - before, shown) << "no frame was announced twice";
}

TEST_F(AssetPanelTest, registeringAnAssetRunsItsOnInstalledOnceWithoutAnInstance) {
    addScripted("evtInstalled", "onInstalled: \"doc.add_node('null', 'installed_%s_%d' % (kwargs['name'], kwargs['version']))\"");
    window().flushInstalledEvents();
    EXPECT_TRUE(hasNamed("installed_evtInstalled_1"));
    window().flushInstalledEvents();
    std::size_t count = 0;
    for (jitnodes::NodeId id : document().network().nodeIds()) {
        count += document().network().node(id).name().rfind("installed_", 0) == 0 ? 1 : 0;
    }
    EXPECT_EQ(count, 1u) << "the same version is announced once";
}

TEST_F(AssetPanelTest, updatingInstancesRunsOnVersionUpdatedWithTheOldAndTheNewInstance) {
    useConsole();
    applyVersion("evtMig", 1, "scale", "");
    const curvy::NodeRef instance = document().addGraphNode("evtMig");
    document().setGraphFloats(instance, {{"scale", 50.0f}}, "Set scale");
    applyVersion("evtMig", 2, "amount", "onVersionUpdated: \"fresh.set_float('amount', old.get_float('scale') / 100 + kwargs['to_version'] - kwargs['from_version'])\"");
    ASSERT_TRUE(window().assetEvents()->askTrust("evtMig"));

    EXPECT_EQ(jitnodes::updateAssetInstances(document().network(), "evtMig"), 1u);
    EXPECT_NEAR(document().network().node(instance.id).baseFloat("amount"), 1.5f, 1e-5f);
    EXPECT_EQ(window().assetEvents()->takeMigrationProblems(), "");
}

TEST_F(AssetPanelTest, aMigrationScriptOfAnAssetThatIsNotAllowedDoesNotRunAndTheAssetIsRemembered) {
    useConsole();
    applyVersion("evtMigUntrusted", 1, "scale", "");
    const curvy::NodeRef instance = document().addGraphNode("evtMigUntrusted");
    applyVersion("evtMigUntrusted", 2, "amount", "onVersionUpdated: \"fresh.set_float('amount', 9)\"");

    EXPECT_EQ(jitnodes::updateAssetInstances(document().network(), "evtMigUntrusted"), 1u);
    EXPECT_NEAR(document().network().node(instance.id).baseFloat("amount"), 1.0f, 1e-5f) << "the core's default: the parameter's own default";
    EXPECT_NE(window().assetEvents()->takeMigrationProblems().find("not allowed yet"), std::string::npos);
    EXPECT_EQ(window().assetEvents()->takeUntrustedAssets(), std::vector<std::string>{"evtMigUntrusted"});
}

TEST_F(AssetPanelTest, aMigrationScriptThatFailsLeavesTheCoresResultAndReportsWhy) {
    useConsole();
    for (const char* script : {"raise ValueError('nope')", "inputs.append(7)", "fresh.set_float('amount', 9)\\nraise ValueError('late')"}) {
        const std::string name = "evtMigFail";
        applyVersion(name, 1, "scale", "");
        const curvy::NodeRef instance = document().addGraphNode(name);
        applyVersion(name, 2, "amount", std::string("onVersionUpdated: \"") + script + "\"");
        window().assetEvents()->askTrust(name);
        EXPECT_NO_THROW(jitnodes::updateAssetInstances(document().network(), name)) << script;
        EXPECT_NEAR(document().network().node(instance.id).baseFloat("amount"), 1.0f, 1e-5f) << script << ": nothing of a failed script is kept";
        EXPECT_FALSE(window().assetEvents()->takeMigrationProblems().empty()) << script;
        document().removeGraphNode(instance);
    }
}

TEST_F(AssetPanelTest, aMigrationScriptThatNeverEndsIsStoppedAfterFiveSeconds) {
    useConsole();
    applyVersion("evtMigLoop", 1, "scale", "");
    const curvy::NodeRef instance = document().addGraphNode("evtMigLoop");
    applyVersion("evtMigLoop", 2, "amount", "onVersionUpdated: \"while True:\\n    pass\"");
    ASSERT_TRUE(window().assetEvents()->askTrust("evtMigLoop"));
    EXPECT_EQ(jitnodes::updateAssetInstances(document().network(), "evtMigLoop"), 1u);
    EXPECT_NE(window().assetEvents()->takeMigrationProblems().find("longer than 5 seconds"), std::string::npos);
    EXPECT_NEAR(document().network().node(instance.id).baseFloat("amount"), 1.0f, 1e-5f);
}

TEST_F(AssetPanelTest, openingADocumentOnAnotherThreadRunsTheMigrationScriptOnTheMainThread) {
    useConsole();
    applyVersion("evtMigLoad", 1, "scale", "");
    const curvy::NodeRef instance = document().addGraphNode("evtMigLoad");
    document().setGraphFloats(instance, {{"scale", 50.0f}}, "Set scale");
    const std::string oldText = jitnodes::saveNetwork(document().network());
    applyVersion("evtMigLoad", 2, "amount", "onVersionUpdated: \"fresh.set_float('amount', old.get_float('scale') / 100)\"");
    ASSERT_TRUE(window().assetEvents()->askTrust("evtMigLoad"));

    std::mutex mutex;
    std::deque<std::function<void()>> queue;
    curvytest::sharedConsole().setMainThreadPoster([&](std::function<void()> task) {
        std::lock_guard<std::mutex> lock(mutex);
        queue.push_back(std::move(task));
    });
    jitnodes::Network loaded(1);
    std::atomic<bool> finished{false};
    std::string loadError;
    std::thread loader([&]() {
        try {
            jitnodes::loadNetwork(loaded, oldText);
        } catch (const std::exception& e) {
            loadError = e.what();
        }
        finished = true;
    });
    while (!finished.load()) {
        std::function<void()> task;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!queue.empty()) {
                task = std::move(queue.front());
                queue.pop_front();
            }
        }
        if (task) {
            task();
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    loader.join();
    ASSERT_EQ(loadError, "");
    EXPECT_NEAR(loaded.node(loaded.findNode(document().node(instance).name())).baseFloat("amount"), 0.5f, 1e-5f);
    EXPECT_EQ(window().assetEvents()->takeMigrationProblems(), "");
}

TEST_F(AssetPanelTest, anOutdatedInstanceShowsTheBannerAndUpdateRebuildsItAsOneUndoStep) {
    panel().setCollapsed(false);   // a collapsed panel does not follow the graph until it is opened
    panel().clickRow("wobbleAsset");
    panel().clickButton("addInstanceButton");
    ASSERT_EQ(countOf("wobbleAsset"), 1u);
    EXPECT_FALSE(panel().bannerShown());

    AssetDefinition edited = AssetLibrary::instance().definition("wobbleAsset");
    edited.params[0].defaultValue = 0.9f;
    edited.source.clear();
    AssetLibrary::instance().apply(edited);   // another version of the same asset, in memory
    EXPECT_TRUE(panel().bannerShown());
    EXPECT_EQ(panel().bannerText(), "1 instance is older than v1");
    EXPECT_EQ(panel().badgesOf("wobbleAsset"), (std::vector<std::string>{"Outdated 1"}));
    EXPECT_NE(panel().statusText().find("1 outdated"), std::string::npos);

    const std::size_t depth = document().undoStack().depth();
    panel().clickButton("updateInstancesButton");
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_FALSE(panel().bannerShown());
    ASSERT_EQ(countOf("wobbleAsset"), 1u);
    document().undoStack().undo();
    EXPECT_EQ(countOf("wobbleAsset"), 1u);
    EXPECT_FALSE(panel().bannerShown());   // an instance that comes back from undo is built from the registered definition, so it is not older
    AssetLibrary::instance().reload("wobbleAsset");   // the bundled definition again, for the tests after this one
}

TEST_F(AssetPanelTest, unlockTurnsTheSelectedInstanceIntoAnEditableSubnet) {
    panel().clickRow("wobbleAsset");
    panel().clickButton("addInstanceButton");
    const curvy::NodeRef instance = selection().primary();
    ASSERT_TRUE(document().node(instance).isAssetInstance());
    const std::size_t depth = document().undoStack().depth();
    panel().clickButton("unlockButton");
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_FALSE(document().node(instance).isAssetInstance());
    EXPECT_NE(document().node(instance).childNetwork(), nullptr);
    EXPECT_EQ(panel().detail("instances"), "0 in this document");
}

namespace {

    // The Asset Properties dialog loaded from Resources/assetProperties.newui and driven without showing it.
    class AssetDialogTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            curvytest::sharedConsole();
        }

        void TearDown() override {
            ui_.reset();
            state_.reset();
            for (const std::string& name : names_) {
                if (AssetLibrary::instance().has(name)) {
                    AssetLibrary::instance().uninstall(name);
                }
            }
            WorkspaceTest::TearDown();
        }

        void open(curvy::AssetPropertiesSession session) {
            state_ = std::make_unique<curvy::AssetPropertiesSession>(std::move(session));
            dialog_.setName("assetProperties");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            curvy::assetpropsdialog::Callbacks callbacks;
            callbacks.chooseSavePath = [this](const std::string& suggested) {
                suggested_ = suggested;
                return savePath_;
            };
            callbacks.changed = [this]() { ++changed_; };
            ui_ = std::make_unique<curvy::assetpropsdialog::Session>(dialog_.rootView(), *state_, callbacks);
            ui_->wire([this](newui::DialogResult result) { (result == newui::DialogResult::Ok ? closedOk_ : closedCancel_)++; });
            ui_->start();
            dialog_.rootView().updateLayout();
        }

        template <typename T>
        T* find(const char* name) {
            return dynamic_cast<T*>(dialog_.rootView().findView(name));
        }

        void type(const char* field, const std::string& text) {
            find<newui::TextField>(field)->setText(curvy::utf8ToUtf16(text));
        }

        std::string textOf(const char* field) { return curvy::utf16ToUtf8(find<newui::TextField>(field)->text()); }
        void click(const char* button) { find<newui::Button>(button)->onClick(*find<newui::Button>(button)); }

        newui::Dialog dialog_;
        std::unique_ptr<curvy::AssetPropertiesSession> state_;
        std::unique_ptr<curvy::assetpropsdialog::Session> ui_;
        std::vector<std::string> names_;
        std::string savePath_, suggested_;
        int changed_ = 0, closedOk_ = 0, closedCancel_ = 0;
    };

}

TEST_F(AssetDialogTest, aBlankDialogNeedsANameAndCreatesTheAsset) {
    open(curvy::AssetPropertiesSession::blank());
    EXPECT_EQ(ui_->page(), 0u);
    EXPECT_TRUE(find<newui::View>("pageBasic")->isVisible());
    EXPECT_FALSE(find<newui::View>("pageParameters")->isVisible());
    EXPECT_EQ(find<newui::Label>("propsTitle")->text(), "New asset");
    EXPECT_EQ(find<newui::Label>("versionText")->text(), "1 (new)");
    EXPECT_NE(ui_->footerText().find("type name"), std::string::npos);
    EXPECT_FALSE(find<newui::Button>("propsSave")->isEnabled());
    EXPECT_EQ(find<newui::Button>("propsSave")->text(), "Create");

    type("typeName", "adTestBlank");
    names_.push_back("adTestBlank");
    type("typeLabel", "Blank");
    EXPECT_EQ(state_->working().name, "adTestBlank");
    EXPECT_EQ(state_->working().label, "Blank");
    EXPECT_EQ(ui_->footerText(), "Unsaved changes");
    EXPECT_TRUE(find<newui::Button>("propsSave")->isEnabled());

    click("propsApply");
    EXPECT_TRUE(AssetLibrary::instance().has("adTestBlank"));
    EXPECT_EQ(changed_, 1);
    EXPECT_EQ(ui_->footerText(), "No changes");
    EXPECT_EQ(find<newui::Button>("propsSave")->text(), "Save");

    type("typeAuthor", "Someone");
    click("propsRevert");
    EXPECT_EQ(textOf("typeAuthor"), "");
    EXPECT_EQ(closedOk_ + closedCancel_, 0);
    click("propsCancel");
    EXPECT_EQ(closedCancel_, 1);
}

TEST_F(AssetDialogTest, tagsAndIconReachTheNodeBrowsersInfoAndTheDatesAreShown) {
    open(curvy::AssetPropertiesSession::blank());
    EXPECT_EQ(find<newui::Label>("datesText")->text(), "Dated when saved");
    type("typeName", "adTestTags");
    names_.push_back("adTestTags");
    type("typeTags", "noise,  organic , noise,,");
    type("typeIcon", "wave");
    EXPECT_EQ(state_->working().tags, (std::vector<std::string>{"noise", "organic"})) << "trimmed, no empty or repeated tags";
    EXPECT_EQ(state_->tagsText(), "noise, organic");
    EXPECT_EQ(state_->working().icon, "wave");
    EXPECT_EQ(ui_->footerText(), "Unsaved changes");

    click("propsApply");
    const jitnodes::NodeTypeInfo info = jitnodes::NodeRegistry::instance().info("adTestTags");
    EXPECT_EQ(info.tags, (std::vector<std::string>{"noise", "organic"}));
    EXPECT_EQ(info.icon, "wave");
    EXPECT_EQ(textOf("typeTags"), "noise, organic") << "Apply shows the tags as they were kept";

    type("typeTags", "other");
    click("propsRevert");
    EXPECT_EQ(textOf("typeTags"), "noise, organic");

    jitnodes::AssetDefinition dated = state_->working();
    dated.created = "2026-12-01";
    dated.modified = "2026-12-19";
    EXPECT_EQ(curvy::AssetPropertiesSession(dated, curvy::AssetPropertiesSession::Kind::asset).datesText(),
              "Created 2026-12-01, changed 2026-12-19");
    dated.modified = dated.created;
    EXPECT_EQ(curvy::AssetPropertiesSession(dated, curvy::AssetPropertiesSession::Kind::asset).datesText(), "Created 2026-12-01");
    click("propsCancel");
}

TEST_F(AssetDialogTest, saveAsksForTheFileWritesItAndClosesTheDialog) {
    open(curvy::AssetPropertiesSession::blank());
    type("typeName", "adTestSave");
    names_.push_back("adTestSave");
    const std::filesystem::path path = curvytest::tempFile("adTestSave.asset.json");
    std::filesystem::remove(path);

    savePath_.clear();   // the user cancels the file dialog
    click("propsSave");
    EXPECT_EQ(suggested_, "adTestSave.asset.json");
    EXPECT_EQ(closedOk_, 0);
    EXPECT_FALSE(AssetLibrary::instance().has("adTestSave"));

    savePath_ = path.string();
    click("propsSave");
    EXPECT_EQ(closedOk_, 1);
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(AssetLibrary::instance().source("adTestSave"), path.string());
    std::filesystem::remove(path);
}

TEST_F(AssetDialogTest, parametersAreAddedSelectedEditedAndRenamed) {
    open(curvy::AssetPropertiesSession::forAsset("wobbleAsset"));
    ui_->showPage(1);
    EXPECT_TRUE(find<newui::View>("pageParameters")->isVisible());
    EXPECT_EQ(ui_->selectedParam(), 0);
    EXPECT_EQ(textOf("paramName"), "amount");
    EXPECT_EQ(textOf("paramMin"), "0");
    EXPECT_EQ(textOf("paramMax"), "10");
    EXPECT_EQ(textOf("paramTooltip"), "How far points move");

    ui_->selectParam(1);
    EXPECT_EQ(textOf("paramName"), "speed");
    EXPECT_EQ(textOf("paramMax"), "");
    type("paramLabel", "Rate");
    type("paramMax", "20");
    EXPECT_EQ(state_->param(1).label, "Rate");
    ASSERT_TRUE(state_->param(1).maximum.has_value());
    EXPECT_EQ(*state_->param(1).maximum, 20.0f);
    type("paramMax", "");
    EXPECT_FALSE(state_->param(1).maximum.has_value());
    type("paramDefault", "not a number");
    EXPECT_EQ(state_->param(1).defaultValue, 3.0f);   // an invalid number is ignored

    type("paramName", "tempo");
    ASSERT_NE(find<newui::TextField>("paramName"), nullptr);
    find<newui::TextField>("paramName")->onReturnPressed(*find<newui::TextField>("paramName"));
    EXPECT_EQ(state_->param(1).name, "tempo");
    EXPECT_EQ(state_->working().renames.at("speed"), "tempo");   // the registered version had it
    EXPECT_NE(state_->working().graphText.find("parent.tempo"), std::string::npos);

    click("paramAdd");
    EXPECT_EQ(state_->paramCount(), 3u);
    EXPECT_EQ(ui_->selectedParam(), 2);
    EXPECT_EQ(textOf("paramName"), "param1");
    click("paramRemove");
    EXPECT_EQ(state_->paramCount(), 2u);
    EXPECT_EQ(ui_->selectedParam(), 1);
}

TEST_F(AssetDialogTest, aRampTypedAsTheDefaultMakesARampParameterAndANumberMakesItANumberAgain) {
    open(curvy::AssetPropertiesSession::forAsset("wobbleAsset"));
    ui_->showPage(1);
    click("paramAdd");
    const std::size_t added = std::size_t(ui_->selectedParam());
    type("paramDefault", "0 0, 1 1");
    EXPECT_TRUE(state_->param(added).ramp);
    EXPECT_EQ(state_->param(added).defaultRamp, "0 0, 1 1");
    EXPECT_EQ(state_->working().validate(), "");
    type("paramDefault", "2");
    EXPECT_FALSE(state_->param(added).ramp);
    EXPECT_EQ(state_->param(added).defaultValue, 2.0f);
}

TEST_F(AssetDialogTest, thePythonPageShowsWhenAnEventRunsAndBlocksAScriptThatBreaksTheRules) {
    open(curvy::AssetPropertiesSession::forAsset("wobbleAsset"));
    ui_->showPage(3);
    EXPECT_GE(ui_->eventRowCount(), 8u);
    EXPECT_EQ(ui_->selectedEvent(), "module");
    EXPECT_NE(ui_->eventWhen().find("Once per session"), std::string::npos);
    ui_->selectEvent("onFrameChanged");
    EXPECT_NE(ui_->eventWhen().find("The playhead moved"), std::string::npos);
    EXPECT_EQ(find<newui::Label>("eventTitle")->text(), "onFrameChanged");
    EXPECT_EQ(find<newui::Label>("eventArgs")->text(), "node, frame, playing");
    EXPECT_FALSE(ui_->eventHasScriptMark("onFrameChanged"));

    ui_->typeScript("x = 1\nnode.set_float('amount', x)");
    EXPECT_TRUE(state_->hasScript("onFrameChanged"));
    EXPECT_TRUE(ui_->eventHasScriptMark("onFrameChanged"));
    EXPECT_NE(find<newui::Label>("pythonProblem")->text().find("2:1 cannot change this asset"), std::string::npos);
    EXPECT_NE(ui_->footerText().find("onFrameChanged 2:1"), std::string::npos);
    EXPECT_FALSE(find<newui::Button>("propsApply")->isEnabled());
    EXPECT_FALSE(find<newui::Button>("propsSave")->isEnabled());

    ui_->typeScript("print(node.get_float('amount'))");
    EXPECT_TRUE(find<newui::Button>("propsApply")->isEnabled());
    EXPECT_EQ(find<newui::Label>("pythonProblem")->text(), "");
    ui_->selectEvent("onCreated");
    EXPECT_FALSE(find<newui::Label>("eventTitle")->text() == "onFrameChanged");
    EXPECT_FALSE(state_->hasScript("onCreated"));
}

TEST_F(AssetDialogTest, theContentsPageNamesTheNodeCountAndTheBrushNoteAppearsForABrush) {
    open(curvy::AssetPropertiesSession::forAsset("wobbleAsset"));
    ui_->showPage(2);
    EXPECT_EQ(find<newui::Label>("contentsInfo")->text(), "2 nodes. Instances cannot be entered.");
    EXPECT_EQ(find<newui::Label>("brushNote")->text(), "");
    EXPECT_FALSE(find<newui::Button>("matchCurrent")->isEnabled());   // no callback: nothing to match against
    state_->setName("adTestBrush");
    jitnodes::AssetParam a;
    a.name = "referenceWidth";
    jitnodes::AssetParam b;
    b.name = "guideLength";
    state_->setParam(state_->addParam(), a);
    state_->setParam(state_->addParam(), b);
    ui_->refresh();
    EXPECT_NE(find<newui::Label>("brushNote")->text().find("brush"), std::string::npos);
}
