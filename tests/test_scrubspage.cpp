#include "curvy/ui/dialogs/scrubspage.h"
#include "curvy/ui/dialogs/settingsdialogsession.h"

#include "testsupport.h"

#include <jitnodes/graph/network.h>

#include <filesystem>
#include <fstream>
#include <optional>

using curvy::ScrubSet;
using curvy::ScrubsPage;
using curvy::Settings;

namespace {

    // The Settings dialog loaded from Resources/settings.newui with the shipped scrub keys, driven without showing it.
    class ScrubsPageTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            ASSERT_TRUE(scrubs_.load((curvy::executableDirectory() / "Resources" / "scrubs.json5").u8string()));
            dialog_.setName("settings");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            session_ = std::make_unique<curvy::settingsdialog::Session>(dialog_.rootView(), working_, [this](const Settings& s) {
                ++applied_;
                last_ = s;
            });
            session_->setScrubs(
                scrubs_, [this] { ++changed_; }, [this] { ++designer_; },
                [this](bool save, std::string& path) { path = save ? exportPath_ : importPath_; });
            session_->wire([](newui::DialogResult) {});
            session_->start();
            dialog_.rootView().updateLayout();
            page_ = session_->scrubs();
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

        std::size_t scrubbingPage() const { return std::size(curvy::settingsdialog::kPages) - 1; }

        // The stroke's width gets the key K (a change by id).
        void changeTheStrokeWidthKey() {
            curvy::ScrubTemplate fields;
            fields.key = 'K';
            ASSERT_EQ(scrubs_.setEntry("curvyStroke", "width", fields, {"key"}), "");
        }

        ScrubSet scrubs_{jitnodes::NodeRegistry::instance()};
        newui::Dialog dialog_;
        Settings working_, last_;
        std::unique_ptr<curvy::settingsdialog::Session> session_;
        ScrubsPage* page_ = nullptr;
        int applied_ = 0, changed_ = 0, designer_ = 0;
        std::string importPath_, exportPath_;
    };

}

TEST_F(ScrubsPageTest, theNavButtonShowsTheScrubbingPageInThePlaceOfTheLoadedOne) {
    ASSERT_NE(page_, nullptr);
    ASSERT_NE(find<newui::Button>("navScrubbing"), nullptr);
    EXPECT_EQ(find<newui::View>("pageScrubbing"), page_);
    newui::View* pages = find<newui::View>("settingsPages");
    ASSERT_NE(pages, nullptr);
    ASSERT_EQ(pages->childViews().size(), std::size(curvy::settingsdialog::kPages));
    EXPECT_EQ(pages->childViews()[scrubbingPage()], page_);
    EXPECT_FALSE(page_->isVisible());
    auto* nav = find<newui::Button>("navScrubbing");
    nav->onClick(*nav);
    EXPECT_TRUE(page_->isVisible());
    EXPECT_GT(page_->getClientBounds().height(), 0.0f);
    for (const char* name : {"scrubsChanges", "scrubKeys", "scrubHints", "scrubAxis", "scrubSensitivity", "scrubSensitivityValue"}) {
        EXPECT_NE(page_->findView(name), nullptr) << name << " is on the Scrubbing page";
    }
    EXPECT_EQ(find<newui::View>("pagePen")->findView("scrubAxis"), nullptr) << "the direction left the Pen page";
}

TEST_F(ScrubsPageTest, theFourSwitchesShowAndEditTheWorkingSettings) {
    EXPECT_TRUE(find<newui::Toggle>("scrubKeys")->isChecked());
    EXPECT_EQ(std::optional<std::size_t>(0), find<newui::DropDownList>("scrubHints")->selectedIndex());
    EXPECT_EQ(std::optional<std::size_t>(1), find<newui::DropDownList>("scrubAxis")->selectedIndex()) << "horizontal by default";
    EXPECT_EQ("100", curvy::utf16ToUtf8(find<newui::TextField>("scrubSensitivityValue")->text()));

    find<newui::Toggle>("scrubKeys")->setChecked(false);
    EXPECT_FALSE(working_.scrubKeys);
    find<newui::DropDownList>("scrubHints")->setSelectedIndex(std::size_t(1));
    EXPECT_EQ(Settings::ScrubHints::KeysOnly, working_.scrubHints);
    find<newui::DropDownList>("scrubAxis")->setSelectedIndex(std::size_t(0));
    EXPECT_EQ(Settings::ScrubAxis::Vertical, working_.scrubAxis);
    auto* sensitivity = find<newui::TextField>("scrubSensitivityValue");
    sensitivity->setText(u"150");
    sensitivity->onReturnPressed(*sensitivity);
    EXPECT_EQ(150, working_.scrubSensitivity);
    EXPECT_EQ(150, last_.scrubSensitivity) << "each change is applied live";
    EXPECT_GE(applied_, 4);

    session_->showPage(scrubbingPage());
    click("settingsReset");
    EXPECT_TRUE(working_.scrubKeys);
    EXPECT_EQ(Settings::ScrubHints::Full, working_.scrubHints);
    EXPECT_EQ(Settings::ScrubAxis::Horizontal, working_.scrubAxis);
    EXPECT_EQ(100, working_.scrubSensitivity);
    EXPECT_TRUE(find<newui::Toggle>("scrubKeys")->isChecked()) << "the controls follow the reset";
}

