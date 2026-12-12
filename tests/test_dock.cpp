#include "curvy/ui/workspace/panelscontroller.h"

#include "curvy/ui/tools/toolbox.h"

#include "testsupport.h"

#include <newui/mouse_constants.h>

#include <filesystem>

using curvy::DockSide;
using curvy::Settings;

namespace {

    class DockTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            store_ = curvytest::tempFile("curvy_test_dock.json5");
            std::filesystem::remove(store_);
            window().setSettingsPath(store_.u8string());   // the only file a test writes to
        }

        void TearDown() override {
            std::filesystem::remove(store_);
            WorkspaceTest::TearDown();
        }

        curvy::PanelsController& docks() { return window().panels(); }
        float canvasWidth() { return window().canvas().bounds().size().width; }
        float canvasHeight() { return window().canvas().bounds().size().height; }
        void layout() { frame_.rootView().updateLayout(); }
        // The left area holds the toolbox and is fixed to its width; these tests are about an area that can be sized, so it is made one again,
        // hidden as the others start.
        void sizableLeft() {
            docks().setDockFixedSize(DockSide::Left, 0.0f);
            docks().setDockCollapsed(DockSide::Left, true);
            layout();
        }

        // Press on a splitter's divider, drag it along the given positions (measured along the splitter), and let go.
        void drag(DockSide side, std::initializer_list<float> path) {
            newui::Splitter* splitter = docks().dockSplitter(side);
            const bool horizontal = side == DockSide::Left || side == DockSide::Right;
            auto at = [horizontal](float along) { return horizontal ? newui::Point(along, 100.0f) : newui::Point(100.0f, along); };
            splitter->onMouseDown(*splitter, at(splitter->splitPosition() + 2.0f), newui::mbmLeftButton, 0);
            for (float along : path) {
                splitter->onMouseMove(*splitter, at(along), newui::mbmLeftButton, 0);
                layout();
            }
            splitter->onMouseUp(*splitter, at(path.end()[-1]), newui::mbmLeftButton, 0);
            layout();
        }

        std::filesystem::path store_;
    };
}

TEST_F(DockTest, EveryAreaButTheToolboxOneStartsHidden) {
    for (DockSide side : {DockSide::Top, DockSide::Right, DockSide::Bottom}) {
        ASSERT_NE(nullptr, docks().dockSplitter(side));
        EXPECT_TRUE(docks().dockCollapsed(side));
        EXPECT_FALSE(docks().dockArea(side)->isVisible());
        EXPECT_TRUE(docks().dockSplitter(side)->isResizable());
    }
    EXPECT_FALSE(docks().dockCollapsed(DockSide::Left));
    EXPECT_TRUE(docks().dockArea(DockSide::Left)->isVisible());
    EXPECT_FALSE(docks().dockSplitter(DockSide::Left)->isResizable());
    EXPECT_EQ(window().toolbox().preferredWidth(), docks().dockSize(DockSide::Left));
}

TEST_F(DockTest, AFixedAreaIgnoresADragAndTheSavedSize) {
    const float fixed = docks().dockSize(DockSide::Left);
    drag(DockSide::Left, {150.0f, 303.0f});
    EXPECT_EQ(fixed, docks().dockSplitter(DockSide::Left)->splitPosition());
    docks().setDockSize(DockSide::Left, 300.0f);
    layout();
    EXPECT_EQ(fixed, docks().dockSplitter(DockSide::Left)->splitPosition()) << "the settings keep 300 for when it is not fixed";
    docks().setDockFixedSize(DockSide::Left, 0.0f);
    layout();
    EXPECT_EQ(300.0f, docks().dockSplitter(DockSide::Left)->splitPosition());
    EXPECT_TRUE(docks().dockSplitter(DockSide::Left)->isResizable());
}

TEST_F(DockTest, ShowingAnAreaGivesItsSizeAndTheCanvasTakesTheRest) {
    sizableLeft();
    const float full = canvasWidth();
    docks().toggle(DockSide::Left);
    layout();
    EXPECT_FALSE(docks().dockCollapsed(DockSide::Left));
    EXPECT_TRUE(docks().dockArea(DockSide::Left)->isVisible());
    EXPECT_EQ(220.0f, docks().dockSplitter(DockSide::Left)->splitPosition());
    EXPECT_EQ(full - 220.0f, canvasWidth());
}

