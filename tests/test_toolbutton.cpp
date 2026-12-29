#include "curvy/ui/tools/tool.h"
#include "curvy/ui/tools/toolbox.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/controls.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

    class ToolButtonTest : public curvytest::WorkspaceTest {
    protected:
        void open() {
            window().newDocument("Tool button", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        std::vector<std::string> lines() {
            std::vector<std::string> result;
            for (const curvy::PanelMenuEntry& entry : window().toolMenuEntries()) {
                result.push_back(entry.separator ? "-" : entry.text);
            }
            return result;
        }

        const curvy::PanelMenuEntry* line(const std::string& text) {
            entries_ = window().toolMenuEntries();
            for (const curvy::PanelMenuEntry& entry : entries_) {
                if (entry.text == text) {
                    return &entry;
                }
            }
            return nullptr;
        }

        std::vector<curvy::PanelMenuEntry> entries_;
    };

    class ToolUsageFileTest : public curvytest::WorkspaceTest {
    protected:
        std::string settingsPath() const override { return file_.u8string(); }
        void TearDown() override {
            WorkspaceTest::TearDown();
            std::filesystem::remove(file_);
        }

        std::string fileText() const {
            std::ifstream in(file_, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }

        const std::filesystem::path file_ = curvytest::tempFile("curvyToolUsage.json5");
    };

}

TEST_F(ToolUsageFileTest, aToolChangeWritesNothingAndTheNextSettingsSaveHasTheCount) {
    window().newDocument("Usage", 612.0f, 792.0f);
    std::filesystem::remove(file_);
    window().tools().setCurrent("paintbrush");
    window().tools().setCurrent("select");
    EXPECT_FALSE(std::filesystem::exists(file_)) << "no disk write per tool change";
    window().saveSettings();
    EXPECT_NE(std::string::npos, fileText().find("paintbrush")) << fileText();
}

TEST_F(ToolButtonTest, itShowsTheCurrentToolsIconAndNameAndIsAsWideAsTheName) {
    open();
    newui::ToolbarButton& button = window().toolButton();
    EXPECT_EQ("Select", button.text());
    EXPECT_EQ("icons/tool-select.svg", button.icon());
    const float selectWidth = button.bounds().width();

    window().tools().setCurrent("paintbrush");
    frame_.rootView().updateLayout();
    EXPECT_EQ("Paintbrush", button.text());
    EXPECT_EQ("icons/tool-paintbrush.svg", button.icon());
    EXPECT_GT(button.bounds().width(), selectWidth) << "a longer name, a wider button";

    window().tools().setCurrent("traceLine");
    EXPECT_EQ("", button.icon()) << "the trace tools have no icon";
    EXPECT_FALSE(button.text().empty());
}

TEST_F(ToolButtonTest, everyChoiceOfAToolIsCountedInTheSettings) {
    open();
    window().tools().setCurrent("pencil");
    window().tools().setCurrent("select");
    window().tools().setCurrent("pencil");
    EXPECT_EQ("pencil", window().settings().mostUsedTools(1).front());
    EXPECT_NEAR(1.0 + 1.0 * curvy::Settings::kToolUsageDecay, window().settings().toolUsage.at("pencil"), 1e-9);
}

TEST_F(ToolButtonTest, beforeThereIsAHabitTheMenuListsTheBuiltToolsInTheToolboxsOrder) {
    open();
    EXPECT_EQ((std::vector<std::string>{"Select", "Dimension", "Direct Select", "Rectangle", "Ellipse", "-", "All tools..."}), lines());
    EXPECT_TRUE(line("Select")->checked) << "the current tool is ticked";
    ASSERT_NE(line("Ellipse"), nullptr);
    EXPECT_FALSE(line("Ellipse")->checked);
    EXPECT_EQ("V", line("Select")->shortcut);
    EXPECT_EQ("tool.ellipse", line("Ellipse")->command);
}

TEST_F(ToolButtonTest, theMostUsedToolsComeFirstAndANotBuiltOneNeverShows) {
    open();
    for (int i = 0; i < 3; ++i) {
        window().tools().setCurrent("paintbrush");
        window().tools().setCurrent("traceLine");
    }
    window().settings().toolUsage["scissors"] = 50.0;   // a tool that is not built (as from an older settings file)
    const std::vector<std::string> shown = lines();
    ASSERT_GE(shown.size(), 4u);
    EXPECT_EQ("Trace line", shown[0]) << "used as often, but last: any tool counts, not only the toolbox's";
    EXPECT_EQ("Paintbrush", shown[1]);
    EXPECT_EQ(shown.end(), std::find(shown.begin(), shown.end(), "Scissors"));
    EXPECT_TRUE(line("Trace line")->checked);
}

TEST_F(ToolButtonTest, aMenuLineChoosesItsTool) {
    open();
    ASSERT_NE(nullptr, line("Ellipse"));
    line("Ellipse")->run();
    EXPECT_EQ("ellipse", window().tools().current()->id());
    EXPECT_EQ("Ellipse", window().toolButton().text());
}

TEST_F(ToolButtonTest, theToolIconsAreTheToolboxs) {
    EXPECT_EQ("icons/tool-pencil.svg", curvy::toolIcon("tool.pencil"));
    EXPECT_EQ("icons/tool-dimension.svg", curvy::toolIcon("tool.dimension"));
    EXPECT_EQ("", curvy::toolIcon("tool.traceLine"));
}
