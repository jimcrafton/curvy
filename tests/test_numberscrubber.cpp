#include "curvy/ui/widgets/numberscrubber.h"

#include "testowner.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/subview.h>

#include <gtest/gtest.h>

#include <vector>

using curvy::NumberScrubber;

namespace {

    newui::Point at(float x) { return newui::Point(x, 5.0f); }

}

TEST(NumberScrubber, theViewItIsAttachedToOwnsItAndADragOnTheViewScrubs) {
    TestOwner owner;
    auto* caption = owner.make<newui::SubView>();
    NumberScrubber* scrubber = NumberScrubber::attach(*caption, 1.0, 0.0, 100.0);
    ASSERT_NE(scrubber, nullptr);
    EXPECT_EQ(scrubber->owner(), caption);

    std::vector<double> seen;
    bool ended = false;
    scrubber->onBegin += [](NumberScrubber&, double& value) {
        value = 10.0;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    };
    scrubber->onChange += [&seen](NumberScrubber&, double value) {
        seen.push_back(value);
        return newui::SyncReturn::Handled;
    };
    scrubber->onEnd += [&ended](NumberScrubber&, bool changed) {
        ended = changed;
        return newui::SyncReturn::Handled;
    };

    caption->onMouseDown(*caption, at(20.0f), newui::mbmLeftButton, 0);
    caption->onMouseMove(*caption, at(25.0f), newui::mbmLeftButton, 0);
    caption->onMouseMove(*caption, at(35.0f), newui::mbmLeftButton, newui::kmShift);
    caption->onMouseUp(*caption, at(35.0f), newui::mbmLeftButton, 0);

    EXPECT_EQ((std::vector<double>{15.0, 16.0}), seen) << "a plain pixel is one unit, a Shift pixel a tenth";
    EXPECT_TRUE(ended);
}

TEST(NumberScrubber, freeingTheViewFreesTheScrubber) {
    TestOwner owner;
    auto* caption = owner.make<newui::SubView>();
    NumberScrubber* scrubber = NumberScrubber::attach(*caption, 1.0, 0.0, 100.0);
    bool freed = false;
    scrubber->onFreeing() += [&freed](newui::Component&) {
        freed = true;
        return newui::SyncReturn::Ignored;
    };
    caption->free();
    EXPECT_TRUE(freed);
}

TEST(NumberScrubber, aMoveWithoutAStartedDragIsLeftToTheView) {
    TestOwner owner;
    auto* caption = owner.make<newui::SubView>();
    NumberScrubber* scrubber = NumberScrubber::attach(*caption, 1.0, 0.0, 100.0);
    int changes = 0;
    scrubber->onChange += [&changes](NumberScrubber&, double) {
        ++changes;
        return newui::SyncReturn::Handled;
    };
    caption->onMouseDown(*caption, at(20.0f), newui::mbmLeftButton, 0);   // nobody answers onBegin: no drag
    caption->onMouseMove(*caption, at(40.0f), newui::mbmLeftButton, 0);
    EXPECT_EQ(0, changes);
    EXPECT_FALSE(scrubber->active());
}
