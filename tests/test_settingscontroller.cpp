#include "testsupport.h"

#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/workspace/theme.h"

#include <filesystem>

namespace {

    class SettingsControllerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            std::filesystem::remove(file_);
            WorkspaceTest::SetUp();
            controller_ = frame_.rootView().createOwned<curvy::SettingsController>(frame_, own_, newui::RunLoop::current(), std::string());
        }

        void TearDown() override {
            controller_->free();
            WorkspaceTest::TearDown();
            std::filesystem::remove(file_);
        }

        // The one the window controller made.
        curvy::SettingsController* windows() {
            for (newui::Component* component : frame_.rootView().components()) {
                auto* found = dynamic_cast<curvy::SettingsController*>(component);
                if (found != nullptr && found != controller_) {
                    return found;
                }
            }
            return nullptr;
        }

        const std::filesystem::path file_ = curvytest::tempFile("curvySettingsController.json5");
        curvy::Settings own_;
        curvy::SettingsController* controller_ = nullptr;
    };

}

TEST_F(SettingsControllerTest, savesOnlyWhenThereIsAPath) {
    controller_->save();
    EXPECT_FALSE(std::filesystem::exists(file_));
    controller_->setPath(file_.u8string());
    EXPECT_EQ(controller_->path(), file_.u8string());
    own_.rulersVisible = false;
    controller_->save();
    ASSERT_TRUE(std::filesystem::exists(file_));
    EXPECT_FALSE(curvy::Settings::load(file_.u8string()).rulersVisible);
}

TEST_F(SettingsControllerTest, aThemeChoiceIsAppliedAndSaved) {
    controller_->setPath(file_.u8string());
    controller_->setDarkTheme(false);
    EXPECT_FALSE(curvy::Theme::current().isDark);
    EXPECT_EQ(own_.theme, curvy::Settings::ThemeChoice::Light);
    EXPECT_EQ(curvy::Settings::load(file_.u8string()).theme, curvy::Settings::ThemeChoice::Light);
    controller_->setDarkTheme(true);
    EXPECT_TRUE(curvy::Theme::current().isDark);
}

TEST_F(SettingsControllerTest, applyReplacesTheSettingsAndSaysSo) {
    int applied = 0;
    controller_->onApplied += [&applied](curvy::SettingsController&) {
        ++applied;
        return newui::SyncReturn::Handled;
    };
    curvy::Settings changed;
    changed.theme = curvy::Settings::ThemeChoice::Light;
    changed.spaceTapMs = 321;
    controller_->apply(changed);
    EXPECT_EQ(applied, 1);
    EXPECT_EQ(own_.spaceTapMs, 321);
    EXPECT_FALSE(curvy::Theme::current().isDark);
    controller_->setDarkTheme(true);
}

TEST_F(SettingsControllerTest, theWindowFollowsAppliedSettings) {
    curvy::SettingsController* controller = windows();
    ASSERT_NE(nullptr, controller);
    window().newDocument("Settings", 612.0f, 792.0f);
    curvy::Settings changed = settings_;
    changed.rulersVisible = !window().canvas().rulersVisible();
    controller->apply(changed);
    EXPECT_EQ(window().canvas().rulersVisible(), changed.rulersVisible);
}

TEST_F(SettingsControllerTest, theUiTextSizeScalesTheLoadedViewsLiveAndBack) {
    curvy::SettingsController* controller = windows();
    ASSERT_NE(nullptr, controller);
    newui::View* hint = frame_.rootView().findView("hintKeys");
    ASSERT_NE(nullptr, hint);
    const float medium = hint->style().resolvedFont().size();
    curvy::Settings changed = settings_;
    changed.uiTextSize = curvy::Settings::UiTextSize::Large;
    controller->apply(changed);
    EXPECT_FLOAT_EQ(newui::FontManager::uiScale(), 1.15f);
    EXPECT_GT(hint->style().resolvedFont().size(), medium);
    changed.uiTextSize = curvy::Settings::UiTextSize::Small;
    controller->apply(changed);
    EXPECT_FLOAT_EQ(newui::FontManager::uiScale(), 0.9f);
    changed.uiTextSize = curvy::Settings::UiTextSize::Medium;
    controller->apply(changed);   // what Cancel in the dialog does: the original settings again
    EXPECT_FLOAT_EQ(hint->style().resolvedFont().size(), medium);
}

TEST_F(SettingsControllerTest, aTextSizeAScriptSetsIsKeptInTheSettingsAndSaved) {
    controller_->setPath(file_.u8string());
    newui::FontManager::setUiScale(curvy::Settings::uiScale(curvy::Settings::UiTextSize::Large));   // what curvy.set_ui_text_size does
    EXPECT_EQ(own_.uiTextSize, curvy::Settings::UiTextSize::Large);
    EXPECT_EQ(curvy::Settings::load(file_.u8string()).uiTextSize, curvy::Settings::UiTextSize::Large);
    newui::FontManager::setUiScale(1.0f);
    EXPECT_EQ(own_.uiTextSize, curvy::Settings::UiTextSize::Medium);
}

TEST_F(SettingsControllerTest, savingTheWindowAsksForUnreportedStateAndKeepsThePlacement) {
    int saving = 0;
    controller_->onSavingWindow += [&saving](curvy::SettingsController&) {
        ++saving;
        return newui::SyncReturn::Handled;
    };
    controller_->saveWindow();
    EXPECT_EQ(saving, 1);
    EXPECT_TRUE(own_.window.known());
}
