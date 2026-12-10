#include "testsupport.h"

#include "curvy/ui/tools/tooloptionspanel.h"

#include <gtest/gtest.h>

namespace {

    bool holds(const newui::View& ancestor, const newui::View* view) {
        for (; view != nullptr; view = view->parent()) {
            if (view == &ancestor) {
                return true;
            }
        }
        return false;
    }

    class ToolOptionsPanelTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Options", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        void openDock() {
            window().panels().setDockCollapsed(curvy::DockSide::Right, false);
            frame_.rootView().updateLayout();
        }

        void closeDock() {
            window().panels().setDockCollapsed(curvy::DockSide::Right, true);
            frame_.rootView().updateLayout();
        }

        std::string toolWithoutOptions() {
            for (const std::string& id : window().tools().ids()) {
                if (window().tools().find(id)->options().empty()) {
                    return id;
                }
            }
            return {};
        }

        std::string toolWithOptions(const std::string& not_) {
            for (const std::string& id : window().tools().ids()) {
                if (id != not_ && !window().tools().find(id)->options().empty()) {
                    return id;
                }
            }
            return {};
        }
    };

}

TEST_F(ToolOptionsPanelTest, withTheDockClosedAToolsOptionsOpenInTheFloatingCard) {
    closeDock();
    EXPECT_FALSE(window().optionsInPanel());
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    EXPECT_TRUE(window().optionsCard().isOpen());
    EXPECT_EQ(0u, window().toolOptionsPanel().rowCount());
}

TEST_F(ToolOptionsPanelTest, withTheDockOpenTheOptionsGoToThePanelAndNotTheCard) {
    openDock();
    EXPECT_TRUE(window().optionsInPanel());
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    EXPECT_FALSE(window().optionsCard().isOpen());
    EXPECT_EQ("select", window().toolOptionsPanel().toolId());
    EXPECT_EQ(window().tools().find("select")->options().size(), window().toolOptionsPanel().rowCount());
}

TEST_F(ToolOptionsPanelTest, aRowInThePanelSetsTheToolsOption) {
    openDock();
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    curvy::ToolOptionsPanel& panel = window().toolOptionsPanel();
    ASSERT_GE(panel.rowCount(), 1u);
    const std::vector<curvy::ToolOption> options = window().tools().find("select")->options();
    const double before = options[0].get();
    const double other = before >= 0.5 ? 0.0 : 1.0;
    panel.apply(0, options[0].kind == curvy::ToolOption::Kind::Choice ? (before == 0.0 ? 1.0 : 0.0) : other);
    EXPECT_NE(before, window().tools().find("select")->options()[0].get());
    EXPECT_NE(panel.controlOf(0), nullptr);
}

TEST_F(ToolOptionsPanelTest, changingTheToolChangesThePanelsRows) {
    openDock();
    ASSERT_TRUE(window().tools().setCurrent("select"));
    const std::size_t selectRows = window().toolOptionsPanel().rowCount();
    EXPECT_EQ("select", window().toolOptionsPanel().toolId());
    const std::string other = toolWithOptions("select");
    ASSERT_NE("", other);
    ASSERT_TRUE(window().tools().setCurrent(other));
    EXPECT_EQ(other, window().toolOptionsPanel().toolId());
    EXPECT_EQ(window().tools().find(other)->options().size(), window().toolOptionsPanel().rowCount());
    (void)selectRows;
}

TEST_F(ToolOptionsPanelTest, aToolWithoutOptionsLeavesAnEmptyPanel) {
    openDock();
    const std::string bare = toolWithoutOptions();
    if (bare.empty()) {
        GTEST_SKIP() << "every tool has options";
    }
    ASSERT_TRUE(window().tools().setCurrent("select"));
    ASSERT_GT(window().toolOptionsPanel().rowCount(), 0u);
    ASSERT_TRUE(window().tools().setCurrent(bare));
    EXPECT_EQ(0u, window().toolOptionsPanel().rowCount());
    EXPECT_EQ("", window().toolOptionsPanel().toolId());
    EXPECT_FALSE(window().optionsCard().isOpen());
    EXPECT_FALSE(window().showToolOptions(bare, newui::Point(10.0f, 10.0f)));
}

TEST_F(ToolOptionsPanelTest, openingTheDockShowsTheCurrentToolsOptionsAndHidingThePanelBringsTheCardBack) {
    closeDock();
    ASSERT_TRUE(window().tools().setCurrent("select"));
    EXPECT_EQ(0u, window().toolOptionsPanel().rowCount());
    openDock();
    EXPECT_GT(window().toolOptionsPanel().rowCount(), 0u);
    window().panelLayout().setUserHidden("toolOptions", true);
    EXPECT_FALSE(window().optionsInPanel());
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    EXPECT_TRUE(window().optionsCard().isOpen());
}

TEST_F(ToolOptionsPanelTest, theRowsAreTheFormsOwnViewsInTheCardAndInThePanel) {
    const std::size_t rows = window().tools().find("select")->options().size();
    ASSERT_GE(rows, 1u);
    closeDock();
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    auto* cardForm = dynamic_cast<curvy::ToolOptionsForm*>(window().optionsCard().findView("toolOptionsForm"));
    ASSERT_NE(cardForm, nullptr);
    EXPECT_EQ(cardForm->childViews().size(), rows);
    EXPECT_TRUE(holds(*cardForm, window().optionsCard().controlOf(0)));
    EXPECT_GT(cardForm->bounds().height(), 0.0f);
    window().optionsCard().close();
    EXPECT_TRUE(cardForm->childViews().empty());

    openDock();
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    auto* panelForm = dynamic_cast<curvy::ToolOptionsForm*>(window().toolOptionsPanel().findView("toolOptionsForm"));
    ASSERT_NE(panelForm, nullptr);
    EXPECT_NE(panelForm, cardForm);
    EXPECT_EQ(panelForm->childViews().size(), rows);
    EXPECT_TRUE(holds(*panelForm, window().toolOptionsPanel().controlOf(0)));
}
