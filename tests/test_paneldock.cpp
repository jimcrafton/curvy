#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/paneldock.h"

#include "testsupport.h"

using curvy::DockSide;
using newui::Point;

namespace {

    class PanelDockTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            curvytest::WorkspaceTest::SetUp();
            window().panels().onPresentMenu += [](curvy::PanelsController&, const std::vector<curvy::PanelMenuEntry>&, const Point&) {
                return newui::SyncReturn(newui::SyncReturn::Handled);   // the native popup would block
            };
            layout().setUserHidden("node", true);   // these tests are about two panels: Document and the sample
            layout().setUserHidden("transform", true);
            layout().setUserHidden("toolOptions", true);
            layout().setUserHidden("select", true);
            layout().setUserHidden("assets", true);
            layout().setUserHidden("timeline", true);
            layout().setUserHidden("activity", true);
            layout().setUserHidden("preview", true);
            layout().setUserHidden("xsheet", true);
            layout().setUserHidden("outline", true);
            layout().setUserHidden("animLayers", true);
            layout().setUserHidden("effects", true);
            layout().setUserHidden("symbols", true);
            window().panels().setDockCollapsed(DockSide::Right, false);   // the dock must have a size for "outside it" to mean something
            frame_.rootView().updateLayout();
        }

        curvy::PanelDock& dock() { return window().rightDock(); }
        curvy::DockLayout& layout() { return window().panelLayout(); }

        // Adds a second panel under the Document panel.
        curvy::Panel& addSample() {
            curvy::PanelInfo info;
            info.id = "sample";
            info.title = "Sample";
            layout().add(info);
            auto* panel = new curvy::Panel("sample", "Sample");
            dock().addPanel(panel);
            return *panel;
        }

        // The screen point in the middle of the panel's title bar, `dy` lower.
        Point titlePoint(curvy::Panel& panel, float dy = 0.0f) {
            return panel.localToScreen(Point(60.0f, 10.0f + dy));
        }

        void drag(curvy::Panel& panel, const Point& to) {
            const Point from = titlePoint(panel);
            panel.pressTitle(from);
            panel.moveTitle(Point(from.x, from.y + 6.0f), true);
            panel.moveTitle(to, true);
        }
    };
}

TEST_F(PanelDockTest, PanelsStackInTheLayoutOrder) {
    curvy::Panel& sample = addSample();
    curvy::Panel& document = window().documentPanel();
    EXPECT_LT(document.bounds().top(), sample.bounds().top());
    EXPECT_FLOAT_EQ(document.bounds().top() + document.desiredHeight() + curvy::PanelDock::kSpacing, sample.bounds().top());
}

TEST_F(PanelDockTest, CollapsingAPanelPullsTheNextOneUp) {
    curvy::Panel& sample = addSample();
    curvy::Panel& document = window().documentPanel();
    const float before = sample.bounds().top();
    document.setCollapsed(true);
    EXPECT_TRUE(layout().find("document")->collapsed);
    EXPECT_LT(sample.bounds().top(), before);
}

// A panel's content may ask for more room while it is docked (a node panel opening its code editor): the dock gives it at once.
TEST_F(PanelDockTest, ANewPreferredHeightResizesThePanelAndMovesTheNextOne) {
    curvy::Panel& sample = addSample();
    curvy::Panel& document = window().documentPanel();
    document.setPreferredBodyHeight(150.0f);
    document.setPreferredBodyHeight(300.0f);
    EXPECT_FLOAT_EQ(document.desiredHeight(), document.bounds().height());
    EXPECT_FLOAT_EQ(document.bounds().top() + document.desiredHeight() + curvy::PanelDock::kSpacing, sample.bounds().top());
}

TEST_F(PanelDockTest, CloseHidesTheDockedPanel) {
    curvy::Panel& sample = addSample();
    curvy::Panel& document = window().documentPanel();
    sample.closeButton().onClick(sample.closeButton());
    EXPECT_TRUE(layout().find("sample")->userHidden);
    EXPECT_FALSE(sample.isVisible());
    EXPECT_TRUE(document.isVisible());
}