TEST_F(ScrubsPageTest, resetOnThePenPageLeavesTheScrubSwitchesAlone) {
    working_.scrubSensitivity = 150;
    working_.spaceTapMs = 650;
    auto* nav = find<newui::Button>("navPen");
    nav->onClick(*nav);
    click("settingsReset");
    EXPECT_EQ(300, working_.spaceTapMs);
    EXPECT_EQ(150, working_.scrubSensitivity);
}

TEST_F(ScrubsPageTest, listsWhatDiffersAndResetsTheRowPickedOrEverything) {
    EXPECT_TRUE(page_->differences().empty());
    EXPECT_EQ(label("scrubsSummary"), "The scrub keys are as shipped.");
    EXPECT_FALSE(find<newui::Button>("scrubsResetAll")->isEnabled());
    changeTheStrokeWidthKey();
    ASSERT_EQ(scrubs_.removeEntry("curvyFill", "opacity"), "");
    page_->refresh();
    ASSERT_EQ(page_->differences().size(), 2u);
    EXPECT_EQ(label("scrubsSummary"), "2 node types changed.");

    page_->select(1);
    EXPECT_EQ(page_->differences()[1].type, "curvyStroke");
    EXPECT_EQ(label("scrubsChangeText"), "curvyStroke: width key W becomes K");
    click("scrubsResetChange");
    EXPECT_FALSE(scrubs_.isOverridden("curvyStroke"));
    EXPECT_TRUE(scrubs_.isOverridden("curvyFill"));
    EXPECT_EQ(changed_, 1);

    click("scrubsResetAll");
    EXPECT_TRUE(page_->differences().empty());
    EXPECT_FALSE(scrubs_.hasOverrides());
    EXPECT_EQ(changed_, 2);

    changeTheStrokeWidthKey();
    page_->refresh();
    session_->showPage(scrubbingPage());
    click("settingsReset");
    EXPECT_FALSE(scrubs_.hasOverrides()) << "Reset page on the Scrubbing page resets the keys too";
}

TEST_F(ScrubsPageTest, exportsAndImportsAScrubFileThroughTheButtons) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyTests_scrubsPage.json5";
    changeTheStrokeWidthKey();
    page_->refresh();
    exportPath_ = file.u8string();
    click("scrubsExport");
    EXPECT_EQ(page_->fileNote(), "Exported 1 change to " + exportPath_);

    click("scrubsResetAll");
    importPath_ = file.u8string();
    click("scrubsImport");
    EXPECT_EQ(scrubs_.entries("curvyStroke")->at(2).key, 'K');
    EXPECT_EQ(label("scrubsFileNote"), "Imported 1 change");

    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "not json";
    }
    click("scrubsImport");
    EXPECT_NE(page_->fileNote().find("is not a scrub file"), std::string::npos) << page_->fileNote();
    EXPECT_TRUE(scrubs_.isOverridden("curvyStroke")) << "a broken file changes nothing";
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << R"({ version: 1, types: { curvyStroke: { width: { key: "K" }, opacity: 7 } } })";
    }
    click("scrubsImport");
    EXPECT_EQ(page_->fileNote().rfind("Imported 1 change; skipped 1 entry (curvyStroke: ", 0), 0u) << page_->fileNote();
    std::filesystem::remove(file);

    importPath_.clear();
    const int before = changed_;
    click("scrubsImport");
    EXPECT_EQ(changed_, before) << "no file picked: nothing happens";
}

TEST_F(ScrubsPageTest, theContentFitsAPageShorterThanTheLayoutSoOpenDesignerStaysOnIt) {
    // A real dialog's pages area is shorter than the 570 the layout was drawn at (the window's frame takes some): the list shrinks instead.
    dialog_.rootView().setBounds(newui::Rect(0.0f, 0.0f, 704.0f, 577.0f));
    session_->showPage(scrubbingPage());
    ASSERT_LT(page_->bounds().height(), 570.0f);
    ASSERT_EQ(page_->childViews().size(), 1u);
    newui::SubView& content = *page_->childViews()[0];
    EXPECT_FLOAT_EQ(content.bounds().height(), page_->bounds().height()) << "the loaded content fills the page, no more";
    auto* open = find<newui::Button>("scrubsOpenDesigner");
    ASSERT_NE(open, nullptr);
    const newui::Rect onPage = open->mapTo(*page_, open->getClientBounds());
    EXPECT_LE(onPage.bottom(), page_->bounds().height()) << "Open designer is not cut off";
    EXPECT_EQ(find<newui::View>("pageScrubbing"), page_) << "the content's own name does not hide the page's";
}

TEST_F(ScrubsPageTest, openDesignerAsksTheDialogToOpenIt) {
    click("scrubsOpenDesigner");
    EXPECT_EQ(designer_, 1);
}
