#include "curvy/scripting/scriptconsole.h"
#include "curvy/ui/dialogs/ringspage.h"
#include "curvy/ui/dialogs/settingsdialogsession.h"

#include "testowner.h"
#include "testsupport.h"

#include <filesystem>
#include <fstream>
#include <optional>

using curvy::RingSet;
using curvy::RingsPage;

namespace {

    // The Settings dialog loaded from Resources/settings.newui with the shipped rings, driven without showing it.
    class RingsPageTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            ASSERT_TRUE(rings_.load((curvy::executableDirectory() / "Resources" / "rings.json5").u8string()));
            dialog_.setName("settings");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            session_ = std::make_unique<curvy::settingsdialog::Session>(dialog_.rootView(), working_, [](const curvy::Settings&) {});
            session_->setRings(
                registry_, rings_, [this] { ++changed_; }, [this] { ++designer_; },
                [this](bool save, std::string& path) { path = save ? exportPath_ : importPath_; });
            session_->wire([](newui::DialogResult) {});
            session_->start();
            dialog_.rootView().updateLayout();
            page_ = session_->rings();
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        template <typename T>
        T* find(const char* name) {
            return dynamic_cast<T*>(dialog_.rootView().findView(name));
        }

        std::string label(const char* name) {
            auto* found = find<newui::Label>(name);
            return found == nullptr ? std::string("(no label)") : found->text();
        }

        void click(const char* name) {
            auto* button = find<newui::Button>(name);
            ASSERT_NE(button, nullptr) << name;
            button->onClick(*button);
        }

        curvy::CommandRegistry registry_;
        RingSet rings_;
        newui::Dialog dialog_;
        curvy::Settings working_;
        std::unique_ptr<curvy::settingsdialog::Session> session_;
        RingsPage* page_ = nullptr;
        int changed_ = 0;
        int designer_ = 0;
        std::string importPath_, exportPath_;
    };

}

TEST_F(RingsPageTest, theNavButtonShowsTheRingsPageInThePlaceOfTheLoadedOne) {
    ASSERT_NE(page_, nullptr);
    ASSERT_NE(find<newui::Button>("navRings"), nullptr);
    EXPECT_EQ(find<newui::View>("pageRings"), page_);
    newui::View* pages = find<newui::View>("settingsPages");
    ASSERT_NE(pages, nullptr);
    ASSERT_EQ(pages->childViews().size(), std::size(curvy::settingsdialog::kPages));
    EXPECT_EQ(pages->childViews()[8], page_);
    EXPECT_FALSE(page_->isVisible());
    session_->showPage(8);
    EXPECT_TRUE(page_->isVisible());
    EXPECT_NE(page_->findView("ringsChanges"), nullptr) << "the content of settingsRings.newui is the page's own";
    EXPECT_GT(page_->getClientBounds().height(), 0.0f);
}

TEST_F(RingsPageTest, listsWhatDiffersAndResetsTheRowPickedOrEverything) {
    EXPECT_TRUE(page_->differences().empty());
    EXPECT_EQ(label("ringsSummary"), "The rings are as shipped.");
    ASSERT_EQ(rings_.setContext("page", "ring.document"), "");
    ASSERT_EQ(rings_.setRing("ring.create", std::string("Make"), std::nullopt, std::nullopt), "");
    page_->refresh();
    ASSERT_EQ(page_->differences().size(), 2u);
    EXPECT_EQ(label("ringsSummary"), "1 ring changed, 0 rings of your own, 1 context opening another ring.");

    page_->select(1);
    EXPECT_EQ(label("ringsChangeText"), page_->differences()[1].detail);
    click("ringsResetChange");
    EXPECT_EQ(rings_.ringFor("page")->id, "ring.create");
    EXPECT_EQ(changed_, 1);
    ASSERT_EQ(page_->differences().size(), 1u);

    click("ringsResetAll");
    EXPECT_TRUE(page_->differences().empty());
    EXPECT_FALSE(rings_.hasOverrides());
    EXPECT_EQ(changed_, 2);
}

TEST_F(RingsPageTest, exportsAndImportsARingFileThroughTheButtons) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyTests_ringsPage.json5";
    ASSERT_EQ(rings_.setContext("page", "ring.document"), "");
    page_->refresh();
    exportPath_ = file.u8string();
    click("ringsExport");
    EXPECT_EQ(page_->fileNote(), "Exported 1 change to " + exportPath_);

    click("ringsResetAll");
    importPath_ = file.u8string();
    click("ringsImport");
    EXPECT_EQ(rings_.ringFor("page")->id, "ring.document");
    EXPECT_EQ(page_->fileNote(), "Imported 1 change");
    EXPECT_EQ(label("ringsFileNote"), "Imported 1 change");

    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "not json";
    }
    click("ringsImport");
    EXPECT_NE(page_->fileNote().find("is not a ring file"), std::string::npos) << page_->fileNote();
    EXPECT_EQ(rings_.ringFor("page")->id, "ring.document") << "a broken file changes nothing";
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << R"({ version: 1, rings: [ { id: "ring.create", slots: [ { index: 0, label: "Odd", command: "x.nothingLikeIt" } ] } ] })";
    }
    click("ringsImport");
    EXPECT_EQ(page_->fileNote(), "Imported 1 change; 1 slot names a command this editor does not have");
    std::filesystem::remove(file);

    importPath_.clear();
    const int before = changed_;
    click("ringsImport");
    EXPECT_EQ(changed_, before) << "no file picked: nothing happens";
}

TEST_F(RingsPageTest, openDesignerAsksTheDialogToOpenIt) {
    click("ringsOpenDesigner");
    EXPECT_EQ(designer_, 1);
}

TEST_F(RingsPageTest, resetPageOnTheRingsPageResetsTheRings) {
    ASSERT_EQ(rings_.setContext("page", "ring.document"), "");
    session_->showPage(8);
    click("settingsReset");
    EXPECT_FALSE(rings_.hasOverrides());
}
