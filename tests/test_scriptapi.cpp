#include "curvy/scripting/scriptconsole.h"
#include "pythonconsole.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

namespace {

    std::string readText(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::string normalized;
        normalized.reserve(text.size());
        for (char c : text) {
            if (c != '\r') {
                normalized += c;
            }
        }
        return normalized;
    }

    std::string pythonPath(const std::filesystem::path& path) {
        std::string text = path.generic_u8string();
        return "r'" + text + "'";
    }

}

// The whole `curvy` module, dumped by tools/dumpPythonApi.py, against tests/data/curvyPythonApi.txt. A change to the Python API updates
// the snapshot on purpose, in the same commit: run curvyTests with CURVY_UPDATE_PYTHON_API=1 and look at the snapshot's diff.
TEST(ScriptApiTest, theCurvyModuleMatchesItsSnapshot) {
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path();
    const std::filesystem::path tool = root / "tools" / "dumpPythonApi.py";
    const std::filesystem::path snapshot = root / "tests" / "data" / "curvyPythonApi.txt";
    const std::filesystem::path actual = std::filesystem::temp_directory_path() / "curvyPythonApi.actual.txt";
    ASSERT_TRUE(std::filesystem::exists(tool)) << tool.u8string();

    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "import curvy\n"
        "_api = {}\n"
        "exec(open(" + pythonPath(tool) + ", encoding='utf-8').read(), _api)\n"
        "with open(" + pythonPath(actual) + ", 'w', encoding='utf-8', newline='\\n') as _f:\n"
        "    _f.write(_api['dump_api'](curvy))\n",
        nullptr);
    ASSERT_TRUE(result.ok) << result.error;
    const std::string now = readText(actual);
    ASSERT_GT(now.size(), 1000u);

    const char* update = std::getenv("CURVY_UPDATE_PYTHON_API");
    if (update != nullptr && std::string(update) == "1") {
        std::filesystem::create_directories(snapshot.parent_path());
        std::ofstream(snapshot, std::ios::binary) << now;
        GTEST_SKIP() << "wrote " << snapshot.u8string();
    }
    ASSERT_TRUE(std::filesystem::exists(snapshot)) << "no snapshot: run with CURVY_UPDATE_PYTHON_API=1 to write " << snapshot.u8string();
    const std::string expected = readText(snapshot);
    if (now == expected) {
        return;
    }
    std::istringstream a(expected), b(now);
    std::string lineA, lineB;
    int line = 0;
    while (true) {
        const bool moreA = static_cast<bool>(std::getline(a, lineA));
        const bool moreB = static_cast<bool>(std::getline(b, lineB));
        ++line;
        if (!moreA && !moreB) {
            break;
        }
        if (!moreA || !moreB || lineA != lineB) {
            ADD_FAILURE() << "the curvy Python API differs from " << snapshot.u8string() << " at line " << line << "\n  snapshot: "
                          << (moreA ? lineA : "(end)") << "\n  now:      " << (moreB ? lineB : "(end)") << "\nthe whole dump is "
                          << actual.u8string() << "; if the change is meant, rerun with CURVY_UPDATE_PYTHON_API=1";
            break;
        }
    }
}
