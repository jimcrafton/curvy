#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>

namespace {

    std::filesystem::path sourceDir() { return std::filesystem::path(__FILE__).parent_path().parent_path(); }

    std::string read(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    std::set<std::string> namesIn(const std::string& text, const std::regex& pattern) {
        std::set<std::string> names;
        for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
            names.insert((*it)[1].str());
        }
        return names;
    }

    // docs/third-party-notices.md without what follows its tables.
    std::string tables() {
        std::string text = read(sourceDir() / "docs" / "third-party-notices.md");
        std::string rows;
        for (std::size_t at = 0; at < text.size();) {
            const std::size_t end = std::min(text.find('\n', at), text.size());
            if (text[at] == '|') {
                rows += text.substr(at, end - at) + "\n";
            }
            at = end + 1;
        }
        return rows;
    }

    TEST(ThirdPartyNoticesTest, everyLibraryFolderIsListed) {
        const std::string rows = tables();
        ASSERT_FALSE(rows.empty());
        for (const std::string& module : {std::string("newui"), std::string("jitnodes")}) {
            const std::string parent = "3rdparty/" + module + "/3rdparty";
            std::size_t folders = 0;
            for (const auto& entry : std::filesystem::directory_iterator(sourceDir() / parent)) {
                const std::string name = entry.path().filename().string();
                if (!entry.is_directory() || name == "googletest") {
                    continue;
                }
                ++folders;
                EXPECT_NE(rows.find("`" + parent + "/" + name + "`"), std::string::npos)
                    << parent << "/" << name << " has no row in docs/third-party-notices.md";
            }
            EXPECT_GT(folders, 2u) << parent;
        }
    }

    TEST(ThirdPartyNoticesTest, theLicenceFilesListedAreTheOnesInstalled) {
        const std::string cmake = read(sourceDir() / "cmake" / "python.cmake");
        EXPECT_EQ(namesIn(tables(), std::regex("`([A-Za-z0-9]+-[A-Za-z]+\\.txt)`")), namesIn(cmake, std::regex("DESTINATION licenses RENAME ([^)\\s]+)\\)")));
        const std::set<std::string> sources = namesIn(cmake, std::regex("install\\(FILES \\$\\{libraries\\}/(\\S+) DESTINATION licenses"));
        EXPECT_GE(sources.size(), 10u);
        for (const std::string& file : sources) {
            EXPECT_TRUE(std::filesystem::exists(sourceDir() / "3rdparty" / "newui" / "3rdparty" / file)) << file;
        }
    }

    // NEWUI_BLEND2D_DIR and NEWUI_ASMJIT_DIR can be folders outside 3rdparty: the same libraries, with the same notice.
    TEST(ThirdPartyNoticesTest, theBlend2dAndAsmJitBuiltAreListedWhereverTheyAre) {
        const std::string cmake = read(sourceDir() / "cmake" / "python.cmake");
        const std::string rows = tables();
        const struct {
            const char* variable;
            const char* folder;
            const char* header;
            const char* row;
            const char* licence;
        } libraries[] = {{"NEWUI_BLEND2D_DIR", NEWUI_BLEND2D_DIR, "blend2d/blend2d.h", "| Blend2D (", "blend2d-LICENSE.txt"},
                         {"NEWUI_ASMJIT_DIR", NEWUI_ASMJIT_DIR, "asmjit/asmjit.h", "| AsmJit (", "asmjit-LICENSE.txt"}};
        for (const auto& library : libraries) {
            const std::filesystem::path folder = std::filesystem::u8path(library.folder);
            EXPECT_TRUE(std::filesystem::exists(folder / library.header)) << library.folder;
            EXPECT_NE(read(folder / "LICENSE.md").find("This software is provided 'as-is'"), std::string::npos) << library.folder;
            EXPECT_NE(rows.find(library.row), std::string::npos) << library.row;
            EXPECT_NE(cmake.find("install(FILES ${" + std::string(library.variable) + "}/LICENSE.md DESTINATION licenses RENAME " + library.licence + ")"),
                      std::string::npos)
                << library.variable;
        }
    }

}
