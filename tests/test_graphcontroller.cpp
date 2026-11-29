#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    class GraphControllerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Graph", 612.0f, 792.0f);
            circle_ = window().document().addGraphNode("circle", "circle");
            frame_.rootView().updateLayout();
        }

        curvy::GraphController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::GraphController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no GraphController");
        }

        // A key as the graph view hands it to the window.
        bool key(std::uint32_t vk, std::uint32_t mask = newui::kmUndefined) {
            return window().graph().onKeyFilter.call(false, mask, vk);
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        curvy::NodeRef circle_;
    };

}

TEST_F(GraphControllerTest, hidingTheGraphHandsTheKeyboardBackAndSaysSo) {
    int released = 0;
    controller().onFocusReleased += [&released](curvy::GraphController&) {
        ++released;
        return newui::SyncReturn::Handled;
    };
    controller().show(true);
    EXPECT_TRUE(controller().shown());
    EXPECT_EQ(released, 0);
    controller().show(false);
    EXPECT_FALSE(controller().shown());
    EXPECT_EQ(released, 1);
    EXPECT_EQ(said(), "Canvas");
}

TEST_F(GraphControllerTest, aNodeCommandTellsWhoShowsTheNodeAndAnotherCommandIsNotIts) {
    int done = 0;
    controller().onGraphCommandDone += [&done](curvy::GraphController&) {
        ++done;
        return newui::SyncReturn::Handled;
    };
    EXPECT_FALSE(controller().run("view.fitPage"));
    controller().show(true);
    window().graph().select(circle_);
    EXPECT_TRUE(controller().run("graph.bypass"));
    EXPECT_TRUE(window().document().node(circle_).bypassed());
    EXPECT_EQ(done, 1);
    EXPECT_TRUE(controller().run("graph.rename"));
    EXPECT_EQ(done, 1) << "renaming edits nothing yet";
}

TEST_F(GraphControllerTest, theNodeRingsLettersRunOnTheSelectedNode) {
    controller().show(true);
    window().graph().select(circle_);
    EXPECT_TRUE(key(newui::vkLetterB));
    EXPECT_TRUE(window().document().node(circle_).bypassed());
    EXPECT_FALSE(key(newui::vkLetterB, newui::kmShift));
    EXPECT_FALSE(key(newui::vkLetterB, newui::kmCtrl));
    EXPECT_TRUE(window().document().node(circle_).bypassed());
}

TEST_F(GraphControllerTest, anOpenRingTakesTheKeyBeforeTheNodeLetters) {
    controller().show(true);
    window().graph().select(circle_);
    window().openRing(false);
    ASSERT_TRUE(window().menu().isOpen());
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_FALSE(window().menu().isOpen());
    EXPECT_EQ(said(), "Ring closed");
}

TEST_F(GraphControllerTest, spaceAndARightPressAreAskedFor) {
    std::vector<std::uint32_t> spaces;
    int rings = 0;
    controller().onSpacePressed += [&spaces](curvy::GraphController&, std::uint32_t mask) {
        spaces.push_back(mask);
        return newui::SyncReturn::Handled;
    };
    controller().onRingRequested += [&rings](curvy::GraphController&, const newui::Point&) {
        ++rings;
        return newui::SyncReturn::Handled;
    };
    controller().show(true);
    window().graph().select(circle_);
    EXPECT_TRUE(key(newui::vkSpaceBar));
    EXPECT_EQ(spaces.size(), 1u);
    window().graph().onMouseDown(window().graph(), newui::Point(20.0f, 20.0f), newui::mbmRightButton, 0);
    EXPECT_EQ(rings, 1);
}
