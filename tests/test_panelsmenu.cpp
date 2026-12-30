#include "curvy/ui/timeline/xsheetpanel.h"
#include "curvy/ui/workspace/panel.h"
#include "curvy/ui/workspace/panelscontroller.h"

#include "testsupport.h"

using curvy::DockSide;
using curvy::PanelMenuEntry;

namespace {

    class PanelsMenuTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            curvytest::WorkspaceTest::SetUp();
            window().panels().onPresentMenu += [this](curvy::PanelsController&, const std::vector<PanelMenuEntry>& entries, const newui::Point&) {
                shown_ = entries;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            };
        }

        std::vector<PanelMenuEntry> shown_;   // what the last menu would have shown

        curvy::DockLayout& layout() { return window().panelLayout(); }

        static const PanelMenuEntry* line(const std::vector<PanelMenuEntry>& entries, const std::string& text) {
            for (const PanelMenuEntry& entry : entries) {
                if (entry.text == text) {
                    return &entry;
                }
            }
            return nullptr;
        }
    };
}

TEST_F(PanelsMenuTest, ThePanelsButtonListsEveryPanelWithATickOnTheShownOnes) {
    const auto entries = window().panelsMenuEntries();
    const PanelMenuEntry* document = line(entries, "Document");
    ASSERT_NE(nullptr, document);
    EXPECT_TRUE(document->checked);
    layout().setUserHidden("document", true);
    EXPECT_FALSE(line(window().panelsMenuEntries(), "Document")->checked);
}

TEST_F(PanelsMenuTest, TheDockLineShowsOrHidesTheDock) {
    EXPECT_TRUE(window().panels().dockCollapsed(DockSide::Right));
    EXPECT_EQ(nullptr, line(window().panelsMenuEntries(), "Hide panel dock"));
    line(window().panelsMenuEntries(), "Show panel dock")->run();
    EXPECT_FALSE(window().panels().dockCollapsed(DockSide::Right));
    line(window().panelsMenuEntries(), "Hide panel dock")->run();
    EXPECT_TRUE(window().panels().dockCollapsed(DockSide::Right));
}

TEST_F(PanelsMenuTest, ClickingAShownPanelHidesIt) {
    line(window().panelsMenuEntries(), "Document")->run();
    EXPECT_TRUE(layout().find("document")->userHidden);
    EXPECT_FALSE(window().documentPanel().isVisible());
}

TEST_F(PanelsMenuTest, ClickingAHiddenPanelShowsItAndOpensTheDock) {
    layout().setUserHidden("document", true);
    ASSERT_TRUE(window().panels().dockCollapsed(DockSide::Right));
    line(window().panelsMenuEntries(), "Document")->run();
    EXPECT_FALSE(layout().find("document")->userHidden);
    EXPECT_TRUE(window().documentPanel().isVisible());
    EXPECT_FALSE(window().panels().dockCollapsed(DockSide::Right));
}

TEST_F(PanelsMenuTest, AFloatingPanelShownFromTheMenuLeavesTheDockAlone) {
    layout().tearOff("document", 200.0f, 200.0f);
    layout().setUserHidden("document", true);
    EXPECT_FALSE(window().panels().floatingShowing("document"));
    line(window().panelsMenuEntries(), "Document")->run();
    EXPECT_TRUE(window().panels().floatingShowing("document"));
    EXPECT_TRUE(window().panels().dockCollapsed(DockSide::Right));
}

TEST_F(PanelsMenuTest, ThePanelsOwnMenuCollapsesAndExpands) {
    curvy::Panel& panel = window().documentPanel();
    auto entries = window().panels().panelMenuEntries(panel,newui::Point(10.0f, 10.0f));
    ASSERT_NE(nullptr, line(entries, "Collapse"));
    line(entries, "Collapse")->run();
    EXPECT_TRUE(panel.collapsed());
    EXPECT_TRUE(layout().find("document")->collapsed);
    entries = window().panels().panelMenuEntries(panel,newui::Point(10.0f, 10.0f));
    EXPECT_NE(nullptr, line(entries, "Expand"));
}

