#include "testsupport.h"

#include "curvy/ui/workspace/ringdesigner.h"

#include <newui/bundle.h>

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

    // Points the bundle at a folder whose Resources/ringDesigner.newui is a plain SubView with none of the designer's controls.
    class RingDesignerResourcesTest : public ::testing::Test {
    protected:
        void SetUp() override {
            curvytest::registerReflection();
            folder_ = curvytest::tempFile(("curvyRingDesigner" + std::to_string(::GetCurrentProcessId())).c_str());
            std::filesystem::create_directories(folder_ / "Resources");
            std::ofstream(folder_ / "Resources" / "ringDesigner.newui") << "{\n  type: \"SubView\",\n  name: \"ringDesigner\",\n  visible: true\n}\n";
            newui::Bundle::instance().setExecutableDirOverride(folder_.string());
        }

        void TearDown() override {
            newui::Bundle::instance().setExecutableDirOverride("");
            std::error_code ignored;
            std::filesystem::remove_all(folder_, ignored);
        }

        std::filesystem::path folder_;
    };

}

TEST_F(RingDesignerResourcesTest, aDesignerFileWithoutItsControlsThrows) {
    curvy::CommandRegistry commands;
    newui::View* stripped = newui::Bundle::instance().loadView("ringDesigner");
    ASSERT_NE(stripped, nullptr) << "the stripped file loads";
    stripped->free();
    try {
        new curvy::RingDesigner(commands);
        FAIL() << "the constructor must throw";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("missing a list"), std::string::npos) << error.what();
    }
}
