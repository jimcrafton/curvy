#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <stdexcept>
#include <vector>

namespace {

    class CanvasInputControllerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            settings_.selectTwoButton = false;   // else the Select tool keeps a right press for its marquee
            window().newDocument("Input", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        curvy::CanvasInputController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::CanvasInputController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no CanvasInputController");
        }

        void recordRingRequests() {
            controller().onRingRequested += [this](curvy::CanvasInputController&, bool byPress) {
                requests_.push_back(byPress);
                return newui::SyncReturn::Handled;
            };
        }

        // A key as the canvas hands it to the window.
        bool key(std::uint32_t vk, std::uint32_t mask = newui::kmUndefined) {
            return window().canvas().onKeyFilter(mask, vk);
        }

        newui::Point middle() {
            const newui::Rect client = window().canvas().getClientBounds();
            return newui::Point(client.width() * 0.5f, client.height() * 0.5f);
        }

        std::vector<bool> requests_;
    };

}

TEST_F(CanvasInputControllerTest, aTapOfSpaceAsksForTheRings) {
    recordRingRequests();
    controller().holdSpace(newui::kmUndefined);
    controller().keyUp(newui::vkSpaceBar);
    EXPECT_EQ(requests_, std::vector<bool>({false}));
}

TEST_F(CanvasInputControllerTest, spaceUsedOrHeldWithCtrlAsksForNothing) {
    recordRingRequests();
    controller().holdSpace(newui::kmUndefined);
    controller().useSpace();
    controller().keyUp(newui::vkSpaceBar);
    controller().holdSpace(newui::kmCtrl);
    controller().keyUp(newui::vkSpaceBar);
    EXPECT_TRUE(requests_.empty());
}

TEST_F(CanvasInputControllerTest, aRightPressAsksForTheRingsByPressWhereThePointerIs) {
    recordRingRequests();
    EXPECT_FALSE(controller().pointer().has_value());
    const newui::Point at = middle();
    EXPECT_TRUE(controller().pressed(newui::PenState(), at, newui::mbmRightButton, 0));
    EXPECT_EQ(requests_, std::vector<bool>({true}));
    ASSERT_TRUE(controller().pointer().has_value());
    EXPECT_EQ(controller().pointer()->x, at.x);
    EXPECT_EQ(controller().pointer()->y, at.y);
    EXPECT_TRUE(window().menu().isOpen());
}

TEST_F(CanvasInputControllerTest, theCanvasPressFilterIsTheControllers) {
    recordRingRequests();
    EXPECT_TRUE(window().canvas().onPressFilter.call(false, middle(), newui::mbmRightButton, 0));
    EXPECT_EQ(requests_.size(), 1u);
}

TEST_F(CanvasInputControllerTest, anOpenRingTakesEscapeBeforeTheOptionsCard) {
    ASSERT_TRUE(controller().showToolOptions("pencil", newui::Point(8.0f, 8.0f)));
    window().openRing(false);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_FALSE(window().menu().isOpen());
    EXPECT_TRUE(controller().optionsCard().isOpen());
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_FALSE(controller().optionsCard().isOpen());
}

TEST_F(CanvasInputControllerTest, tabShowsTheGraphWhenNothingCyclesAndShiftTabDoesNot) {
    EXPECT_FALSE(key(newui::vkTab, newui::kmShift));
    EXPECT_FALSE(window().graphShown());
    EXPECT_TRUE(key(newui::vkTab));
    EXPECT_TRUE(window().graphShown());
}

TEST_F(CanvasInputControllerTest, keysWithCtrlOrAltPassExceptCtrlSpace) {
    EXPECT_FALSE(key(newui::vkEscape, newui::kmCtrl));
    EXPECT_FALSE(key(newui::vkTab, newui::kmAlt));
    EXPECT_TRUE(key(newui::vkSpaceBar, newui::kmCtrl));
}

TEST_F(CanvasInputControllerTest, theTraceToolsAreToldApart) {
    EXPECT_FALSE(controller().traceToolCurrent());
    window().runCommand("tool.traceRect");
    EXPECT_TRUE(controller().traceToolCurrent());
    EXPECT_TRUE(window().canvas().traceSheetActive.call(false));
    window().runCommand("tool.select");
    EXPECT_FALSE(controller().traceToolCurrent());
}