TEST_F(PanelsMenuTest, ThePanelsOwnMenuFloatsAndDocks) {
    curvy::Panel& panel = window().documentPanel();
    auto entries = window().panels().panelMenuEntries(panel,newui::Point(300.0f, 200.0f));
    ASSERT_NE(nullptr, line(entries, "Float"));
    EXPECT_EQ(nullptr, line(entries, "Dock"));
    line(entries, "Float")->run();
    EXPECT_TRUE(layout().find("document")->floating);
    EXPECT_FLOAT_EQ(300.0f, layout().find("document")->floatX);
    EXPECT_TRUE(window().panels().floatingShowing("document"));
    entries = window().panels().panelMenuEntries(panel,newui::Point(0.0f, 0.0f));
    ASSERT_NE(nullptr, line(entries, "Dock"));
    EXPECT_EQ(nullptr, line(entries, "Float"));
    line(entries, "Dock")->run();
    EXPECT_FALSE(layout().find("document")->floating);
}

TEST_F(PanelsMenuTest, ThePanelsOwnMenuHidesIt) {
    curvy::Panel& panel = window().documentPanel();
    line(window().panels().panelMenuEntries(panel,newui::Point(0.0f, 0.0f)), "Hide")->run();
    EXPECT_TRUE(layout().find("document")->userHidden);
}

TEST_F(PanelsMenuTest, TheDocumentPanelsMenuButtonReachesTheWorkspace) {
    int menus = 0;
    window().rightDock().onPanelMenu += [&](curvy::PanelDock&, curvy::Panel&, const newui::Point&) {
        ++menus;
        return newui::SyncReturn::Handled;
    };
    window().documentPanel().menuButton().onClick(window().documentPanel().menuButton());
    EXPECT_EQ(1, menus);
    EXPECT_NE(nullptr, line(shown_, "Collapse"));   // and the workspace showed the panel's own menu
}

TEST_F(PanelsMenuTest, AFloatingPanelCannotCollapseOrBeResized) {
    curvy::Panel& panel = window().documentPanel();
    layout().tearOff("document", 200.0f, 200.0f);
    ASSERT_TRUE(window().panels().floatingShowing("document"));
    EXPECT_FALSE(panel.caret().isEnabled());
    EXPECT_FALSE(panel.resizeHandleVisible());
    const auto entries = window().panels().panelMenuEntries(panel,newui::Point(10.0f, 10.0f));
    EXPECT_EQ(nullptr, line(entries, "Collapse"));
    EXPECT_EQ(nullptr, line(entries, "Expand"));
    layout().dock("document");
    EXPECT_TRUE(panel.caret().isEnabled());
    EXPECT_TRUE(panel.resizeHandleVisible());
}

TEST_F(PanelsMenuTest, EveryLineOfTheTopBarMenusIsARegisteredCommand) {
    for (const auto& entries : {window().viewMenuEntries(), window().panelsMenuEntries(), window().scriptsMenuEntries()}) {
        for (const PanelMenuEntry& entry : entries) {
            if (entry.separator || entry.command.empty()) {
                continue;   // a script file of the Scripts menu
            }
            EXPECT_TRUE(window().commandWired(entry.command)) << entry.text << " runs " << entry.command;
        }
    }
    for (const PanelMenuEntry& entry : window().panelsMenuEntries()) {
        EXPECT_TRUE(entry.separator || !entry.command.empty()) << entry.text;
    }
    for (const PanelMenuEntry& entry : window().viewMenuEntries()) {
        EXPECT_TRUE(entry.separator || !entry.command.empty()) << entry.text;
    }
}

