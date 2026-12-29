#include "testsupport.h"

#include "curvy/services/keymap.h"
#include "curvy/ui/workspace/commandscontroller.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <optional>
#include <string>

namespace {

    // A second CommandsController beside the window's own, over the window's views. It never calls registerActions, so the window's
    // contexts stay as they are; the actions of commands it define()s are unregistered when it is freed.
    class CommandsControllerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            commands_ = frame_.rootView().createOwned<curvy::CommandsController>(frame_, window().workspace(), window().canvas(),
                                                                                 window().graph(), noSettings_);
        }

        void TearDown() override {
            commands_->free();
            WorkspaceTest::TearDown();
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        std::string noSettings_;
        curvy::CommandsController* commands_ = nullptr;
    };

}

TEST_F(CommandsControllerTest, runsACommandAndSaysSoAfterwards) {
    int ran = 0;
    int after = 0;
    commands_->add(*commands_, "test.one", "One", "Test", [&ran] { ++ran; });
    commands_->onCommandRun += [&after](curvy::CommandsController&) {
        ++after;
        return newui::SyncReturn::Handled;
    };
    commands_->run("test.one");
    EXPECT_EQ(ran, 1);
    EXPECT_EQ(after, 1);
}

TEST_F(CommandsControllerTest, saysWhatCannotRunAndStillSaysItRan) {
    int after = 0;
    commands_->onCommandRun += [&after](curvy::CommandsController&) {
        ++after;
        return newui::SyncReturn::Handled;
    };
    commands_->registerPlannedCommands();
    commands_->run("test.missing");
    EXPECT_EQ(said(), "(test.missing is not wired yet)");
    commands_->run("tool.scissors");
    EXPECT_EQ(said(), "The scissors tool is not built yet");
    commands_->run("edit.delete");
    EXPECT_EQ(said(), "Delete is not built yet");
    EXPECT_EQ(after, 3);
}

TEST_F(CommandsControllerTest, aRunningTaskRefusesAllButTheAllowedCommands) {
    int refused = 0;
    int allowed = 0;
    commands_->add(*commands_, "test.refused", "Refused", "Test", [&refused] { ++refused; });
    commands_->add(*commands_, "test.allowed", "Allowed", "Test", [&allowed] { ++allowed; }).allowedWhileBusy = true;
    commands_->busyTask += [](curvy::CommandsController&, std::optional<std::string>& task) {
        task = "Saving";
        return newui::SyncReturn(newui::SyncReturn::Handled);
    };
    commands_->run("test.refused");
    EXPECT_EQ(said(), "Saving - wait for it to finish, or press Esc to cancel");
    commands_->run("test.allowed");
    EXPECT_EQ(refused, 0);
    EXPECT_EQ(allowed, 1);
}

TEST_F(CommandsControllerTest, plannedCommandsLeaveTheOnesAlreadyAdded) {
    commands_->add(*commands_, "tool.lasso", "A real lasso tool", "Tools", [] {});
    commands_->registerPlannedCommands();
    ASSERT_NE(nullptr, commands_->registry().find("tool.lasso"));
    EXPECT_FALSE(commands_->registry().find("tool.lasso")->planned);
    EXPECT_TRUE(commands_->registry().find("tool.scissors")->planned);
    EXPECT_EQ(nullptr, commands_->registry().find("tool.text")) << "built in TX-12";
    EXPECT_EQ(nullptr, commands_->registry().find("tool.rect")) << "the rectangle tool is real now, so not in the planned list";
    EXPECT_EQ(nullptr, commands_->registry().find("tool.star")) << "nor the star (TC-15)";
}

TEST_F(CommandsControllerTest, definesRedefinesAndRemovesACommandWithItsKeys) {
    commands_->define(*commands_, "test.late", "Late", "Test", [] {}, {{"global", newui::vkLetterJ, newui::kmCtrl}});
    EXPECT_EQ(commands_->shortcutFor("test.late"), "Ctrl+J");
    int ran = 0;
    commands_->define(*commands_, "test.late", "Later", "Test", [&ran] { ++ran; }, {{"global", newui::vkLetterK, newui::kmCtrl}});
    EXPECT_EQ(commands_->registry().find("test.late")->title, "Later");
    EXPECT_EQ(commands_->shortcutFor("test.late"), "Ctrl+K");
    commands_->run("test.late");
    EXPECT_EQ(ran, 1);

    commands_->undefine("test.late");
    EXPECT_FALSE(commands_->registry().has("test.late"));
    EXPECT_EQ(commands_->shortcutFor("test.late"), "");
    commands_->undefine("test.late");
}

TEST_F(CommandsControllerTest, aFeatureThatIsFreedTakesItsCommandsAlong) {
    auto* feature = frame_.rootView().createOwned<newui::Controller>();
    int ran = 0;
    commands_->add(*commands_, "test.stays", "Stays", "Test", [&ran] { ran += 1; });
    commands_->define(*feature, "test.feature", "Feature", "Test", [&ran] { ran += 10; }, {{"global", newui::vkLetterJ, newui::kmCtrl}});
    commands_->run("test.feature");
    EXPECT_EQ(ran, 10);

    feature->free();

    EXPECT_FALSE(commands_->registry().has("test.feature"));
    commands_->run("test.feature");
    EXPECT_EQ(said(), "(test.feature is not wired yet)") << "its key, if pressed now, reaches nothing that is gone";
    commands_->run("test.stays");
    EXPECT_EQ(ran, 11);
}

TEST_F(CommandsControllerTest, theRingHintSkipsTheRingAndTextFieldKeys) {
    commands_->define(*commands_, "test.keys", "Keys", "Test", [] {},
                      {{"ring", newui::vkLetterJ, newui::kmUndefined}, {"textInput", newui::vkLetterK, newui::kmCtrl}});
    EXPECT_EQ(commands_->shortcutFor("test.keys"), "");
}

TEST_F(CommandsControllerTest, theWindowsDefaultKeysAreInRealContexts) {
    const std::vector<std::string>& contexts = curvy::KeyMap::contexts();
    std::size_t keys = 0;
    for (const curvy::CommandRegistry::Entry& entry : window().commands().all()) {
        for (const auto& binding : entry.bindings) {
            ++keys;
            EXPECT_NE(contexts.end(), std::find(contexts.begin(), contexts.end(), binding.context)) << entry.id << " is bound in " << binding.context;
        }
    }
    EXPECT_GT(keys, 50u);
}