TEST_F(DockTest, ADoubleClickOnTheSplitterHidesAndRestoresTheArea) {
    sizableLeft();
    const float full = canvasWidth();
    docks().toggle(DockSide::Left);
    layout();
    newui::Splitter* left = docks().dockSplitter(DockSide::Left);
    left->onMouseDblClick(*left, newui::Point(left->splitPosition() + 2.0f, 100.0f), newui::mbmLeftButton, 0);
    layout();
    EXPECT_TRUE(docks().dockCollapsed(DockSide::Left));
    EXPECT_FALSE(docks().dockArea(DockSide::Left)->isVisible());
    EXPECT_EQ(full, canvasWidth());
    left->onMouseDblClick(*left, newui::Point(2.0f, 100.0f), newui::mbmLeftButton, 0);
    layout();
    EXPECT_FALSE(docks().dockCollapsed(DockSide::Left));
    EXPECT_EQ(220.0f, left->splitPosition()) << "it comes back at the same size";
}

TEST_F(DockTest, DraggingResizesAnAreaAndTheSizeComesBackAfterHiding) {
    sizableLeft();
    docks().toggle(DockSide::Left);
    layout();
    drag(DockSide::Left, {250.0f, 303.0f});   // the divider centres on the cursor: 6 thick, so its near edge ends at 300
    EXPECT_EQ(300.0f, docks().dockSize(DockSide::Left));
    docks().toggle(DockSide::Left);
    docks().toggle(DockSide::Left);
    EXPECT_EQ(300.0f, docks().dockSplitter(DockSide::Left)->splitPosition());
}

TEST_F(DockTest, DraggingTheTopOrLeftSplitterFarPastTheEdgeStopsAtTheMinimum) {
    sizableLeft();
    for (DockSide side : {DockSide::Top, DockSide::Left}) {
        docks().setDockCollapsed(side, false);
        layout();
        const float grab = docks().dockSplitter(side)->splitPosition();
        drag(side, {grab - 50.0f, 20.0f, -5.0f, -500.0f});
        EXPECT_FALSE(docks().dockCollapsed(side));
        EXPECT_TRUE(docks().dockArea(side)->isVisible());
        EXPECT_EQ(Settings::minDockSize, docks().dockSplitter(side)->splitPosition());
        EXPECT_EQ(Settings::minDockSize, docks().dockSize(side));
    }
    EXPECT_GT(canvasWidth(), 0.0f);
    EXPECT_GT(canvasHeight(), 0.0f);
}

TEST_F(DockTest, DraggingTheOtherWayLeavesTheCanvasRoom) {
    sizableLeft();
    for (DockSide side : {DockSide::Top, DockSide::Left}) {
        docks().setDockCollapsed(side, false);
        layout();
        docks().dockSplitter(side)->setSplitPosition(100000.0f);
        layout();
        EXPECT_GE(canvasWidth(), 50.0f);
        EXPECT_GE(canvasHeight(), 50.0f);
        docks().setDockSize(side, 300.0f);
    }
}

TEST_F(DockTest, DraggingAHiddenAreasSplitterOpensIt) {
    sizableLeft();
    ASSERT_TRUE(docks().dockCollapsed(DockSide::Left));
    drag(DockSide::Left, {40.0f, 150.0f});
    EXPECT_FALSE(docks().dockCollapsed(DockSide::Left));
    EXPECT_TRUE(docks().dockArea(DockSide::Left)->isVisible()) << "the area is shown again, not just made room for";
    EXPECT_GE(docks().dockArea(DockSide::Left)->bounds().size().width, Settings::minDockSize);
}

TEST_F(DockTest, TheViewRingShowsTheRightArea) {
    window().runCommand("view.properties");
    layout();
    EXPECT_FALSE(docks().dockCollapsed(DockSide::Right));
    EXPECT_EQ(268.0f, docks().dockSplitter(DockSide::Right)->splitPosition());
    EXPECT_EQ(docks().dockArea(DockSide::Right), docks().dockSplitter(DockSide::Right)->childViews()[1]);
    EXPECT_EQ(268.0f, docks().dockArea(DockSide::Right)->bounds().size().width);
}

TEST_F(DockTest, SizesAndHiddenFlagsAreSavedAndReadBack) {
    sizableLeft();
    docks().toggle(DockSide::Left);
    docks().setDockSize(DockSide::Left, 300.0f);
    docks().toggle(DockSide::Right);
    const Settings back = Settings::load(store_.u8string());
    EXPECT_EQ(300.0f, back.docks[1].size);
    EXPECT_FALSE(back.docks[1].collapsed);
    EXPECT_FALSE(back.docks[2].collapsed);
    EXPECT_TRUE(back.docks[0].collapsed);
    EXPECT_TRUE(back.docks[3].collapsed);
}

TEST_F(DockTest, SwitchingTheThemeIsSaved) {
    window().runCommand("view.theme");
    EXPECT_EQ(Settings::ThemeChoice::Light, Settings::load(store_.u8string()).theme);
    window().runCommand("view.theme");
    EXPECT_EQ(Settings::ThemeChoice::Dark, Settings::load(store_.u8string()).theme);
}