TEST_F(PanelsMenuTest, TheViewMenuChoosesTheWorkspaceWhichSetsTheTimelineAndTheSelectToolsMode) {
    window().newDocument("Poster", 400.0f, 300.0f);
    curvy::SelectionModel& selection = window().graph().selectionModel();
    ASSERT_NE(nullptr, line(window().viewMenuEntries(), "Animate workspace"));
    EXPECT_TRUE(line(window().viewMenuEntries(), "Draw workspace")->checked) << "drawing first";
    EXPECT_EQ(curvy::TransformMode::Local, selection.transformMode());

    line(window().viewMenuEntries(), "Animate workspace")->run();
    EXPECT_EQ(curvy::Settings::WorkspaceKind::Animate, settings_.workspaceKind);
    EXPECT_TRUE(line(window().viewMenuEntries(), "Animate workspace")->checked);
    EXPECT_TRUE(window().timeline().isShown());
    EXPECT_EQ(curvy::TransformMode::Object, selection.transformMode());

    window().runCommand("select.transformMode");
    EXPECT_EQ(curvy::TransformMode::Local, selection.transformMode()) << "` switches by hand";
    EXPECT_EQ(curvy::Settings::WorkspaceKind::Animate, settings_.workspaceKind) << "the workspace stays";

    window().runCommand("workspace.draw");
    EXPECT_FALSE(window().timeline().isShown());
    EXPECT_EQ(curvy::TransformMode::Local, selection.transformMode());
    window().runCommand("select.objectMode");
    EXPECT_EQ(curvy::TransformMode::Object, selection.transformMode());
    window().runCommand("workspace.draw");
    EXPECT_EQ(curvy::TransformMode::Local, selection.transformMode()) << "choosing the workspace again sets its mode again";
}

TEST_F(PanelsMenuTest, ThePanelCommandTicksAndTogglesItsPanel) {
    EXPECT_EQ("panels.document", line(window().panelsMenuEntries(), "Document")->command);
    window().runCommand("panels.document");
    EXPECT_TRUE(layout().find("document")->userHidden);
    EXPECT_FALSE(line(window().panelsMenuEntries(), "Document")->checked);
    window().runCommand("panels.document");
    EXPECT_FALSE(layout().find("document")->userHidden);
}

// The palette and the ring designer list the registry as it is, so one command per panel there is one line per panel in both.
TEST_F(PanelsMenuTest, EveryPanelHasOneCommandAndNoOther) {
    for (const curvy::PanelSpec& spec : window().panels().specs()) {
        int naming = 0;
        for (const curvy::CommandRegistry::Entry& entry : window().commands().all()) {
            if (entry.id.rfind("panel", 0) == 0 && entry.id != "panels.resetLayout" && entry.id.find(spec.id) != std::string::npos) {
                ++naming;
            }
        }
        EXPECT_EQ(1, naming) << spec.id;
        EXPECT_TRUE(window().commands().has("panels." + spec.id)) << spec.id;
    }
    for (const char* gone : {"panel.activity", "panel.preview", "panel.xsheet"}) {
        EXPECT_FALSE(window().commands().has(gone)) << gone;
    }
}

TEST_F(PanelsMenuTest, ShowingAPanelFromItsCommandExpandsIt) {
    curvy::Panel& panel = window().xsheetPanel();
    ASSERT_TRUE(panel.collapsed()) << "the Xsheet starts collapsed";
    window().runCommand("panels.xsheet");
    EXPECT_TRUE(layout().find("xsheet")->userHidden) << "shown, so the command puts it away";
    window().runCommand("panels.xsheet");
    EXPECT_FALSE(layout().find("xsheet")->userHidden);
    EXPECT_FALSE(panel.collapsed()) << "and brings it back open";
    EXPECT_FALSE(window().panels().dockCollapsed(DockSide::Right));
}

TEST_F(PanelsMenuTest, TheTimelinesSidePanelIsFrameRangeSoTimelineNamesOnlyTheBottomTimeline) {
    EXPECT_NE(nullptr, line(window().panelsMenuEntries(), "Frame range"));
    EXPECT_EQ(nullptr, line(window().panelsMenuEntries(), "Timeline"));
    EXPECT_EQ("panels.timeline", line(window().panelsMenuEntries(), "Frame range")->command) << "the id stays, so saved layouts match";
    for (const curvy::PanelSpec& spec : window().panels().specs()) {
        if (spec.id == "timeline") {
            ASSERT_NE(nullptr, spec.panel);
            EXPECT_EQ("Frame range", spec.panel->title());
        }
    }
    EXPECT_EQ("view.timeline", line(window().viewMenuEntries(), "Timeline")->command);
}

