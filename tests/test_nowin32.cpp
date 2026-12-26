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
            "_tool = runpy.run_path(_root + '/tools/checkNoWin32.py')\n" + body,
            nullptr);
        return result.ok ? std::string() : result.error;
    }

}

// Win32 stays inside newui (CLAUDE.md, "Editor UI").
TEST(NoWin32Test, curvysSourcesHaveNone) {
    EXPECT_EQ(runTool("_files, _problems = _tool['problemsUnder'](_root)\n"
                      "assert _files > 300, _files\n"
                      "assert not _problems, '\\n'.join(_problems)\n"),
        "");
}

TEST(NoWin32Test, theCheckTellsWin32FromTheRest) {
    EXPECT_EQ(runTool("_wrong = _tool['selfTest'](_tool['readWideNames'](_root))\n"
                      "assert not _wrong, _wrong\n"),
        "");
}
