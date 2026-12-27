#include "curvy/ui/graph/graphcontroller.h"
#include "pythonconsole.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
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
    EXPECT_FALSE(controller().menu().commandEnabled("file.exportEps"));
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
    // As in the app, where the console (and with it the python node type) exists before the add-node commands are registered.
    curvytest::sharedConsole();
    window().graphController().registerAddNodeCommands(window().commandsController());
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

namespace {

    // A window with a settings file, so the user's rings.json5 beside it is read and written. It starts with an override of the New ring.
    class RingsOverridesTest : public RingsControllerTest {
    protected:
        void SetUp() override {
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            std::ofstream(folder_ / "rings.json5") << R"({ version: 1, rings: [ { id: "ring.new", title: "Fresh", slots: [ { index: 0, label: "Mine", key: "M", command: "view.fitPage" } ] } ] })";
            RingsControllerTest::SetUp();
        }

        void TearDown() override {
            RingsControllerTest::TearDown();
            std::filesystem::remove_all(folder_);
        }

        std::string settingsPath() const override {
            return (folder_ / "settings.json5").u8string();
        }

        const std::filesystem::path folder_ = curvytest::tempFile("curvyRingsOverrides");
    };

}

TEST_F(RingsOverridesTest, theUsersRingFileIsReadOverTheShippedOne) {
    const curvy::RadialRing* ring = controller().rings().find("ring.new");
    ASSERT_NE(ring, nullptr);
    EXPECT_EQ(ring->title, "Fresh");
    EXPECT_EQ(ring->slots[0].command, "view.fitPage");
    EXPECT_EQ(ring->slots[1].command, controller().rings().findDefault("ring.new")->slots[1].command);
    EXPECT_EQ(openedRing(), "Fresh");
}

TEST_F(RingsOverridesTest, aChangeIsSavedAndResetAllRemovesTheFile) {
    EXPECT_EQ(controller().ringSet().setSlot("ring.create", 0, curvy::RadialSlot{"Fit", "F", "view.fitPage"}), "");
    controller().ringsChanged();
    std::ifstream saved(folder_ / "rings.json5");
    const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
    saved.close();
    EXPECT_NE(text.find("ring.create"), std::string::npos);
    EXPECT_NE(text.find("ring.new"), std::string::npos);
    window().runCommand("rings.resetAll");
    EXPECT_EQ(said(), "Ring menus reset");
    EXPECT_FALSE(std::filesystem::exists(folder_ / "rings.json5"));
    EXPECT_EQ(controller().rings().find("ring.new")->title, controller().rings().findDefault("ring.new")->title);
}

TEST_F(RingsOverridesTest, aRingOfYourOwnGetsItsCommandAndLosesItWhenRemoved) {
    curvy::RadialRing ring;
    ring.id = "ring.mine";
    ring.title = "Mine";
    ring.slots = {curvy::RadialSlot{"Fit", "F", "view.fitPage"}};
    ASSERT_EQ(controller().ringSet().addRing(ring), "");
    int heard = 0;
    const newui::ScopedConnection watch = controller().onRingsChanged.add([&heard](curvy::RingsController&) {
        ++heard;
        return newui::SyncReturn::Handled;
    });
    controller().ringsChanged();
    EXPECT_EQ(heard, 1);
    ASSERT_TRUE(window().commands().has("ring.mine"));
    window().runCommand("ring.mine");
    EXPECT_TRUE(controller().menu().isOpen());
    EXPECT_EQ(controller().menu().ring().title, "Mine");
    controller().menu().close();
    ASSERT_EQ(controller().ringSet().removeRing("ring.mine"), "");
    controller().ringsChanged();
    EXPECT_FALSE(window().commands().has("ring.mine"));
    EXPECT_TRUE(window().commands().has("ring.new"));
}

