#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/ui/workspace/docklayout.h"

#include <newui/runloop.h>

#include <string>
#include <vector>

// The panel table of the window: which panels there are, in what order and state, and what is saved about them.
namespace {

    class PanelTableTest : public curvytest::WorkspaceTest {
    protected:
        curvy::ScriptConsole* startupConsole() override {
            return &curvytest::sharedConsole();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            curvytest::sharedConsole().setMainThreadPoster(nullptr);
        }

        std::vector<std::string> lines() {
            std::vector<std::string> result;
            for (const curvy::PanelInfo& info : window().panelLayout().panels()) {
                result.push_back(info.id + " | " + info.title + (info.collapsed ? " | collapsed" : ""));
            }
            return result;
        }

        std::vector<std::string> saved() const {
            std::vector<std::string> result;
            for (const curvy::Settings::PanelState& state : settings_.panels) {
                std::string line = state.id;
                line += state.collapsed ? " collapsed" : "";
                line += state.userHidden ? " hidden" : "";
                line += state.floating ? " floating" : "";
                result.push_back(line);
            }
            return result;
        }
    };


    // As the settings of an earlier session would have it: one panel left open that starts collapsed, one the other way round.
    class PanelStartupStateTest : public PanelTableTest {
    protected:
        void SetUp() override {
            curvy::Settings::PanelState assets;
            assets.id = "assets";
            curvy::Settings::PanelState document;
            document.id = "document";
            document.collapsed = true;
            settings_.panels = {assets, document};
            PanelTableTest::SetUp();
        }
    };

}

TEST_F(PanelStartupStateTest, theSavedStateWinsOverTheDefault) {
    EXPECT_FALSE(window().rightDock().panel("assets")->collapsed());
    EXPECT_TRUE(window().rightDock().panel("document")->collapsed());
    EXPECT_TRUE(window().rightDock().panel("timeline")->collapsed()) << "not saved, so the default";
}

TEST_F(PanelStartupStateTest, panelsNewerThanTheSavedLayoutGoAfterTheSavedOnes) {
    const std::vector<std::string> expected = {
        "node", "transform", "toolOptions", "select", "assets", "document", "pyconsole", "pyeditor", "timeline", "activity", "preview", "xsheet",
        "outline", "animLayers", "sideView", "effects", "symbols"};
    std::vector<std::string> ids;
    for (const curvy::PanelInfo& info : window().panelLayout().panels()) {
        ids.push_back(info.id);
    }
    EXPECT_EQ(ids, expected);
}

TEST_F(PanelTableTest, hasThePanelsInOrderWithTheirDefaults) {
    const std::vector<std::string> expected = {
        "document | Document",
        "node | Node",
        "transform | Transform",
        "toolOptions | Tool Options",
        "select | Select by | collapsed",
        "assets | Assets | collapsed",
        "pyconsole | Python Console",
        "pyeditor | Python Script Editor",
        "timeline | Frame range | collapsed",
        "activity | Activity | collapsed",
        "preview | Preview | collapsed",
        "xsheet | Xsheet | collapsed",
        "outline | Outline",
        "animLayers | Anim Layers | collapsed",
        "sideView | Side view | collapsed",
        "effects | Effects | collapsed",
        "symbols | Symbols | collapsed"};
    EXPECT_EQ(lines(), expected);
    for (const curvy::PanelInfo& info : window().panelLayout().panels()) {
        EXPECT_EQ(info.side, curvy::DockSide::Right) << info.id;
        ASSERT_NE(nullptr, window().rightDock().panel(info.id)) << info.id;
        EXPECT_EQ(window().rightDock().panel(info.id)->parent(), &window().rightDock()) << info.id;
        EXPECT_EQ(window().rightDock().panel(info.id)->collapsed(), info.collapsed) << info.id;
    }
}

TEST_F(PanelTableTest, aPanelThatStartsCollapsedOpensWhenAsked) {
    curvy::Panel& assets = *window().rightDock().panel("assets");
    ASSERT_TRUE(assets.collapsed());
    assets.setCollapsed(false);
    EXPECT_FALSE(window().panelLayout().find("assets")->collapsed);
}

TEST_F(PanelTableTest, savesNothingUntilAPanelChanges) {
    EXPECT_TRUE(settings_.panels.empty());
}

TEST_F(PanelTableTest, savesEveryPanelAsTheUserLeftIt) {
    curvy::DockLayout& layout = window().panelLayout();
    layout.setUserHidden("transform", true);
    layout.tearOff("node", 300.0f, 250.0f);
    layout.move("timeline", 0);
    window().rightDock().panel("document")->setCollapsed(true);
    const std::vector<std::string> expected = {
        "timeline collapsed",
        "document collapsed",
        "node floating",
        "transform hidden",
        "toolOptions",
        "select collapsed",
        "assets collapsed",
        "pyconsole",
        "pyeditor",
        "activity collapsed",
        "preview collapsed",
        "xsheet collapsed",
        "outline",
        "animLayers collapsed",
        "sideView collapsed",
        "effects collapsed",
        "symbols collapsed"};
    EXPECT_EQ(saved(), expected);
}
