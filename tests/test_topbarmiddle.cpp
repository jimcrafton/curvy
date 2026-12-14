#include "curvy/document/selectionmodel.h"
#include "curvy/ui/graph/graphcrumbs.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/pathandsearch.h"
#include "curvy/ui/workspace/recentdocumentsview.h"
#include "curvy/ui/workspace/topbarmiddle.h"
#include "curvy/ui/workspace/topbarmiddlecontroller.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/controls.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::Settings;

namespace {

    // The workspace with a document holding layer Sky > group Clouds > group Puff > a circle.
    class TopBarMiddleTest : public curvytest::WorkspaceTest {
    protected:
        void open() {
            window().newDocument("Weather", 612.0f, 792.0f);
            sky_ = window().document().addLayer("Sky");
            clouds_ = window().document().addGroup(sky_, "Clouds");
            puff_ = window().document().addGroup(clouds_, "Puff");
            circle_ = window().document().addCircle(puff_, 10.0f, 10.0f, 5.0f, newui::Color(1.0f, 1.0f, 1.0f, 1.0f));
            frame_.rootView().updateLayout();
        }

        curvy::TopBarMiddle& middle() { return *dynamic_cast<curvy::TopBarMiddle*>(frame_.rootView().findView("topBarMiddle")); }
        curvy::TopBarMiddleController& controller() { return *window().topBarMiddle(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        std::string documentName() { return controller().pathNames().empty() ? std::string() : controller().pathNames().front(); }

        NodeRef sky_, clouds_, puff_, circle_;
    };

}

TEST_F(TopBarMiddleTest, itStandsInTheTopBarAndStartsOnTheRecentDocuments) {
    ASSERT_NE(window().topBarMiddle(), nullptr);
    ASSERT_NE(dynamic_cast<curvy::TopBarMiddle*>(frame_.rootView().findView("topBarMiddle")), nullptr);
    EXPECT_TRUE(middle().pathAndSearch().loaded());
    EXPECT_EQ(middle().mode(), Settings::MiddleMode::RecentDocuments);
    EXPECT_FALSE(middle().pathAndSearch().isVisible());
    EXPECT_TRUE(middle().recentDocuments().isVisible());
    EXPECT_GT(middle().bounds().size().width, 400.0f) << "it takes the bar's free space";
}

TEST_F(TopBarMiddleTest, theCommandsChooseTheMiddleKeepItInTheSettingsAndTickItInTheMenu) {
    window().runCommand("topBar.middle.path");
    EXPECT_EQ(settings_.topBarMiddle, Settings::MiddleMode::PathAndSearch);
    EXPECT_EQ(middle().mode(), Settings::MiddleMode::PathAndSearch);
    EXPECT_TRUE(middle().pathAndSearch().isVisible());
    EXPECT_FALSE(middle().recentDocuments().isVisible());
    std::vector<curvy::PanelMenuEntry> entries = controller().menuEntries();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].text, "Path and search");
    EXPECT_TRUE(entries[0].checked);
    EXPECT_FALSE(entries[1].checked);

    window().runCommand("topBar.middle.recent");
    EXPECT_EQ(settings_.topBarMiddle, Settings::MiddleMode::RecentDocuments);
    entries = controller().menuEntries();
    EXPECT_TRUE(entries[1].checked);
}

TEST_F(TopBarMiddleTest, thePathFollowsTheIsolationAndALinkGoesUpToItsLevel) {
    open();
    window().runCommand("topBar.middle.path");
    const std::string name = documentName();
    ASSERT_FALSE(name.empty());
    EXPECT_EQ(controller().pathNames(), std::vector<std::string>{name}) << "the top level: just the document";

    ASSERT_TRUE(selection().reveal(circle_));
    EXPECT_EQ(controller().pathNames(), (std::vector<std::string>{name, "Sky", "Clouds", "Puff"}));
    curvy::GraphCrumbs* crumbs = middle().pathAndSearch().crumbs();
    ASSERT_NE(crumbs, nullptr);
    EXPECT_EQ(crumbs->linkCount(), 3u);
    EXPECT_EQ(crumbs->current()->text(), "Puff");

    newui::Label* clouds = crumbs->link(2);
    ASSERT_NE(clouds, nullptr);
    EXPECT_EQ(clouds->name(), "pathCrumbsLink2");
    clouds->onLinkClicked(*clouds);
    EXPECT_EQ(selection().isolation(), clouds_);
    EXPECT_EQ(selection().primary(), puff_) << "the group that was left is selected";
    EXPECT_EQ(crumbs->current()->text(), "Clouds");

    crumbs->link(0)->onLinkClicked(*crumbs->link(0));
    EXPECT_FALSE(selection().isolation().valid());
    EXPECT_EQ(controller().pathNames(), std::vector<std::string>{name});
}

TEST_F(TopBarMiddleTest, withTheGraphShownThePathIsTheGraphsOwn) {
    open();
    window().showGraph(true);
    EXPECT_EQ(controller().pathNames(), window().graph().levelNames());
    window().showGraph(false);
    EXPECT_EQ(controller().pathNames(), std::vector<std::string>{documentName()});
}

TEST_F(TopBarMiddleTest, theSearchFieldHandsTypedTextOnAndEmptiesItself) {
    auto* view = new curvy::PathAndSearch();
    frame_.rootView().addChild(view);
    ASSERT_TRUE(view->loaded());
    std::vector<std::string> asked;
    view->onSearch += [&asked](curvy::PathAndSearch&, const std::string& text) {
        asked.push_back(text);
        return newui::SyncReturn::Handled;
    };
    newui::TextField* field = view->searchField();
    ASSERT_NE(field, nullptr);
    field->setText(L"su");
    field->onKeyUp(*field, 0, 0, 0, 0);
    field->onKeyUp(*field, 0, 0, 0, 0);   // nothing left to hand on
    field->onReturnPressed(*field);
    EXPECT_EQ(asked, (std::vector<std::string>{"su", ""}));
    EXPECT_TRUE(field->text().empty());
    view->setKeyText("Ctrl+Shift+P");
    EXPECT_EQ(view->keyLabel()->text(), "Ctrl+Shift+P");
    view->setKeyText("");
    EXPECT_FALSE(view->keyLabel()->isVisible());
    view->free();
}

TEST_F(TopBarMiddleTest, thePathShowsThePalettesKey) {
    window().runCommand("topBar.middle.path");
    newui::Label* key = middle().pathAndSearch().keyLabel();
    ASSERT_NE(key, nullptr);
    EXPECT_EQ(key->text(), "Ctrl+Shift+P");
}