TEST_F(PanelsMenuTest, TheConsoleAndTheEditorAreInBothThePanelsAndTheScriptsMenusWithOneCommand) {
    if (!window().commands().has("panels.pyconsole")) {
        GTEST_SKIP() << "no Python";
    }
    EXPECT_EQ("panels.pyconsole", line(window().panelsMenuEntries(), "Python Console")->command);
    EXPECT_EQ("panels.pyconsole", line(window().scriptsMenuEntries(), "Console")->command);
    EXPECT_EQ("panels.pyeditor", line(window().panelsMenuEntries(), "Python Script Editor")->command);
    EXPECT_EQ("panels.pyeditor", line(window().scriptsMenuEntries(), "Script editor")->command);
}

TEST_F(PanelsMenuTest, ResetPanelLayoutDocksShowsAndReordersEveryPanel) {
    layout().tearOff("node", 200.0f, 200.0f);
    layout().setUserHidden("document", true);
    layout().move("transform", 0);
    window().documentPanel().setCollapsed(true);
    line(window().panelsMenuEntries(), "Reset panel layout")->run();
    EXPECT_FALSE(layout().find("node")->floating);
    EXPECT_FALSE(layout().find("document")->userHidden);
    EXPECT_FALSE(window().documentPanel().collapsed());
    EXPECT_FALSE(window().panels().dockCollapsed(DockSide::Right));
    std::vector<std::string> order;
    for (const curvy::PanelInfo& info : layout().panels()) {
        order.push_back(info.id);
    }
    std::vector<std::string> table;
    for (const curvy::PanelSpec& spec : window().panels().specs()) {
        table.push_back(spec.id);
    }
    EXPECT_EQ(table, order);
}

TEST_F(PanelsMenuTest, TheViewMenuTicksWhatIsShown) {
    window().newDocument("Poster", 400.0f, 300.0f);   // the graph shows only with a document
    const std::vector<PanelMenuEntry> view = window().viewMenuEntries();
    const PanelMenuEntry* graph = line(view, "Graph");
    ASSERT_NE(nullptr, graph);
    EXPECT_EQ("view.graph", graph->command);
    EXPECT_FALSE(graph->checked);
    graph->run();
    EXPECT_TRUE(window().graphShown());
    EXPECT_TRUE(line(window().viewMenuEntries(), "Graph")->checked);
    const bool timeline = window().timeline().isShown();
    EXPECT_EQ(timeline, line(window().viewMenuEntries(), "Timeline")->checked);
    line(window().viewMenuEntries(), "Timeline")->run();
    EXPECT_NE(timeline, window().timeline().isShown());
    const bool toolbox = !window().panels().dockCollapsed(DockSide::Left);
    EXPECT_EQ(toolbox, line(window().viewMenuEntries(), "Toolbox")->checked);
}

TEST_F(PanelsMenuTest, TheTopBarButtonsShowTheirMenusUnderThemselves) {
    for (const char* name : {"editMenuButton", "viewButton", "panelsButton", "scriptsButton"}) {
        auto* button = dynamic_cast<newui::ToolbarButton*>(frame_.rootView().findView(name));
        ASSERT_NE(nullptr, button) << name;
        EXPECT_FALSE(button->icon().empty()) << name;
    }
    auto* view = dynamic_cast<newui::ToolbarButton*>(frame_.rootView().findView("viewButton"));
    view->onClick(*view);
    EXPECT_NE(nullptr, line(shown_, "Graph"));
    auto* panels = dynamic_cast<newui::ToolbarButton*>(frame_.rootView().findView("panelsButton"));
    panels->onClick(*panels);
    EXPECT_NE(nullptr, line(shown_, "Document"));
    EXPECT_NE(nullptr, line(shown_, "Reset panel layout"));
    for (const char* gone : {"toolbarToggle", "propertiesToggle", "scriptsToggle", "graphToggle", "timelineToggle"}) {
        EXPECT_EQ(nullptr, frame_.rootView().findView(gone)) << gone;
    }
}