TEST_F(PanelDockTest, DraggingATitleBelowTheNextPanelReordersThem) {
    curvy::Panel& sample = addSample();
    curvy::Panel& document = window().documentPanel();
    drag(document, titlePoint(sample, 120.0f));
    EXPECT_GE(dock().dropLineY(), 0.0f);
    document.releaseTitle(titlePoint(sample, 120.0f));
    EXPECT_LT(dock().dropLineY(), 0.0f);
    EXPECT_EQ((std::vector<std::string>{"sample", "document"}), layout().docked(DockSide::Right));
    EXPECT_LT(sample.bounds().top(), document.bounds().top());
}

TEST_F(PanelDockTest, DroppingOnItsOwnPlaceChangesNothing) {
    curvy::Panel& sample = addSample();
    curvy::Panel& document = window().documentPanel();
    drag(document, titlePoint(document, 4.0f));
    document.releaseTitle(titlePoint(document, 4.0f));
    EXPECT_EQ((std::vector<std::string>{"document", "sample"}), layout().docked(DockSide::Right));
    (void)sample;
}

TEST_F(PanelDockTest, anOwnedPanelTheLayoutDoesNotKnowIsFreed) {
    auto* panel = frame_.rootView().createOwned<curvy::Panel>("unlisted", "Unlisted");
    bool freed = false;
    panel->onFreeing() += [&freed](newui::Component&) {
        freed = true;
        return newui::SyncReturn::Ignored;
    };
    EXPECT_THROW(dock().addPanel(panel), std::runtime_error);
    EXPECT_TRUE(freed);
}

TEST_F(PanelDockTest, TheMenuButtonIsPassedOn) {
    curvy::Panel& document = window().documentPanel();
    int menus = 0;
    dock().onPanelMenu += [&](curvy::PanelDock&, curvy::Panel& p, const Point&) {
        EXPECT_EQ(&document, &p);
        ++menus;
        return newui::SyncReturn::Handled;
    };
    document.menuButton().onClick(document.menuButton());
    EXPECT_EQ(1, menus);
}

TEST_F(PanelDockTest, DraggingFarOutsideTheDockTearsThePanelOff) {
    curvy::Panel& document = window().documentPanel();
    const Point inside = titlePoint(document);
    const Point outside(inside.x - 600.0f, inside.y);
    drag(document, outside);
    EXPECT_LT(dock().dropLineY(), 0.0f);   // no drop line while it would tear off
    document.releaseTitle(outside);
    EXPECT_TRUE(layout().find("document")->floating);
    ASSERT_NE(nullptr, window().panels().floatingFrame("document"));
    EXPECT_TRUE(window().panels().floatingShowing("document"));
    EXPECT_EQ(&window().panels().floatingFrame("document")->rootView(), document.parent());
    EXPECT_FALSE(document.movable());
}

TEST_F(PanelDockTest, ADragThatStaysCloseDoesNotTearOff) {
    curvy::Panel& document = window().documentPanel();
    const Point inside = titlePoint(document);
    const Point closeBy(inside.x - 10.0f, inside.y + 5.0f);
    drag(document, closeBy);
    document.releaseTitle(closeBy);
    EXPECT_FALSE(layout().find("document")->floating);
    EXPECT_EQ(&dock(), document.parent());
}

TEST_F(PanelDockTest, ClosingTheFloatingPanelDocksItBack) {
    curvy::Panel& document = window().documentPanel();
    layout().tearOff("document", 200.0f, 200.0f);
    ASSERT_EQ(window().panels().floatingFrame("document")->rootView().childViews().size(), 1u);
    document.closeButton().onClick(document.closeButton());
    EXPECT_FALSE(layout().find("document")->floating);
    EXPECT_FALSE(layout().find("document")->userHidden);
    EXPECT_EQ(&dock(), document.parent());
    EXPECT_TRUE(document.movable());
    EXPECT_TRUE(document.isVisible());
    EXPECT_FALSE(window().panels().floatingShowing("document"));
}

TEST_F(PanelDockTest, ClosingTheFrameDocksThePanelBack) {
    curvy::Panel& document = window().documentPanel();
    layout().tearOff("document", 200.0f, 200.0f);
    window().panels().floatingFrame("document")->onClosed(*window().panels().floatingFrame("document"));
    EXPECT_FALSE(layout().find("document")->floating);
    EXPECT_EQ(&dock(), document.parent());
}

