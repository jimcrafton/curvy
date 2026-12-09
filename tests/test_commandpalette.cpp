#include "curvy/ui/workspace/commandpalette.h"
#include "curvy/ui/dialogs/settingsdialogsession.h"

#include "testowner.h"
#include "testsupport.h"

#include <newui/bundle.h>
#include <newui/keyboard_constants.h>

using curvy::CommandPaletteSession;

namespace {

    // Resources/commandPalette.newui loaded as a dialog and driven without showing it.
    class CommandPaletteTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            registry_.add(commandOwner_.component(), "edit.undo", "Undo", "Edit", [] {}).bindings = {{"global", newui::vkLetterZ, newui::kmCtrl}};
            registry_.add(commandOwner_.component(), "edit.selectAll", "Select all", "Select", [this] { ++selectAllRuns_; }).bindings = {{"canvas", newui::vkLetterA, newui::kmCtrl}};
            registry_.add(commandOwner_.component(), "view.fitPage", "Fit page", "View", [] {}).enabled = [this] { return documentOpen_; };
            registry_.add(commandOwner_.component(), "app.commandPalette", "Command palette...", "Edit", [] {});
            keys_.setDefaults(registry_);
            dialog_.setName("commandPalette");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            session_ = std::make_unique<CommandPaletteSession>(dialog_.rootView(), registry_, keys_, [this] { ++closed_; });
            session_->wire();
            dialog_.rootView().updateLayout();
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        TestOwner commandOwner_;
        curvy::CommandRegistry registry_;
        curvy::KeyMap keys_;
        newui::Dialog dialog_;
        std::unique_ptr<CommandPaletteSession> session_;
        int selectAllRuns_ = 0, closed_ = 0;
        bool documentOpen_ = false;
    };

}

TEST_F(CommandPaletteTest, listsEveryCommandExceptItselfWithKeysAndAvailability) {
    EXPECT_EQ((std::vector<std::string>{"edit.undo", "edit.selectAll", "view.fitPage"}), session_->listed());
    EXPECT_EQ("Undo   Edit   Ctrl+Z", session_->rowText("edit.undo"));
    EXPECT_EQ("Select all   Select   Ctrl+A", session_->rowText("edit.selectAll"));
    EXPECT_EQ("Fit page   View   (unavailable)", session_->rowText("view.fitPage"));
    EXPECT_EQ(3u, dynamic_cast<newui::ListView*>(dialog_.rootView().findView("paletteList"))->model()->size());
}

TEST_F(CommandPaletteTest, typingFiltersAndTheArrowKeysMoveTheChoice) {
    session_->setSearch("select");
    EXPECT_EQ(std::vector<std::string>{"edit.selectAll"}, session_->listed());
    session_->setSearch("");
    EXPECT_EQ("edit.undo", session_->current());
    session_->move(1);
    EXPECT_EQ("edit.selectAll", session_->current());
    session_->move(5);
    EXPECT_EQ("view.fitPage", session_->current()) << "stops at the last row";
    session_->move(-9);
    EXPECT_EQ("edit.undo", session_->current());
    session_->setSearch("nothing matches this");
    EXPECT_TRUE(session_->listed().empty());
    EXPECT_FALSE(session_->accept());
}

TEST_F(CommandPaletteTest, enterChoosesTheCommandAndClosesUnlessItCannotRun) {
    session_->setCurrent("view.fitPage");
    EXPECT_FALSE(session_->accept()) << "no document: it only says so";
    EXPECT_EQ(0, closed_);
    EXPECT_EQ("", session_->chosen());
    EXPECT_NE(std::string::npos, dynamic_cast<newui::Label*>(dialog_.rootView().findView("paletteHint"))->text().find("cannot run"));
    documentOpen_ = true;
    EXPECT_TRUE(session_->accept());
    EXPECT_EQ(1, closed_);
    EXPECT_EQ("view.fitPage", session_->chosen());
}

TEST_F(CommandPaletteTest, aPlannedCommandIsListedAsNotBuiltYetAndNeverChosen) {
    curvy::CommandRegistry::Entry& rect = registry_.add(commandOwner_.component(), "tool.rect", "Rectangle", "Tools", [] {});
    rect.enabled = [] { return false; };
    rect.planned = true;
    session_->setSearch("rect");
    EXPECT_EQ(std::vector<std::string>{"tool.rect"}, session_->listed());
    EXPECT_EQ("Rectangle   Tools   (not built yet)", session_->rowText("tool.rect"));
    EXPECT_FALSE(session_->accept());
    EXPECT_EQ(0, closed_);
    EXPECT_NE(std::string::npos, dynamic_cast<newui::Label*>(dialog_.rootView().findView("paletteHint"))->text().find("Rectangle is not built yet"));
}
