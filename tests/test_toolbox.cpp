#include "curvy/ui/tools/toolbox.h"

#include "curvy/ui/tools/tool.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/rootview.h>
#include <newui/splitter.h>

#include <gtest/gtest.h>

namespace {

    class ToolboxTest : public curvytest::WorkspaceTest {
    protected:
        void open() {
            window().newDocument("Toolbox", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        // A real click: the window's own messages, as the mouse sends them.
        void click(newui::View& view) {
            const newui::Rect box = view.getClientBounds();
            const newui::Point at = view.mapTo(frame_.rootView(), newui::Point(box.left() + box.width() * 0.5f, box.top() + box.height() * 0.5f));
            const HWND target = newui::win32::toHWND(frame_.rootView().windowHandle());
            const LPARAM where = MAKELPARAM(int(at.x), int(at.y));
            ::SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, where);
            ::SendMessageW(target, WM_LBUTTONUP, 0, where);
        }

        std::vector<std::string> checked() {
            std::vector<std::string> result;
            for (const std::string& command : window().toolbox().commands()) {
                if (window().toolbox().button(command)->isChecked()) {
                    result.push_back(command);
                }
            }
            return result;
        }
    };

}

TEST_F(ToolboxTest, theLeftDockShowsTheToolboxByDefaultExactlyAsWideAsItAndItsDividerDoesNotDrag) {
    EXPECT_FALSE(curvy::Settings().docks[1].collapsed) << "a new settings file opens the left dock";
    newui::View* left = frame_.rootView().findView("leftArea");
    ASSERT_NE(left, nullptr);
    EXPECT_TRUE(left->isVisible());
    const float width = window().toolbox().preferredWidth();
    EXPECT_FLOAT_EQ(width, 72.0f);
    EXPECT_NEAR(left->bounds().width(), width, 0.5f);
    auto* splitter = dynamic_cast<newui::Splitter*>(frame_.rootView().findView("leftSplitter"));
    ASSERT_NE(splitter, nullptr);
    EXPECT_FALSE(splitter->isResizable());

    window().runCommand("view.toolbar");
    frame_.rootView().updateLayout();
    EXPECT_FALSE(left->isVisible()) << "it can still be hidden";
    window().runCommand("view.toolbar");
    frame_.rootView().updateLayout();
    EXPECT_NEAR(left->bounds().width(), width, 0.5f) << "and comes back at the toolbox's width";
}

TEST_F(ToolboxTest, everyButtonIsARegisteredToolCommandAndOnlyTheBuiltOnesTakeAClick) {
    const std::vector<std::string> commands = window().toolbox().commands();
    EXPECT_EQ(commands.size(), 25u);
    for (const std::string& command : commands) {
        const curvy::CommandRegistry::Entry* entry = window().commands().find(command);
        ASSERT_NE(entry, nullptr) << command << " is neither built nor planned";
        EXPECT_EQ(window().toolbox().button(command)->isEnabled(), !entry->planned) << command;
        EXPECT_FALSE(window().toolbox().button(command)->icon().empty()) << command;
    }
    for (const char* built : {"tool.select", "tool.dimension", "tool.rect", "tool.ellipse", "tool.polygon", "tool.star", "tool.line", "tool.pencil",
                              "tool.paintbrush", "tool.scatter", "tool.gradient"}) {
        EXPECT_TRUE(window().toolbox().button(built)->isEnabled()) << built;
    }
    for (const char* planned : {"tool.scissors", "tool.hand", "tool.zoom", "tool.shapeBuilder"}) {
        EXPECT_FALSE(window().toolbox().button(planned)->isEnabled()) << planned;
    }
}

TEST_F(ToolboxTest, aClickChoosesTheToolAndOnlyTheCurrentToolIsMarked) {
    open();
    EXPECT_EQ(checked(), std::vector<std::string>{"tool.select"});

    click(*window().toolbox().button("tool.pencil"));
    EXPECT_EQ(window().tools().current()->id(), "pencil");
    EXPECT_EQ(checked(), std::vector<std::string>{"tool.pencil"});

    click(*window().toolbox().button("tool.pencil"));
    EXPECT_EQ(checked(), std::vector<std::string>{"tool.pencil"}) << "a second click does not unmark the current tool";

    window().tools().setCurrent("dimension");   // as a key or a ring does
    EXPECT_EQ(checked(), std::vector<std::string>{"tool.dimension"});

    window().tools().setCurrent("traceLine");   // a tool the toolbox has no button for
    EXPECT_TRUE(checked().empty());
}

TEST_F(ToolboxTest, aPlannedToolTakesNoClickAndItsHintSaysItIsNotBuilt) {
    open();
    click(*window().toolbox().button("tool.scissors"));
    EXPECT_EQ(window().tools().current()->id(), "select");
    EXPECT_EQ(window().toolboxHint("tool.scissors"), "Scissors: not built yet");
    EXPECT_EQ(window().toolboxHint("tool.rect"), "Rectangle (R)");
    EXPECT_EQ(window().toolboxHint("tool.polygon"), "Polygon (Y)");
    EXPECT_EQ(window().toolboxHint("tool.star"), "Star (Shift+Y)");
    EXPECT_EQ(window().toolboxHint("tool.line"), "Line (\\)");
    EXPECT_EQ(window().toolboxHint("tool.select"), "Select tool (V)");
    EXPECT_EQ(window().toolboxHint("tool.paintbrush"), "Paintbrush (Shift+B)");
}

TEST_F(ToolboxTest, aRealPointerOnAPlannedToolSaysItIsNotBuilt) {
    open();
    newui::ToolbarButton& pen = *window().toolbox().button("tool.scissors");
    ASSERT_FALSE(pen.isEnabled());
    const newui::Rect box = pen.getClientBounds();
    const newui::Point at = pen.mapTo(frame_.rootView(), newui::Point(box.left() + box.width() * 0.5f, box.top() + box.height() * 0.5f));
    ::SendMessageW(newui::win32::toHWND(frame_.rootView().windowHandle()), WM_MOUSEMOVE, 0, MAKELPARAM(int(at.x), int(at.y)));
    EXPECT_EQ(window().workspace().hintKeys(), "Scissors: not built yet");
}

TEST_F(ToolboxTest, aToolRegisteredLaterLightsUpAndGoesDarkWhenItGoes) {
    open();
    newui::ToolbarButton& pen = *window().toolbox().button("tool.scissors");
    ASSERT_FALSE(pen.isEnabled());
    {
        TestOwner owner;
        window().commandsController().registry().replace(owner.component(), "tool.scissors", "Scissors", "Tools", [] {});
        EXPECT_TRUE(pen.isEnabled()) << "built where the planned one stood";
        EXPECT_EQ(window().toolboxHint("tool.scissors"), "Scissors");
    }
    EXPECT_FALSE(pen.isEnabled()) << "its owner went, and the command with it";
}

TEST_F(ToolboxTest, theHoverLineGoesWhenThePointerLeavesUnlessSomethingElseWasSaidSince) {
    curvy::Toolbox& toolbox = window().toolbox();
    newui::ToolbarButton& rect = *toolbox.button("tool.scissors");
    rect.onMouseEntered(rect, newui::Point(), 0, 0);
    EXPECT_EQ(window().workspace().hintKeys(), "Scissors: not built yet");
    rect.onMouseLeft(rect, newui::Point(), 0, 0);
    EXPECT_EQ(window().workspace().hintKeys(), "");

    rect.onMouseEntered(rect, newui::Point(), 0, 0);
    window().workspace().say("Saved");
    rect.onMouseLeft(rect, newui::Point(), 0, 0);
    EXPECT_EQ(window().workspace().hintKeys(), "Saved");
}