TEST_F(PanelDockTest, ATornOffPanelCanFloatAgain) {
    curvy::Panel& document = window().documentPanel();
    layout().tearOff("document", 200.0f, 200.0f);
    layout().dock("document");
    layout().tearOff("document", 300.0f, 250.0f);
    EXPECT_TRUE(window().panels().floatingShowing("document"));
    EXPECT_EQ(&window().panels().floatingFrame("document")->rootView(), document.parent());
}

TEST_F(PanelDockTest, TheFloatingFramesAreOwnedByThePanelsController) {
    layout().tearOff("document", 200.0f, 200.0f);
    ASSERT_NE(nullptr, window().panels().floatingFrame("document"));
    EXPECT_EQ(&window().panels(), window().panels().floatingFrame("document")->owner());
}

TEST_F(PanelDockTest, AFrameWhoseWindowWentIsForgottenAndThePanelCanDockOrFloatAgain) {
    curvy::Panel& document = window().documentPanel();
    layout().tearOff("document", 200.0f, 200.0f);
    ::DestroyWindow(newui::win32::toHWND(window().panels().floatingFrame("document")->frameHandle()));
    curvytest::settleRunLoop();   // the frame frees itself on the next turn of the loop
    EXPECT_EQ(nullptr, window().panels().floatingFrame("document"));
    EXPECT_EQ(nullptr, document.parent()) << "the panel belongs to the window's root view and outlives the frame";
    layout().dock("document");
    EXPECT_EQ(&dock(), document.parent());
    layout().tearOff("document", 300.0f, 250.0f);
    ASSERT_NE(nullptr, window().panels().floatingFrame("document"));
    EXPECT_TRUE(window().panels().floatingShowing("document"));
    EXPECT_EQ(&window().panels().floatingFrame("document")->rootView(), document.parent());
}

TEST_F(PanelDockTest, TheFloatingPositionIsWhereTheWindowIsOnScreen) {
    float x = 0.0f, y = 0.0f;
    EXPECT_FALSE(window().panels().floatingPosition("document", x, y)) << "not floating";
    layout().tearOff("document", 230.0f, 210.0f);
    ASSERT_TRUE(window().panels().floatingPosition("document", x, y));
    const newui::Rect rect = window().panels().floatingFrame("document")->windowRect();
    EXPECT_FLOAT_EQ(x, rect.left());
    EXPECT_FLOAT_EQ(y, rect.top());
    EXPECT_FLOAT_EQ(x, 230.0f);
    EXPECT_FLOAT_EQ(y, 210.0f);
    layout().dock("document");
    EXPECT_FALSE(window().panels().floatingPosition("document", x, y)) << "docked again";
}

TEST_F(PanelDockTest, TheFloatingPanelFillsItsFrame) {
    curvy::Panel& document = window().documentPanel();
    layout().tearOff("document", 200.0f, 200.0f);
    const newui::Size size = window().panels().floatingFrame("document")->rootView().bounds().size();
    EXPECT_NEAR(size.width, document.bounds().width(), 1.0f);
    EXPECT_NEAR(size.height, document.bounds().height(), 1.0f);
}

TEST_F(PanelDockTest, PressingAPanelMakesItTheOnlyActiveOne) {
    EXPECT_EQ("", layout().activeId());
    dock().panel("document")->onActivateRequested(*dock().panel("document"));
    EXPECT_EQ("document", layout().activeId());
    EXPECT_TRUE(dock().panel("document")->active());
    layout().setActive("");
    EXPECT_FALSE(dock().panel("document")->active());
}

TEST_F(PanelDockTest, aPanelNobodyResizedSavesNoHeightSoItsContentStaysInCharge) {
    curvy::Panel& panel = *dock().panel("document");
    ASSERT_FALSE(panel.userResized());
    panel.setCollapsed(true);   // any change captures every panel's state
    const curvy::Settings::PanelState* state = nullptr;
    for (const auto& s : settings_.panels) {
        if (s.id == "document") {
            state = &s;
        }
    }
    ASSERT_NE(nullptr, state);
    EXPECT_FLOAT_EQ(0.0f, state->bodyHeight);
}

