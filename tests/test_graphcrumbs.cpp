#include "testowner.h"

#include "curvy/ui/graph/graphcrumbs.h"

#include <newui/layout.h>

#include <gtest/gtest.h>

#include <memory>

namespace {

    // A row like graphView.newui's: a horizontal FlexLayout holding the current level's label, between two siblings.
    struct LoadedRow {
        newui::SubView* host = nullptr;
        newui::SubView* row = nullptr;
        newui::Label* current = nullptr;
    };

    LoadedRow makeRow(TestOwner& owner) {
        LoadedRow made;
        made.host = owner.make<newui::SubView>();
        made.host->addChild(new newui::SubView());
        made.row = new newui::SubView();
        made.row->setName("graphCrumbs");
        made.host->addChild(made.row);
        made.host->addChild(new newui::SubView());
        auto layout = std::make_unique<newui::FlexLayout>(newui::Orientation::Horizontal);
        layout->setSpacing(7.0f);
        made.row->setLayout(std::move(layout));
        made.row->setDesiredSize(newui::Size(300.0f, 20.0f));
        made.current = new newui::Label();
        made.current->setName("graphCrumb");
        made.row->addChild(made.current);
        return made;
    }

}

TEST(GraphCrumbs, takesThePlaceOfTheLoadedRowAmongItsSiblings) {
    TestOwner owner;
    const LoadedRow loaded = makeRow(owner);

    auto* crumbs = new curvy::GraphCrumbs();
    ASSERT_TRUE(crumbs->takePlaceOf(*loaded.row));
    ASSERT_EQ(loaded.host->childViews().size(), 3u);
    EXPECT_EQ(loaded.host->childViews()[1], crumbs);
    EXPECT_EQ(crumbs->name(), "graphCrumbs");
    EXPECT_EQ(crumbs->current(), loaded.current);
    EXPECT_EQ(loaded.current->parent(), crumbs);
    EXPECT_FLOAT_EQ(crumbs->desiredSize().width, 300.0f);
    auto* copied = dynamic_cast<const newui::FlexLayout*>(crumbs->layout());
    ASSERT_NE(copied, nullptr);
    EXPECT_FLOAT_EQ(copied->spacing(), 7.0f);
}

TEST(GraphCrumbs, aRowWithoutTheCurrentLabelIsLeftAlone) {
    TestOwner owner;
    auto* host = owner.make<newui::SubView>();
    auto* empty = new newui::SubView();
    host->addChild(empty);
    auto* crumbs = new curvy::GraphCrumbs();
    EXPECT_FALSE(crumbs->takePlaceOf(*empty));
    EXPECT_EQ(host->childViews().size(), 1u);
    EXPECT_EQ(host->childViews()[0], empty);
    crumbs->free();
}

TEST(GraphCrumbs, aClickedLinkRaisesItsLevelAndTheLinksGoBeforeTheCurrentLevel) {
    TestOwner owner;
    const LoadedRow loaded = makeRow(owner);
    auto* crumbs = new curvy::GraphCrumbs();
    ASSERT_TRUE(crumbs->takePlaceOf(*loaded.row));
    crumbs->show({"root", "Layer1", "Group1"});
    ASSERT_EQ(crumbs->linkCount(), 2u);
    EXPECT_EQ(crumbs->childViews().back(), loaded.current);
    EXPECT_EQ(loaded.current->text(), "Group1");

    std::size_t asked = 99;
    const newui::ScopedConnection navigate = crumbs->onNavigate.add([&asked](curvy::GraphCrumbs&, std::size_t level) {
        asked = level;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    crumbs->link(1)->onLinkClicked(*crumbs->link(1));
    EXPECT_EQ(asked, 1u);
}
