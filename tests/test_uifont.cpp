#include "curvy/ui/timeline/timelineruler.h"
#include "curvy/ui/workspace/uifont.h"
#include "testowner.h"

#include <newui/controls.h>

#include <gtest/gtest.h>

using newui::ControlSize;
using newui::FontManager;

namespace {

    // Puts the text size back whatever the test does.
    class UiScaleGuard {
    public:
        ~UiScaleGuard() { FontManager::setUiScale(1.0f); }
    };

}

TEST(UiFont, ASizeIsPixelsAtRegularAndFollowsTheControlSizeAndTheTextSize) {
    UiScaleGuard guard;
    EXPECT_FLOAT_EQ(curvy::uiFont().size(), FontManager::uiFontSize(ControlSize::Regular));
    EXPECT_FLOAT_EQ(curvy::uiFont(12.0f, ControlSize::Mini).size(), FontManager::uiFontSize(ControlSize::Mini));
    EXPECT_TRUE(curvy::uiFont(12.0f, ControlSize::Regular, true).bold());

    const float overlay = curvy::uiFont(11.0f).size();
    FontManager::setUiScale(1.5f);
    EXPECT_GT(curvy::uiFont(11.0f).size(), overlay) << "the canvas overlays grow with the text size";
}

TEST(UiFont, AListRowPaintsAtTheSizeOfTheListItBelongsTo) {
    TestOwner owner;
    auto* panel = owner.make<newui::SubView>();
    panel->setControlSize(ControlSize::Small);
    auto* list = new newui::ListView();
    panel->addChild(list);
    EXPECT_EQ(curvy::controlSizeOf(list->controller()), ControlSize::Small);
    list->setControlSize(ControlSize::Mini);
    EXPECT_EQ(curvy::controlSizeOf(list->controller()), ControlSize::Mini);
    EXPECT_FLOAT_EQ(curvy::controlRowHeight(ControlSize::Mini), FontManager::uiFont(ControlSize::Mini).controlHeight(ControlSize::Mini));
    EXPECT_LT(curvy::controlRowHeight(ControlSize::Small), curvy::controlRowHeight(ControlSize::Regular));
}

TEST(UiFont, TheTimelineRulerNumbersAreMini) {
    TestOwner owner;
    auto* ruler = owner.make<curvy::TimelineRuler>();
    EXPECT_EQ(ruler->effectiveControlSize(), ControlSize::Mini);
    EXPECT_FLOAT_EQ(curvy::uiFont(*ruler).size(), FontManager::uiFontSize(ControlSize::Mini));
}
