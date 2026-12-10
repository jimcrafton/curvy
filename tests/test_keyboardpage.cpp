#include "curvy/ui/dialogs/keyboardpage.h"
#include "curvy/ui/dialogs/settingsdialogsession.h"

#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>

#include <optional>

using curvy::KeyboardPage;
using curvy::KeyMap;
using curvy::wideToUtf8;

namespace {

    constexpr std::uint32_t kCtrl = newui::kmCtrl;

    // The Settings dialog loaded from Resources/settings.newui with a small registry, driven without showing it.
    class KeyboardPageTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            registry_.add(commandOwner_.component(), "edit.undo", "Undo", "Edit", [] {}).bindings = {{"global", newui::vkLetterZ, kCtrl}};
            registry_.add(commandOwner_.component(), "edit.redo", "Redo", "Edit", [] {}).bindings = {{"global", newui::vkLetterY, kCtrl}};
            registry_.add(commandOwner_.component(), "edit.selectAll", "Select all", "Select", [] {}).bindings = {{"canvas", newui::vkLetterA, kCtrl}};
            registry_.add(commandOwner_.component(), "view.fitPage", "Fit page", "View", [] {});
            keys_.setDefaults(registry_);
            tree_.setParent(newui::ActionContext("canvas"), newui::ActionContext::global());
            dialog_.setName("settings");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            session_ = std::make_unique<curvy::settingsdialog::Session>(dialog_.rootView(), working_, [](const curvy::Settings&) {});
            session_->setKeyboard(registry_, keys_, tree_, [this] { ++changed_; });
            session_->wire([](newui::DialogResult) {});
            session_->start();
            dialog_.rootView().updateLayout();
            page_ = session_->keyboard();
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        template <typename T>
        T* find(const char* name) {
            return dynamic_cast<T*>(dialog_.rootView().findView(name));
        }

        TestOwner commandOwner_;
        curvy::CommandRegistry registry_;
        KeyMap keys_;
        newui::ActionContextTree tree_;
        newui::Dialog dialog_;
        curvy::Settings working_;
        std::unique_ptr<curvy::settingsdialog::Session> session_;
        KeyboardPage* page_ = nullptr;
        int changed_ = 0;
    };

}

TEST_F(KeyboardPageTest, theNavButtonShowsTheKeyboardPage) {
    ASSERT_NE(nullptr, find<newui::Button>("navKeyboard"));
    EXPECT_FALSE(find<newui::View>("pageKeyboard")->isVisible());
    session_->showPage(7);
    EXPECT_TRUE(find<newui::View>("pageKeyboard")->isVisible());
}

TEST_F(KeyboardPageTest, thePageIsTheDialogsViewInThePlaceOfTheLoadedOne) {
    ASSERT_NE(nullptr, page_);
    EXPECT_EQ(find<newui::View>("pageKeyboard"), page_) << "the loaded page is gone; the KeyboardPage took its name";
    newui::View* pages = find<newui::View>("settingsPages");
    ASSERT_NE(nullptr, pages);
    ASSERT_EQ(pages->childViews().size(), std::size(curvy::settingsdialog::kPages));
    EXPECT_EQ(pages->childViews().back(), page_) << "the cards are shown by index: it keeps the loaded page's place";
    EXPECT_NE(nullptr, page_->findView("keyboardCapture")) << "the loaded page's controls are the page's own";
}

TEST_F(KeyboardPageTest, listsEveryCommandWithItsKeys) {
    ASSERT_EQ(4u, page_->listedCommands().size());
    EXPECT_EQ("Undo   [Ctrl+Z]", page_->rowText("edit.undo"));
    EXPECT_EQ("Select all   [Ctrl+A (Canvas)]", page_->rowText("edit.selectAll"));
    EXPECT_EQ("Fit page   [unbound]", page_->rowText("view.fitPage"));
    EXPECT_EQ(4u, find<newui::ListView>("keyboardList")->model()->size());
}

TEST_F(KeyboardPageTest, searchAndContextFilterNarrowTheList) {
    page_->setSearch("undo");
    EXPECT_EQ(std::vector<std::string>{"edit.undo"}, page_->listedCommands());
    page_->setSearch("");
    page_->setFilterContext("canvas");
    EXPECT_EQ(std::vector<std::string>{"edit.selectAll"}, page_->listedCommands());
    EXPECT_EQ("edit.selectAll", page_->selected()) << "the selection follows the list";
}

TEST_F(KeyboardPageTest, capturingAndAddingAKeyBindsItAndTellsTheApp) {
    page_->select("view.fitPage");
    EXPECT_FALSE(find<newui::Button>("keyboardAdd")->isEnabled());
    ASSERT_TRUE(page_->capture(newui::vkF5, 0));
    EXPECT_EQ("F5", wideToUtf8(find<newui::TextField>("keyboardCapture")->text()));
    EXPECT_TRUE(find<newui::Button>("keyboardAdd")->isEnabled());
    ASSERT_TRUE(page_->addPending());
    EXPECT_EQ(1, changed_);
    ASSERT_EQ(1u, keys_.keysFor("view.fitPage", "global").size());
    EXPECT_EQ("Fit page   [F5]", page_->rowText("view.fitPage"));
    EXPECT_EQ("F5", find<newui::Label>("keyboardKeys")->text());
}

