#include "curvy/services/keymap.h"
#include "curvy/services/settings.h"
#include "curvy/document/userassetlibrary.h"

#include <newui/utils.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include <windows.h>

namespace {

    // Every test runs against an empty data folder of its own, so nothing of the user's (input assets, assets, scripts, keymap) is read
    // or written. The window seeds it with the shipped files.
    class PrivateDataFolder : public ::testing::Environment {
    public:
        void SetUp() override {
            folder_ = std::filesystem::temp_directory_path() / ("curvyTests-" + std::to_string(::GetCurrentProcessId()));
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            curvy::Settings::setDataFolder(folder_.u8string());
        }

        void TearDown() override {
            curvy::Settings::setDataFolder(std::string());
            std::error_code ignored;   // a file still held open must not fail the run
            std::filesystem::remove_all(folder_, ignored);
        }

    private:
        std::filesystem::path folder_;
    };

    ::testing::Environment* const privateDataFolder = ::testing::AddGlobalTestEnvironment(new PrivateDataFolder());

}

TEST(UserFolderTest, theTestsNeverUseTheUsersDataFolder) {
    const std::string own = newui::SpecialFolders::localAppData() + "/curvy";
    EXPECT_NE(own, curvy::Settings::dataFolder());
    EXPECT_EQ(curvy::Settings::dataFolder() + "/settings.json5", curvy::Settings::defaultPath());
    EXPECT_EQ(curvy::Settings::dataFolder() + "/keymap.json5", curvy::KeyMap::defaultPath());
    const std::filesystem::path assets = curvy::UserAssetLibrary::userFolder(curvy::Settings::defaultPath());
    EXPECT_EQ(std::filesystem::u8path(curvy::Settings::dataFolder()) / "library" / "assets", assets);
}
