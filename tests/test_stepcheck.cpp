#include "curvy/scripting/scriptconsole.h"
#include "pythonconsole.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {

    curvy::ScriptResult selfTestOf(const std::string& tool) {
        const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path();
        return curvytest::sharedConsole().run(
            "import runpy\n"
            "_tool = runpy.run_path(r'" + root.generic_u8string() + "/tools/" + tool + "')\n"
            "_wrong = _tool['selfTest']()\n"
            "assert not _wrong, '\\n'.join(_wrong)\n",
            nullptr);
    }

}

// tools/stepCheck.py finds what a step left undone, in a small repository of its own (needs git).
TEST(StepCheckTest, itsFixturesAreJudgedAsTheyShouldBe) {
    const curvy::ScriptResult result = selfTestOf("stepCheck.py");
    EXPECT_TRUE(result.ok) << result.error;
}

// tools/runGuiTests.py reads what a GUI test file said, and which tests are marked; it starts no GUI test here.
TEST(RunGuiTestsTest, itsFixturesAreJudgedAsTheyShouldBe) {
    const curvy::ScriptResult result = selfTestOf("runGuiTests.py");
    EXPECT_TRUE(result.ok) << result.error;
}