TEST_F(PanelDockTest, ResizingAPanelIsCapturedInTheSettings) {
    curvy::Panel& panel = *dock().panel("document");
    const float start = panel.bodyHeight();   // what the panel itself asked for
    panel.pressResize(newui::Point(5.0f, 100.0f));
    panel.moveResize(newui::Point(5.0f, 150.0f), true);
    panel.releaseResize();
    const curvy::Settings::PanelState* state = nullptr;
    for (const auto& s : settings_.panels) {
        if (s.id == "document") {
            state = &s;
        }
    }
    ASSERT_NE(nullptr, state);
    EXPECT_FLOAT_EQ(start + 50.0f, state->bodyHeight);
    panel.setCollapsed(true);
    for (const auto& s : settings_.panels) {
        if (s.id == "document") {
            EXPECT_TRUE(s.collapsed);
        }
    }
}

namespace {
    class SavedPanelsTest : public curvytest::WorkspaceTest {
    public:
        SavedPanelsTest() {
            curvy::Settings::PanelState saved;
            saved.id = "document";
            saved.collapsed = true;
            saved.floating = true;
            saved.floatX = 400.0f;
            saved.floatY = 300.0f;
            saved.bodyHeight = 210.0f;
            settings_.panels.push_back(saved);
            curvy::Settings::PanelState unknown;
            unknown.id = "gone";
            settings_.panels.push_back(unknown);
        }
    };
}

TEST_F(SavedPanelsTest, TheSavedStateIsAppliedAtStartup) {
    const curvy::PanelInfo* info = window().panelLayout().find("document");
    ASSERT_NE(nullptr, info);
    EXPECT_TRUE(info->floating);
    EXPECT_FLOAT_EQ(400.0f, info->floatX);
    curvy::Panel& panel = window().documentPanel();
    EXPECT_FALSE(panel.collapsed());   // a floating panel cannot stay collapsed
    EXPECT_FLOAT_EQ(210.0f, panel.bodyHeight());
    EXPECT_TRUE(window().panels().floatingShowing("document"));
}

TEST_F(PanelDockTest, DraggingAFloatingWindowOverTheDockOutlinesItAndDropsThePanelBack) {
    curvy::Panel& sample = addSample();
    layout().tearOff("document", 300.0f, 300.0f);
    ASSERT_TRUE(layout().find("document")->floating);
    const Point over = dock().localToScreen(Point(50.0f, dock().bounds().height() - 5.0f));
    const Point away = dock().localToScreen(Point(-400.0f, 50.0f));

    window().panels().hoverFloating("document", over);
    EXPECT_TRUE(dock().dropTargetShowing());
    EXPECT_GE(dock().dropLineY(), 0.0f);
    window().panels().hoverFloating("document", away);
    EXPECT_FALSE(dock().dropTargetShowing());

    window().panels().dropFloating("document", away);
    EXPECT_TRUE(layout().find("document")->floating);   // let go elsewhere: it stays a window

    window().panels().hoverFloating("document", over);
    window().panels().dropFloating("document", over);
    EXPECT_FALSE(layout().find("document")->floating);
    EXPECT_FALSE(dock().dropTargetShowing());
    EXPECT_EQ(&dock(), window().documentPanel().parent());
    EXPECT_EQ("document", layout().docked(DockSide::Right).back());   // below the sample panel
    (void)sample;
}

TEST_F(PanelDockTest, DroppingAboveThePanelsPutsTheFloatingPanelFirst) {
    addSample();
    layout().tearOff("document", 300.0f, 300.0f);
    const Point top = dock().localToScreen(Point(50.0f, 2.0f));
    window().panels().dropFloating("document", top);
    EXPECT_EQ("document", layout().docked(DockSide::Right).front());
}

