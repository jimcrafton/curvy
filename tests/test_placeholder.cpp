#include "testowner.h"

#include "curvy/ui/widgets/placeholder.h"

#include <newui/layout.h>
#include <newui/viewstyle.h>

#include <gtest/gtest.h>

#include <memory>

TEST(Placeholder, aViewTakesTheLoadedViewsPlaceNameSettingsAndChildren) {
    TestOwner owner;
    auto* host = owner.make<newui::SubView>();
    host->addChild(new newui::SubView());
    auto* loaded = new newui::SubView();
    host->addChild(loaded);
    host->addChild(new newui::SubView());
    loaded->setName("pageLoaded");
    loaded->setVisible(false);
    loaded->setBounds(newui::Rect(0.0f, 0.0f, 538.0f, 570.0f));
    loaded->style().setBackgroundRole("ControlBackground");
    auto layout = std::make_unique<newui::FlexLayout>(newui::Orientation::Vertical);
    layout->setSpacing(6.0f);
    layout->setPadding(14.0f);
    loaded->setLayout(std::move(layout));
    loaded->setLayoutParams(std::make_unique<newui::FlexLayoutParams>(1.0f));
    auto* first = new newui::SubView();
    auto* second = new newui::SubView();
    loaded->addChild(first);
    loaded->addChild(second);

    auto* replacement = new newui::SubView();
    ASSERT_TRUE(curvy::takePlaceOf(*loaded, *replacement));

    ASSERT_EQ(host->childViews().size(), 3u);
    EXPECT_EQ(host->childViews()[1], replacement);
    EXPECT_EQ(replacement->name(), "pageLoaded");
    EXPECT_FALSE(replacement->isVisible());
    EXPECT_FLOAT_EQ(replacement->bounds().height(), 570.0f);
    EXPECT_EQ(replacement->style().backgroundRole(), "ControlBackground");
    auto* copiedLayout = dynamic_cast<const newui::FlexLayout*>(replacement->layout());
    ASSERT_NE(copiedLayout, nullptr);
    EXPECT_EQ(copiedLayout->orientation(), newui::Orientation::Vertical);
    EXPECT_FLOAT_EQ(copiedLayout->spacing(), 6.0f);
    EXPECT_FLOAT_EQ(copiedLayout->padding(), 14.0f);
    auto* params = dynamic_cast<const newui::FlexLayoutParams*>(replacement->layoutParams());
    ASSERT_NE(params, nullptr);
    EXPECT_FLOAT_EQ(params->weight(), 1.0f);
    ASSERT_EQ(replacement->childViews().size(), 2u);
    EXPECT_EQ(replacement->childViews()[0], first);
    EXPECT_EQ(replacement->childViews()[1], second);
}

TEST(Placeholder, aViewWithoutAParentIsLeftAlone) {
    TestOwner owner;
    auto* loaded = owner.make<newui::SubView>();
    loaded->addChild(new newui::SubView());
    auto* replacement = owner.make<newui::SubView>();
    EXPECT_FALSE(curvy::takePlaceOf(*loaded, *replacement));
    EXPECT_EQ(loaded->childViews().size(), 1u);
    EXPECT_TRUE(replacement->childViews().empty());
}
