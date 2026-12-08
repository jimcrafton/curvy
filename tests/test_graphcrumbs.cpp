#include "testowner.h"

#include "curvy/ui/graph/graphcrumbs.h"

#include <gtest/gtest.h>

#include <memory>

// The crumbs go with their controller, before the views they fill: they must leave none of their handlers on them.
TEST(GraphCrumbs, crumbsThatGoTakeTheirHandlersOffTheLinksTheyLeaveBehind) {
    TestOwner owner;
    auto* container = owner.make<newui::SubView>();
    auto* current = new newui::Label();
    container->addChild(current);
    auto crumbs = std::make_unique<curvy::GraphCrumbs>(*container, *current);
    crumbs->show({"root", "Layer1", "Group1"});
    newui::Label* link = crumbs->link(0);
    ASSERT_NE(link, nullptr);
    ASSERT_FALSE(link->onLinkClicked.empty());

    crumbs.reset();

    EXPECT_TRUE(link->onLinkClicked.empty());
}
