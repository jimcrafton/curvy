#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/docklayout.h"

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
        "timeline | Timeline | collapsed"};
    EXPECT_EQ(lines(), expected);
    for (const curvy::PanelInfo& info : window().panelLayout().panels()) {
        EXPECT_EQ(info.side, curvy::DockSide::Right) << info.id;
        ASSERT_NE(nullptr, window().rightDock().panel(info.id)) << info.id;
        EXPECT_EQ(window().rightDock().panel(info.id)->parent(), &window().rightDock()) << info.id;
    }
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
    // The table's `collapsed` default never reaches the panel views, so Select by and Timeline are saved as open.
    const std::vector<std::string> expected = {
        "timeline",
        "document collapsed",
        "node floating",
        "transform hidden",
        "toolOptions",
        "select",
        "assets",
        "pyconsole",
        "pyeditor"};
    EXPECT_EQ(saved(), expected);
}
