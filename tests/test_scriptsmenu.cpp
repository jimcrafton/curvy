#include "testsupport.h"

#include "curvy/ui/scripting/scriptingcontroller.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace {

    // A folder of its own per test, emptied first.
    std::filesystem::path freshFolder(const char* name) {
        const std::filesystem::path folder = curvytest::tempFile(name);
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder);
        return folder;
    }

    void write(const std::filesystem::path& file, const std::string& text) {
        std::ofstream out(file, std::ios::binary);
        out << text;
    }

    std::vector<std::string> texts(const std::vector<curvy::PanelMenuEntry>& entries) {
        std::vector<std::string> result;
        for (const curvy::PanelMenuEntry& entry : entries) {
            result.push_back(entry.separator ? std::string("-") : entry.text);
        }
        return result;
    }

}

TEST(ScriptsMenu, scriptsInListsOnlyPythonFilesByNameIgnoringCase) {
    const auto folder = freshFolder("curvy_scripts_list");
    write(folder / "beta.py", "");
    write(folder / "Alpha.PY", "");
    write(folder / "gamma.txt", "");
    write(folder / "delta.py.bak", "");
    std::filesystem::create_directories(folder / "sub.py");   // a folder called sub.py is not a script
    write(folder / "sub.py" / "inner.py", "");

    const auto files = curvy::scriptsIn(folder);
    ASSERT_EQ(files.size(), 2u);
    EXPECT_EQ(files[0].name, "Alpha");
    EXPECT_EQ(files[1].name, "beta");
    EXPECT_EQ(files[1].path, folder / "beta.py");
    EXPECT_FALSE(files[0].sample);
    EXPECT_TRUE(curvy::scriptsIn(folder, true)[0].sample);
    std::filesystem::remove_all(folder);
}

TEST(ScriptsMenu, aMissingFolderHasNoScripts) {
    EXPECT_TRUE(curvy::scriptsIn(curvytest::tempFile("curvy_scripts_nowhere_at_all")).empty());
}

TEST(ScriptsMenu, theMenuListsYourScriptsThenTheSamples) {
    const auto own = freshFolder("curvy_scripts_own");
    const auto samples = freshFolder("curvy_scripts_samples");
    write(own / "tidy.py", "");
    write(own / "batch.py", "");
    write(samples / "circles.py", "");

    const auto entries = curvy::scriptsMenuEntries(own, samples, nullptr);
    EXPECT_EQ(texts(entries), (std::vector<std::string>{"batch", "tidy", "-", "circles (sample)"}));
    std::filesystem::remove_all(own);
    std::filesystem::remove_all(samples);
}

TEST(ScriptsMenu, withoutScriptsOfYourOwnOneLineSaysSoAndDoesNothing) {
    const auto own = freshFolder("curvy_scripts_none");
    const auto entries = curvy::scriptsMenuEntries(own, curvytest::tempFile("curvy_scripts_no_samples"), nullptr);
    EXPECT_EQ(texts(entries), (std::vector<std::string>{"No scripts in your scripts folder yet"}));
    EXPECT_FALSE(static_cast<bool>(entries[0].run));
    std::filesystem::remove_all(own);
}

TEST(ScriptsMenu, aLineRunsItsScript) {
    const auto own = freshFolder("curvy_scripts_run");
    const auto samples = freshFolder("curvy_scripts_run_samples");
    write(own / "mine.py", "");
    write(samples / "demo.py", "");

    std::vector<std::string> ran;
    std::vector<bool> samplesRan;
    const auto entries = curvy::scriptsMenuEntries(own, samples, [&](const curvy::ScriptFile& file) {
        ran.push_back(file.name);
        samplesRan.push_back(file.sample);
    });
    entries[0].run();
    entries[2].run();
    EXPECT_EQ(ran, (std::vector<std::string>{"mine", "demo"}));
    EXPECT_EQ(samplesRan, (std::vector<bool>{false, true}));
    std::filesystem::remove_all(own);
    std::filesystem::remove_all(samples);
}

TEST(ScriptsMenu, readScriptDropsAByteOrderMarkAndReportsAMissingFile) {
    const auto folder = freshFolder("curvy_scripts_read");
    write(folder / "bom.py", "\xEF\xBB\xBF" "print(1)\n");
    write(folder / "plain.py", "print(2)\n");
    std::string code;
    ASSERT_TRUE(curvy::readScript(folder / "bom.py", code));
    EXPECT_EQ(code, "print(1)\n");
    ASSERT_TRUE(curvy::readScript(folder / "plain.py", code));
    EXPECT_EQ(code, "print(2)\n");
    EXPECT_FALSE(curvy::readScript(folder / "missing.py", code));
    std::filesystem::remove_all(folder);
}

namespace {

    class ScriptsMenuWindow : public curvytest::WorkspaceTest {
    protected:
        const curvy::PanelMenuEntry* line(const std::vector<curvy::PanelMenuEntry>& entries, const std::string& text) {
            for (const curvy::PanelMenuEntry& entry : entries) {
                if (entry.text == text) {
                    return &entry;
                }
            }
            return nullptr;
        }
    };

}

TEST_F(ScriptsMenuWindow, theMenuEndsWithTheScriptCommands) {
    const auto entries = window().scriptsMenuEntries();
    ASSERT_GE(entries.size(), 3u);
    EXPECT_EQ("Open scripts folder", entries.back().text);
    EXPECT_EQ("script.openFolder", entries.back().command);
    const curvy::PanelMenuEntry* run = line(entries, "Run script...");
    ASSERT_NE(nullptr, run);
    EXPECT_EQ("script.run", run->command);
    if (window().commandWired("panels.pyeditor")) {
        const curvy::PanelMenuEntry* editor = line(entries, "Script editor");
        const curvy::PanelMenuEntry* console = line(entries, "Console");
        ASSERT_NE(nullptr, editor);
        ASSERT_NE(nullptr, console);
        EXPECT_EQ(window().panels().panelShown("pyeditor"), editor->checked);
        window().runCommand("panels.pyconsole");
        EXPECT_EQ(window().panels().panelShown("pyconsole"), line(window().scriptsMenuEntries(), "Console")->checked);
    }
}

TEST_F(ScriptsMenuWindow, theRecentScriptsComeFirst) {
    settings_.recentScripts = {"C:/nowhere/newer.py", "C:/nowhere/older.py"};
    const auto entries = window().scriptsMenuEntries();
    ASSERT_GE(entries.size(), 3u);
    EXPECT_EQ("newer (recent)", entries[0].text);
    EXPECT_EQ("older (recent)", entries[1].text);
    EXPECT_TRUE(entries[2].separator);
    EXPECT_TRUE(entries[0].command.empty()) << "a script file, not a command";
}
