#include "testsupport.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    class RingsControllerTest : public curvytest::WorkspaceTest {
    protected:
        curvy::RingsController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::RingsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no RingsController");
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        std::string openedRing() {
            controller().openRing(false);
            return controller().menu().isOpen() ? controller().menu().ring().title : std::string();
        }
    };

}

TEST_F(RingsControllerTest, theRingFollowsWhatIsOnShow) {
    EXPECT_EQ(openedRing(), "New");
    controller().menu().close();
    window().newDocument("Rings", 612.0f, 792.0f);
    frame_.rootView().updateLayout();
    const newui::Rect client = window().canvas().getClientBounds();
    window().canvas().setZoom(1.0f);
    window().canvas().setPan(client.width() * 0.5f - 306.0f, client.height() * 0.5f - 396.0f);   // nothing has painted, so centre it here
    EXPECT_EQ(openedRing(), "Create") << "the middle of the canvas is on the page";
    controller().menu().close();
    window().runCommand("tool.traceLine");
    EXPECT_EQ(openedRing(), "Trace");
}

TEST_F(RingsControllerTest, theGraphNeedsASelectedNode) {
    window().newDocument("Rings", 612.0f, 792.0f);
    window().showGraph(true);
    window().graph().selectionModel().clear();
    EXPECT_EQ(openedRing(), "");
    EXPECT_EQ(said(), "Select a node first");
}

TEST_F(RingsControllerTest, escapeAndSpaceCloseTheRingAndHandTheKeyboardBack) {
    int refocused = 0;
    for (const std::uint32_t vk : {newui::vkEscape, newui::vkSpaceBar}) {
        controller().openRing(false);
        controller().handleKey(vk, false, [&refocused]() { ++refocused; });
        EXPECT_FALSE(controller().menu().isOpen());
        EXPECT_EQ(said(), "Ring closed");
    }
    EXPECT_EQ(refocused, 2);
}

TEST_F(RingsControllerTest, aSlotThatCannotRunIsRefused) {
    EXPECT_FALSE(controller().menu().commandEnabled("tool.rect"));
    EXPECT_TRUE(controller().menu().commandEnabled("ring.view"));
}

TEST_F(RingsControllerTest, theControllerOwnsTheMenuTheCanvasShows) {
    EXPECT_EQ(controller().menu().owner(), &controller());
    EXPECT_EQ(controller().menu().parent(), static_cast<newui::View*>(&window().canvas()));
}

TEST_F(RingsControllerTest, namesTheKeysTheSlotsUse) {
    EXPECT_EQ(curvy::RingsController::keyName(newui::vkLetterA), "A");
    EXPECT_EQ(curvy::RingsController::keyName(newui::vkNumber3), "3");
    EXPECT_EQ(curvy::RingsController::keyName(newui::vkTab), "");
}

TEST_F(RingsControllerTest, theShippedRingsNameOnlyRegisteredCommands) {
    for (const curvy::RingSet::Problem& problem : controller().rings().check(window().commands())) {
        EXPECT_TRUE(problem.warning) << problem.ring << ": " << problem.message;
    }
    EXPECT_TRUE(window().commands().has("ring.node"));
    EXPECT_TRUE(window().commands().has("ring.timelineRows"));
}

TEST_F(RingsControllerTest, aGapIsNeitherDrawnAsASlotNorChosen) {
    std::vector<std::string> ran;
    curvy::RadialMenu& menu = controller().menu();
    menu.close();
    const newui::ScopedConnection watch = menu.onCommand.add([&ran](curvy::RadialMenu&, const std::string& command) {
        ran.push_back(command);
        return newui::SyncReturn::Handled;
    });
    curvy::RadialRing ring;
    ring.title = "Gaps";
    ring.slots = {curvy::RadialSlot(), {"Fit", "F", "view.fitPage"}};
    const newui::Point center(400.0f, 400.0f);
    menu.setBounds(newui::Rect(0.0f, 0.0f, 800.0f, 800.0f));
    menu.open(ring, center, false);
    const newui::Point gap = curvy::radiallayout::slotCenter(0, 2);
    menu.onMouseDown(menu, newui::Point(center.x + gap.x, center.y + gap.y), 1, 0);
    EXPECT_TRUE(menu.isOpen()) << "a tap on a gap leaves the ring open";
    EXPECT_TRUE(ran.empty());
    EXPECT_TRUE(menu.handleKey("F"));
    EXPECT_EQ(ran, std::vector<std::string>{"view.fitPage"});
}

TEST_F(RingsControllerTest, readingTheRingsAgainKeepsThem) {
    const std::size_t count = controller().rings().rings().size();
    window().runCommand("rings.reload");
    EXPECT_EQ(controller().rings().rings().size(), count);
    EXPECT_EQ(said(), "Rings read again");
}

// The command palette and the Keyboard page list the commands in the order they were added, whoever adds them.
TEST_F(RingsControllerTest, theCommandsKeepTheirOrder) {
    const std::vector<std::string> expected = {
        "file.open", "new.square", "ring.new", "ring.traceLayer", "view.fitPage", "text.redo", "edit.selectAll", "app.commandPalette",
        "view.theme", "view.toggleRulers", "view.renderer", "view.toggleGuides", "view.resetRulerOrigin", "select.by", "tool.select",
        "options.traceImage", "view.toggleTrace", "trace.placeImage", "snap.toggle", "options.snap", "graph.display", "view.timeline"};
    std::vector<std::string> ids;
    for (const curvy::CommandRegistry::Entry& entry : window().commands().all()) {
        ids.push_back(entry.id);
    }
    auto last = ids.begin();
    for (const std::string& id : expected) {
        const auto found = std::find(last, ids.end(), id);
        ASSERT_NE(found, ids.end()) << id << " is missing or out of order";
        last = found + 1;
    }
}
