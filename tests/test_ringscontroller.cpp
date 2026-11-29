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