TEST_F(KeyboardPageTest, thenKeyTurnsTheCapturedKeyIntoAKeySequence) {
    page_->select("view.fitPage");
    EXPECT_FALSE(find<newui::Button>("keyboardSecondKey")->isEnabled()) << "nothing captured yet";
    ASSERT_TRUE(page_->capture(newui::vkLetterK, kCtrl));
    EXPECT_TRUE(find<newui::Button>("keyboardSecondKey")->isEnabled());
    ASSERT_TRUE(page_->startSequence());
    EXPECT_TRUE(page_->waitingForSecondKey());
    EXPECT_EQ("Ctrl+K, ...", wideToUtf8(find<newui::TextField>("keyboardCapture")->text()));
    EXPECT_FALSE(find<newui::Button>("keyboardAdd")->isEnabled()) << "the key sequence is not finished";
    ASSERT_TRUE(page_->capture(newui::vkLetterC, 0));
    EXPECT_FALSE(page_->waitingForSecondKey());
    EXPECT_EQ("Ctrl+K, C", wideToUtf8(find<newui::TextField>("keyboardCapture")->text()));
    EXPECT_FALSE(find<newui::Button>("keyboardSecondKey")->isEnabled()) << "a key sequence has two keys at most";
    ASSERT_TRUE(page_->addPending());
    EXPECT_EQ("Fit page   [Ctrl+K, C]", page_->rowText("view.fitPage"));
}

TEST_F(KeyboardPageTest, theSecondKeyOfAKeySequenceCannotBeReserved) {
    page_->select("view.fitPage");
    ASSERT_TRUE(page_->capture(newui::vkLetterK, kCtrl));
    ASSERT_TRUE(page_->startSequence());
    EXPECT_FALSE(page_->capture(newui::vkEscape, 0));
    EXPECT_FALSE(page_->waitingForSecondKey());
    ASSERT_TRUE(page_->pending().has_value());
    EXPECT_FALSE(page_->pending()->isSequence()) << "the first key stays captured";
}

TEST_F(KeyboardPageTest, aKeySequenceConflictsWithItsFirstKeyUsedAlone) {
    page_->select("view.fitPage");
    ASSERT_TRUE(page_->capture(newui::vkLetterZ, kCtrl));
    ASSERT_TRUE(page_->startSequence());
    ASSERT_TRUE(page_->capture(newui::vkLetterC, 0));
    EXPECT_NE(std::string::npos, page_->conflictText().find("Undo"));
}

TEST_F(KeyboardPageTest, reservedAndModifierKeysAreNotCaptured) {
    page_->select("view.fitPage");
    EXPECT_FALSE(page_->capture(newui::vkEscape, 0));
    EXPECT_FALSE(page_->pending().has_value());
    EXPECT_FALSE(page_->capture(newui::vkSpaceBar, 0));
    EXPECT_FALSE(page_->capture(newui::vkCtrl, kCtrl)) << "a modifier alone is ignored";
    EXPECT_EQ(0, changed_);
}

TEST_F(KeyboardPageTest, aKeyAnotherCommandUsesIsReportedAsAConflict) {
    page_->select("view.fitPage");
    ASSERT_TRUE(page_->capture(newui::vkLetterZ, kCtrl));
    EXPECT_NE(std::string::npos, page_->conflictText().find("already used by Undo"));
    EXPECT_NE(std::string::npos, find<newui::Label>("keyboardConflict")->text().find("Undo"));
    page_->setContext("canvas");   // changing the context drops the captured key
    ASSERT_TRUE(page_->capture(newui::vkLetterZ, kCtrl));
    EXPECT_NE(std::string::npos, page_->conflictText().find("also used by Undo in Global")) << "canvas inherits global: the clash shadows";
}

TEST_F(KeyboardPageTest, unbindResetCommandAndResetAll) {
    page_->select("edit.undo");
    ASSERT_TRUE(page_->unbind());
    EXPECT_EQ("Undo   [unbound]", page_->rowText("edit.undo"));
    EXPECT_TRUE(find<newui::Button>("keyboardResetCommand")->isEnabled());
    page_->resetCommand();
    EXPECT_EQ("Undo   [Ctrl+Z]", page_->rowText("edit.undo"));
    page_->unbind();
    page_->select("edit.redo");
    page_->unbind();
    page_->resetAll();
    EXPECT_EQ("Undo   [Ctrl+Z]", page_->rowText("edit.undo"));
    EXPECT_EQ("Redo   [Ctrl+Y]", page_->rowText("edit.redo"));
    EXPECT_FALSE(keys_.isOverridden("edit.undo"));
}

TEST_F(KeyboardPageTest, theFooterResetOnTheKeyboardPageResetsTheKeys) {
    page_->select("edit.undo");
    page_->unbind();
    session_->showPage(7);
    find<newui::Button>("settingsReset")->onClick(*find<newui::Button>("settingsReset"));
    EXPECT_FALSE(keys_.isOverridden("edit.undo"));
}
