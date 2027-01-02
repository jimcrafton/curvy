#include "curvy/scripting/scriptconsole.h"
#include "pythonconsole.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {

    std::string runTool(const std::string& body) {
        const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path();
        const curvy::ScriptResult result = curvytest::sharedConsole().run(
            "import runpy\n"
            "_root = r'" + root.generic_u8string() + "'\n"
            "_tool = runpy.run_path(_root + '/tools/checkPrimitiveUses.py')\n" + body,
            nullptr);
        return result.ok ? std::string() : result.error;
    }

}

// Code reads a primitive's points through Geometry::primPoints and pointIndex (docs/indexed-primitives-plan.md, section 3).
TEST(PrimitiveUsesTest, noNewUseOfStartOrCount) {
    EXPECT_EQ(runTool("_files, _problems = _tool['problemsUnder'](_root)\n"
                      "assert _files > 500, _files\n"
                      "assert not _problems, '\\n'.join(_problems)\n"),
        "");
}

TEST(PrimitiveUsesTest, theCheckTellsPrimitivesFromTheRest) {
    EXPECT_EQ(runTool("_wrong = _tool['selfTest']()\n"
                      "assert not _wrong, _wrong\n"),
        "");
}
