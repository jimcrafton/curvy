#include "testsupport.h"

#include <newui/controls.h>
#include <newui/dragndrop.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/subview.h>

namespace {

    class PenDirectTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            probe_ = new newui::SubView();
            probe_->setVisible(true);
            frame_.rootView().addChild(probe_);
            probe_->setBounds(newui::Rect(0.0f, 0.0f, 200.0f, 200.0f));
            probe_->onMouseDown += [this](newui::View&, const newui::Point&, std::uint32_t, std::uint32_t) {
                ++downs_;
                return newui::SyncReturn::Handled;
            };
            probe_->onMouseUp += [this](newui::View&, const newui::Point&, std::uint32_t, std::uint32_t) {
                ++ups_;
                return newui::SyncReturn::Handled;
            };
            probe_->onMouseDblClick += [this](newui::View&, const newui::Point&, std::uint32_t, std::uint32_t) {
                ++doubles_;
                return newui::SyncReturn::Handled;
            };
        }

        bool pen(UINT message, float x, float y, double seconds) {
            newui::PenState state;
            state.inRange = true;
            state.inContact = message != WM_POINTERUP;
            state.position = newui::Point(x, y);
            state.timeSeconds = seconds;
            return frame_.rootView().penMessage(message, state);
        }

        void tap(float x, float y, double seconds) {
            EXPECT_TRUE(pen(WM_POINTERDOWN, x, y, seconds));
            EXPECT_TRUE(pen(WM_POINTERUP, x, y, seconds + 0.05));
        }

        newui::SubView* probe_ = nullptr;
        int downs_ = 0;
        int ups_ = 0;
        int doubles_ = 0;
    };

}

TEST_F(PenDirectTest, anyViewHearsThePenPressAtOnce) {
    ASSERT_TRUE(pen(WM_POINTERDOWN, 50.0f, 50.0f, 10.0));
    EXPECT_EQ(1, downs_);
    EXPECT_TRUE(pen(WM_POINTERUP, 50.0f, 50.0f, 10.1));
    EXPECT_EQ(1, ups_);
}

TEST_F(PenDirectTest, aSecondTapInPlaceIsADoubleClickAndAThirdIsAPressAgain) {
    tap(50.0f, 50.0f, 10.0);
    tap(55.0f, 47.0f, 10.2);
    EXPECT_EQ(1, downs_);
    EXPECT_EQ(1, doubles_);
    EXPECT_EQ(2, ups_);
    tap(55.0f, 47.0f, 10.4);
    EXPECT_EQ(2, downs_);
    EXPECT_EQ(1, doubles_);
}

TEST_F(PenDirectTest, tapsFarApartInTimeOrPlaceAreNotADoubleClick) {
    tap(50.0f, 50.0f, 10.0);
    tap(50.0f, 50.0f, 20.0);
    tap(150.0f, 150.0f, 20.2);
    EXPECT_EQ(3, downs_);
    EXPECT_EQ(0, doubles_);
}

TEST_F(PenDirectTest, aDragIsNotTheFirstHalfOfADoubleClick) {
    ASSERT_TRUE(pen(WM_POINTERDOWN, 50.0f, 50.0f, 10.0));
    EXPECT_TRUE(pen(WM_POINTERUPDATE, 150.0f, 50.0f, 10.05));
    EXPECT_TRUE(pen(WM_POINTERUPDATE, 50.0f, 50.0f, 10.1));
    EXPECT_TRUE(pen(WM_POINTERUP, 50.0f, 50.0f, 10.15));
    tap(50.0f, 50.0f, 10.3);
    EXPECT_EQ(2, downs_);
    EXPECT_EQ(0, doubles_);
}

TEST_F(PenDirectTest, aPressAfterALostLiftStartsANewContact) {
    ASSERT_TRUE(pen(WM_POINTERDOWN, 50.0f, 50.0f, 10.0));
    EXPECT_TRUE(pen(WM_POINTERDOWN, 150.0f, 150.0f, 20.0));
    EXPECT_EQ(2, downs_);
}

TEST_F(PenDirectTest, aViewWithADragSourceStaysWithWindows) {
    auto source = std::make_unique<newui::DropSource>();
    source->onProvideText += [](newui::DropSource&, std::u16string&) { return newui::SyncReturn::Handled; };
    probe_->setDragSource(std::move(source));
    EXPECT_FALSE(pen(WM_POINTERDOWN, 50.0f, 50.0f, 10.0));
    EXPECT_EQ(0, downs_);
}

TEST_F(PenDirectTest, aSliderThumbFollowsTheFirstSmallPenMove) {
    auto* slider = new newui::Slider();
    slider->setVisible(true);
    frame_.rootView().addChild(slider);
    slider->setBounds(newui::Rect(0.0f, 0.0f, 200.0f, 24.0f));
    slider->setRange(0.0f, 100.0f);
    slider->setValue(50.0f);
    ASSERT_TRUE(pen(WM_POINTERDOWN, 100.0f, 12.0f, 10.0));
    const float pressed = slider->value();
    EXPECT_TRUE(pen(WM_POINTERUPDATE, 106.0f, 12.0f, 10.02));
    EXPECT_GT(slider->value(), pressed);
    EXPECT_TRUE(pen(WM_POINTERUP, 106.0f, 12.0f, 10.05));
}