TEST_F(RingsOverridesTest, theDesignerEditsADraftThatSaveMakesTheRingsInUse) {
    window().runCommand("rings.designer");
    curvy::RingDesigner* designer = controller().designer();
    ASSERT_NE(designer, nullptr);
    ASSERT_NE(controller().designerFrame(), nullptr);
    EXPECT_TRUE(controller().designerFrame()->isVisible());
    const newui::Rect owner = frame_.windowRect();
    const newui::Rect placed = controller().designerFrame()->windowRect();
    ASSERT_FALSE(owner.empty());
    EXPECT_FLOAT_EQ(placed.left(), owner.left() + 60.0f) << "it opens down and to the right of the main window";
    EXPECT_FLOAT_EQ(placed.top(), owner.top() + 60.0f);
    EXPECT_TRUE(designer->isVisible()) << "a SubView starts hidden";
    EXPECT_GT(designer->bounds().size().width, 0.0f) << "it fills the window from the start";
    EXPECT_GT(designer->preview().bounds().size().width, 0.0f) << "the ring preview fills its place from the start";
    curvy::RingDesignModel& model = designer->model();
    model.selectRing("ring.create");
    ASSERT_EQ(model.selectedRing(), "ring.create");
    EXPECT_TRUE(designer->preview().designing());

    designer->setSearch("fit artboard");
    model.selectSlot(0);
    const std::vector<std::string>& listed = designer->listedCommands();
    const auto fit = std::find(listed.begin(), listed.end(), "view.fitPage");
    ASSERT_NE(fit, listed.end());
    ASSERT_EQ(designer->putListedCommand(std::size_t(fit - listed.begin())), "");
    EXPECT_EQ(model.ring()->slots[0].command, "view.fitPage");
    EXPECT_NE(controller().rings().find("ring.create")->slots[0].command, "view.fitPage") << "nothing is live before Save";
    EXPECT_TRUE(model.unsaved());

    controller().saveDesign();
    EXPECT_FALSE(model.unsaved());
    EXPECT_EQ(controller().rings().find("ring.create")->slots[0].command, "view.fitPage");
    curvy::RingSet reread;
    reread.load((curvy::executableDirectory() / "Resources" / "rings.json5").u8string());
    reread.loadOverrides((folder_ / "rings.json5").u8string());
    EXPECT_EQ(reread.find("ring.create")->slots[0].command, "view.fitPage");

    ASSERT_EQ(model.newRing(model.freeId("ring.mine"), "Mine"), "");
    controller().saveDesign();
    EXPECT_TRUE(window().commands().has("ring.mine"));
    window().runCommand("rings.resetAll");
    EXPECT_FALSE(window().commands().has("ring.mine"));
    EXPECT_EQ(model.draft().find("ring.mine"), nullptr) << "the designer follows a change made elsewhere when it holds nothing unsaved";
}

TEST_F(RingsControllerTest, theDesignerGroupsRingsSetsContextsAndTakesPreviewGestures) {
    window().runCommand("rings.designer");
    curvy::RingDesigner* designer = controller().designer();
    ASSERT_NE(designer, nullptr);
    curvy::RingDesignModel& model = designer->model();

    const std::vector<std::string>& listed = designer->listedRings();
    ASSERT_FALSE(listed.empty());
    EXPECT_EQ(listed.front(), "") << "the list starts with a context heading";
    EXPECT_NE(std::find(listed.begin(), listed.end(), "ring.view"), listed.end()) << "sub-rings are listed";

    const std::vector<std::string>& contexts = curvy::RingSet::contexts();
    const std::size_t page = std::size_t(std::find(contexts.begin(), contexts.end(), "page") - contexts.begin());
    designer->pickContext(page);
    designer->setContextRing("ring.document");
    EXPECT_EQ(model.draft().ringFor("page")->id, "ring.document");
    designer->resetContext();
    EXPECT_EQ(model.draft().ringFor("page")->id, "ring.create");

    model.selectRing("ring.document");
    const curvy::RadialRing* ring = model.ring();
    ASSERT_NE(ring, nullptr);
    int sub = -1;
    for (std::size_t i = 0; i < ring->slots.size() && sub < 0; ++i) {
        if (ring->slots[i].command.rfind("ring.", 0) == 0) {
            sub = int(i);
        }
    }
    ASSERT_GE(sub, 0) << "the Document ring opens other rings";
    const std::string opened = ring->slots[std::size_t(sub)].command;
    designer->preview().onDoubleClicked(designer->preview(), sub);
    EXPECT_EQ(model.selectedRing(), opened) << "a double click on a sub-ring slot goes to that ring";

    model.selectRing("ring.create");
    designer->preview().onDraggedOut(designer->preview(), 0);
    EXPECT_TRUE(model.ring()->slots[0].isGap()) << "a slot dragged out of the ring becomes a gap";
    EXPECT_EQ(model.ring()->slots.size(), controller().rings().find("ring.create")->slots.size()) << "the other slots keep their places";
}

TEST_F(RingsControllerTest, aSwitchThatIsOnIsCheckedInTheRing) {
    window().newDocument("Rings", 612.0f, 792.0f);
    window().runCommand("ring.view");
    ASSERT_TRUE(controller().menu().isOpen());
    const auto slotFor = [this](const std::string& command) {
        for (const curvy::RadialSlot& slot : controller().menu().ring().slots) {
            if (slot.command == command) {
                return slot;
            }
        }
        return curvy::RadialSlot();
    };
    const bool shown = window().settings().showDimensions;
    EXPECT_EQ(slotFor("view.toggleDimensions").checked, shown);
    controller().menu().close();
    window().runCommand("view.toggleDimensions");
    window().runCommand("ring.view");
    EXPECT_EQ(slotFor("view.toggleDimensions").checked, !shown);
    EXPECT_FALSE(slotFor("view.fitPage").checked);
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
