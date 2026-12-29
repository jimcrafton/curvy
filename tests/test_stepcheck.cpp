#include "curvy/scripting/scriptconsole.h"
#include "pythonconsole.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

// tools/stepCheck.py finds what a step left undone, in a small repository of its own (needs git).
TEST(StepCheckTest, itsFixturesAreJudgedAsTheyShouldBe) {
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path();
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "import runpy\n"
        "_tool = runpy.run_path(r'" + root.generic_u8string() + "/tools/stepCheck.py')\n"
        "_wrong = _tool['selfTest']()\n"
        "assert not _wrong, '\\n'.join(_wrong)\n",
        nullptr);
    EXPECT_TRUE(result.ok) << result.error;
}