TEST_F(PanelDockTest, TheWheelScrollsWhenThePanelsAreTallerThanTheDock) {
    curvy::Panel& document = window().documentPanel();
    document.restoreBodyHeight(dock().bounds().height() + 300.0f);   // a height the user chose: the panel's own preferred height would otherwise replace it
    dock().sync();
    EXPECT_GT(dock().contentHeight(), dock().bounds().height());
    const float top = document.bounds().top();
    EXPECT_TRUE(dock().scrollBy(-1.0f));   // wheel towards the user: content moves up
    EXPECT_FLOAT_EQ(curvy::PanelDock::kWheelStep, dock().scrollOffset());
    EXPECT_FLOAT_EQ(top - curvy::PanelDock::kWheelStep, document.bounds().top());
    EXPECT_TRUE(dock().positionHintShowing());
    dock().scrollBy(-1000.0f);
    EXPECT_FLOAT_EQ(dock().contentHeight() - dock().bounds().height(), dock().scrollOffset());   // stops at the end
    dock().scrollBy(1000.0f);
    EXPECT_FLOAT_EQ(0.0f, dock().scrollOffset());
}

TEST_F(PanelDockTest, WhenEverythingFitsTheWheelDoesNothing) {
    EXPECT_FALSE(dock().scrollBy(-1.0f));
    EXPECT_FLOAT_EQ(0.0f, dock().scrollOffset());
    EXPECT_FALSE(dock().positionHintShowing());
}

TEST_F(PanelDockTest, ShrinkingThePanelsBringsTheScrollBack) {
    curvy::Panel& document = window().documentPanel();
    document.setBodyHeight(dock().bounds().height() + 300.0f);
    dock().sync();
    dock().scrollBy(-1000.0f);
    document.setBodyHeight(40.0f);
    dock().sync();
    EXPECT_FLOAT_EQ(0.0f, dock().scrollOffset());
}

TEST_F(PanelDockTest, AShownPanelIsScrolledIntoViewAndNoFarther) {
    curvy::Panel& document = window().documentPanel();
    document.restoreBodyHeight(dock().bounds().height() + 300.0f);
    curvy::Panel& sample = addSample();
    sample.restoreBodyHeight(100.0f);
    dock().sync();
    ASSERT_GT(sample.bounds().top(), dock().bounds().height());
    window().showDockPanel(&sample);
    EXPECT_NEAR(sample.bounds().bottom() + curvy::PanelDock::kSpacing, dock().bounds().height(), 0.01f);
    const float there = dock().scrollOffset();
    window().showDockPanel(&sample);
    EXPECT_FLOAT_EQ(there, dock().scrollOffset()) << "in view already";
    window().showDockPanel(&document);
    EXPECT_NEAR(document.bounds().top(), curvy::PanelDock::kSpacing, 0.01f) << "taller than the dock: from its title";
}

TEST_F(PanelDockTest, ThePanelsCommandScrollsToThePanelItShows) {
    window().documentPanel().restoreBodyHeight(dock().bounds().height() + 300.0f);
    dock().sync();
    window().panels().setDockCollapsed(DockSide::Right, true);
    window().runCommand("panels.outline");
    const curvy::Panel* outline = dock().panel("outline");
    EXPECT_FALSE(window().panels().dockCollapsed(DockSide::Right));
    EXPECT_GE(outline->bounds().top(), 0.0f);
    EXPECT_LE(outline->bounds().bottom(), dock().bounds().height());
    const float there = dock().scrollOffset();
    EXPECT_GT(there, 0.0f);
    window().runCommand("panels.outline");
    EXPECT_LE(dock().scrollOffset(), there);
    layout().tearOff("document", 300.0f, 300.0f);
    dock().scrollToPanel("document");
    dock().scrollToPanel("nothing");
    EXPECT_FLOAT_EQ(0.0f, dock().scrollOffset());
}

TEST_F(PanelDockTest, TheTimelinesFullViewPutsTheScrollBack) {
    window().newDocument("Full view", 100.0f, 100.0f);
    window().documentPanel().restoreBodyHeight(dock().bounds().height() + 300.0f);
    dock().sync();
    dock().scrollBy(-2.0f);
    const float before = dock().scrollOffset();
    window().timeline().setFullView(true);
    ASSERT_TRUE(window().timeline().isFullView());
    EXPECT_GT(dock().scrollOffset(), before) << "the Preview panel is brought into view";
    window().timeline().setFullView(false);
    EXPECT_FLOAT_EQ(before, dock().scrollOffset());
}
