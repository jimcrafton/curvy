#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/panels/documentpanel.h"
#include "curvy/ui/tools/artboardtool.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    // EX-22. A 200 x 100 artboard at the origin with a circle (radius 20) in its middle, seen at zoom 1 with room around it.
    class ArtboardToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Boards", 200.0f, 100.0f);
            frame_.rootView().updateLayout();
            canvas().setZoom(1.0f);
            canvas().setPan(150.0f, 150.0f);
            layer_ = document().addLayer();
            circle_ = document().addCircle(layer_, 100.0f, 50.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            first_ = document().activeArtboard();
            window().runCommand("tool.artboard");
        }

        template <typename T>
        T& component() {
            for (newui::Component* each : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<T*>(each)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no such controller");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::ArtboardTool& tool() { return static_cast<curvy::ArtboardTool&>(*window().tools().current()); }
        curvy::RingsController& rings() { return component<curvy::RingsController>(); }
        curvy::ArtboardList& list() { return window().documentPanel().artboards(); }
        newui::UndoStack& undo() { return document().undoStack(); }

        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        // A point on an artboard's name.
        newui::Point onName(const NodeRef& artboard) {
            const BLRect rect = document().artboard(artboard).rect;
            const newui::Point corner = at(rect.x, rect.y);
            return newui::Point(corner.x + 6.0f, corner.y - 8.0f);
        }
        void press(const newui::Point& p, std::uint32_t keys = 0) { window().pressed(pen_, p, newui::mbmLeftButton, keys); }
        void moveTo(const newui::Point& p, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), p, newui::mbmLeftButton, keys); }
        void release(const newui::Point& p, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), p, newui::mbmLeftButton, keys); }
        void drag(const newui::Point& from, const newui::Point& to, std::uint32_t keys = 0) {
            press(from, keys);
            moveTo(newui::Point((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f), keys);
            moveTo(to, keys);
            release(to, keys);
        }
        void click(const newui::Point& p, std::uint32_t keys = 0) {
            press(p, keys);
            release(p, keys);
        }
        void rest(const newui::Point& p) { component<curvy::CanvasInputController>().mouseMoved(p, 0, 0); }
        void expectRect(const NodeRef& ref, double x, double y, double w, double h) {
            const BLRect rect = document().artboard(ref).rect;
            EXPECT_NEAR(rect.x, x, 1e-3);
            EXPECT_NEAR(rect.y, y, 1e-3);
            EXPECT_NEAR(rect.w, w, 1e-3);
            EXPECT_NEAR(rect.h, h, 1e-3);
        }
        double circleX() {
            double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
            EXPECT_TRUE(document().itemsBox({document().itemOf(circle_)}, x0, y0, x1, y1));
            return (x0 + x1) * 0.5;
        }
        std::vector<std::string> labels() {
            std::vector<std::string> names;
            for (const NodeRef& ref : document().artboards()) {
                names.push_back(curvy::objectLabel(document().node(ref)));
            }
            return names;
        }
        std::string openedRing() {
            rings().openRing(false);
            const std::string id = rings().menu().isOpen() ? rings().menu().ring().id : std::string();
            rings().menu().handleEscape();
            return id;
        }

        newui::PenState pen_;
        NodeRef layer_;
        NodeRef circle_;
        NodeRef first_;
    };

}

TEST_F(ArtboardToolTest, aDragOnTheGreyMakesAnArtboardThatIsChosen) {
    ASSERT_EQ(tool().id(), "artboard");
    const std::size_t depth = undo().depth();
    drag(at(0.0, 150.0), at(120.0, 210.0), newui::kmCtrl);
    ASSERT_EQ(document().artboards().size(), 2u);
    const NodeRef made = document().artboards()[1];
    expectRect(made, 0.0, 150.0, 120.0, 60.0);
    EXPECT_EQ(document().activeArtboard(), made);
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{made});
    EXPECT_EQ(undo().depth(), depth + 1);
    undo().undo();
    EXPECT_EQ(document().artboards().size(), 1u);
    EXPECT_EQ(document().activeArtboard(), first_);
}

TEST_F(ArtboardToolTest, aDragMovesItWithItsArtworkUnlessTheSwitchIsOff) {
    const std::size_t depth = undo().depth();
    drag(at(20.0, 20.0), at(50.0, 60.0), newui::kmCtrl);
    expectRect(first_, 30.0, 40.0, 200.0, 100.0);
    EXPECT_NEAR(circleX(), 130.0, 0.01);
    EXPECT_EQ(undo().depth(), depth + 1);
    EXPECT_EQ(undo().undoDescription(), "Move Artboard");
    undo().undo();
    expectRect(first_, 0.0, 0.0, 200.0, 100.0);
    EXPECT_NEAR(circleX(), 100.0, 0.01);

    window().runCommand("artboard.moveArtwork");
    EXPECT_FALSE(window().settings().artboardsMoveArtwork);
    EXPECT_FALSE(list().moveArtwork().isChecked());
    drag(at(20.0, 20.0), at(50.0, 60.0), newui::kmCtrl);
    expectRect(first_, 30.0, 40.0, 200.0, 100.0);
    EXPECT_NEAR(circleX(), 100.0, 0.01);
    list().moveArtwork().setChecked(true);
    EXPECT_TRUE(window().settings().artboardsMoveArtwork) << "the panel's switch is the same setting";
}

TEST_F(ArtboardToolTest, altDragsACopyAndEscapeTakesItBack) {
    press(at(20.0, 20.0), newui::kmAlt);
    moveTo(at(20.0, 100.0), newui::kmAlt | newui::kmCtrl);
    moveTo(at(20.0, 190.0), newui::kmAlt | newui::kmCtrl);
    EXPECT_EQ(document().artboards().size(), 2u);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_EQ(document().artboards().size(), 1u);
    EXPECT_EQ(document().artwork()->shapes().size(), 1u);
    EXPECT_EQ(document().activeArtboard(), first_);
    release(at(20.0, 190.0));

    const std::size_t depth = undo().depth();
    drag(at(20.0, 20.0), at(20.0, 190.0), newui::kmAlt | newui::kmCtrl);
    ASSERT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Artboard 1 copy"}));
    expectRect(document().artboards()[1], 0.0, 170.0, 200.0, 100.0);
    expectRect(first_, 0.0, 0.0, 200.0, 100.0);
    EXPECT_EQ(document().artwork()->shapes().size(), 2u);
    EXPECT_EQ(undo().depth(), depth + 1);
    EXPECT_EQ(undo().undoDescription(), "Duplicate Artboard");
    undo().undo();
    EXPECT_EQ(document().artboards().size(), 1u);
    EXPECT_EQ(document().artwork()->shapes().size(), 1u);
}

TEST_F(ArtboardToolTest, theHandlesResizeItAndShiftKeepsItsProportions) {
    drag(at(200.0, 100.0), at(240.0, 130.0), newui::kmCtrl);
    expectRect(first_, 0.0, 0.0, 240.0, 130.0);
    EXPECT_NEAR(circleX(), 100.0, 0.01) << "a resize leaves the artwork";
    EXPECT_EQ(undo().undoDescription(), "Artboard Size");
    undo().undo();
    drag(at(200.0, 100.0), at(300.0, 150.0), newui::kmCtrl | newui::kmShift);
    expectRect(first_, 0.0, 0.0, 300.0, 150.0);
    undo().undo();
    drag(at(0.0, 50.0), at(-40.0, 50.0), newui::kmCtrl);
    expectRect(first_, -40.0, 0.0, 240.0, 100.0);
    undo().undo();
    press(at(200.0, 100.0));
    moveTo(at(220.0, 120.0), newui::kmCtrl);
    moveTo(at(260.0, 140.0), newui::kmCtrl);
    EXPECT_FALSE(tool().drag().readout().empty());
    canvas().filterKey(0, newui::vkEscape);
    expectRect(first_, 0.0, 0.0, 200.0, 100.0);
    EXPECT_FALSE(tool().busy());
}

TEST_F(ArtboardToolTest, aMovedOrResizedOneSnapsToAnotherButNotToItself) {
    const NodeRef other = document().addArtboard(BLRect(0.0, 200.0, 200.0, 100.0));
    drag(onName(other), newui::Point(onName(other).x, onName(other).y - 97.0f));
    expectRect(other, 0.0, 100.0, 200.0, 100.0);
    undo().undo();
    document().setActiveArtboard(other);
    drag(at(200.0, 250.0), at(197.0, 250.0), newui::kmCtrl);
    expectRect(other, 0.0, 200.0, 197.0, 100.0);
    drag(at(197.0, 250.0), at(203.0, 250.0));
    expectRect(other, 0.0, 200.0, 200.0, 100.0);
}

TEST_F(ArtboardToolTest, aClickOrAPressOnTheNameChoosesAndDeleteRemoves) {
    const NodeRef other = document().addArtboard(BLRect(0.0, 200.0, 200.0, 100.0));
    const std::size_t depth = undo().depth();
    click(at(100.0, 250.0));
    EXPECT_EQ(document().activeArtboard(), other);
    EXPECT_EQ(undo().depth(), depth) << "a click moves nothing";
    click(onName(first_));
    EXPECT_EQ(document().activeArtboard(), first_);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkDelete));
    EXPECT_EQ(document().artboards(), std::vector<NodeRef>{other});
    EXPECT_EQ(document().artwork()->shapes().size(), 1u) << "the artwork stays";
    undo().undo();
    EXPECT_EQ(document().artboards().size(), 2u);
}

TEST_F(ArtboardToolTest, theSelectToolPicksAnArtboardInObjectModeAndByItsName) {
    window().runCommand("tool.select");
    selection().clear();
    window().runCommand("select.localMode");
    click(at(15.0, 15.0));
    EXPECT_TRUE(selection().empty()) << "Local mode: a click on the empty page clears";
    window().runCommand("select.objectMode");
    click(at(15.0, 15.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{first_});
    click(at(100.0, 50.0));
    EXPECT_FALSE(selection().contains(first_)) << "artwork comes first";
    window().runCommand("select.localMode");
    click(onName(first_));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{first_});
    drag(onName(first_), newui::Point(onName(first_).x + 30.0f, onName(first_).y), newui::kmUndefined);
    EXPECT_NEAR(document().artboard(first_).rect.x, 30.0, 1e-3);
    EXPECT_NEAR(circleX(), 130.0, 0.01);
    const std::size_t depth = undo().depth();
    canvas().filterKey(0, newui::vkRightArrow);
    canvas().filterKey(0, newui::vkRightArrow);
    EXPECT_NEAR(document().artboard(first_).rect.x, 30.0 + 2.0 * window().settings().nudgeDistance, 1e-3);
    EXPECT_EQ(undo().depth(), depth + 1) << "a run of nudges is one step";
}

TEST_F(ArtboardToolTest, cutAndCopyLeaveASelectedArtboard) {
    document().addArtboard(BLRect(300.0, 0.0, 50.0, 50.0));
    window().runCommand("tool.select");
    const std::size_t depth = undo().depth();
    for (const char* command : {"edit.copy", "edit.cut"}) {
        selection().set(first_);
        window().runCommand(command);
        EXPECT_EQ(document().artboards().size(), 2u) << command;
        EXPECT_EQ(undo().depth(), depth) << command;
    }
}

TEST_F(ArtboardToolTest, theScrubChipOffersTheSelectedArtboardsSize) {
    window().runCommand("tool.select");
    selection().clear();
    curvy::SelectScrub& scrub = component<curvy::CanvasInputController>().selectTool().scrub();
    rest(at(15.0, 15.0));
    scrub.settle();
    EXPECT_FALSE(scrub.chipShown()) << "it is not selected";
    selection().set(first_);
    rest(at(16.0, 15.0));
    scrub.settle();
    ASSERT_TRUE(scrub.chipShown());
    ASSERT_EQ(scrub.entries().size(), 2u);
    EXPECT_EQ(scrub.entries()[0].key, 'W');
    EXPECT_EQ(scrub.entries()[1].key, 'H');
    ASSERT_TRUE(canvas().filterKey(0, newui::vkLetterW));
    rest(at(46.0, 15.0));
    component<curvy::CanvasInputController>().keyUp(newui::vkLetterW);
    expectRect(first_, 0.0, 0.0, 230.0, 100.0);
    undo().undo();
    expectRect(first_, 0.0, 0.0, 200.0, 100.0);
}

TEST_F(ArtboardToolTest, theRingUnderThePointer) {
    rest(at(15.0, 15.0));
    EXPECT_EQ(openedRing(), "ring.artboard");
    rest(at(100.0, 50.0));
    EXPECT_EQ(openedRing(), "ring.artboard") << "with the Artboard tool also over artwork";
    rest(at(15.0, 250.0));
    EXPECT_EQ(openedRing(), "ring.document");
    window().runCommand("tool.select");
    selection().clear();
    rest(at(15.0, 15.0));
    EXPECT_EQ(openedRing(), "ring.create");
    rest(at(100.0, 50.0));
    EXPECT_EQ(openedRing(), "ring.object");
    selection().clear();
    rest(onName(first_));
    EXPECT_EQ(openedRing(), "ring.artboard");
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{first_});
    rest(at(15.0, 15.0));
    EXPECT_EQ(openedRing(), "ring.artboard") << "it is selected now";
}

TEST_F(ArtboardToolTest, theNewArtboardRingPlacesASizeWhereItOpened) {
    rest(at(0.0, 250.0));
    rings().openRing(false);
    curvy::RadialMenu& menu = rings().menu();
    ASSERT_EQ(menu.ring().id, "ring.document");
    rings().handleKey(newui::vkLetterA, false, [] {});
    ASSERT_TRUE(menu.isOpen());
    ASSERT_EQ(menu.ring().id, "ring.newArtboard");
    rest(at(-90.0, -90.0));
    rings().handleKey(newui::vkLetterS, false, [] {});
    ASSERT_EQ(document().artboards().size(), 2u);
    expectRect(document().artboards()[1], -100.0, 200.0, 200.0, 100.0);
    EXPECT_EQ(document().activeArtboard(), document().artboards()[1]);
    EXPECT_FALSE(menu.isOpen());
}

TEST_F(ArtboardToolTest, theArtboardCommands) {
    window().runCommand("artboard.duplicate");
    ASSERT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Artboard 1 copy"}));
    const NodeRef copy = document().artboards()[1];
    expectRect(copy, 260.0, 0.0, 200.0, 100.0);
    EXPECT_EQ(document().activeArtboard(), copy);
    window().runCommand("artboard.orientation");
    expectRect(copy, 260.0, 0.0, 100.0, 200.0);
    window().runCommand("artboard.background");
    EXPECT_TRUE(document().artboard(copy).transparent());
    window().runCommand("artboard.background");
    EXPECT_FALSE(document().artboard(copy).transparent());
    window().runCommand("artboard.background");
    EXPECT_EQ(document().artboard(copy).background, newui::Color(1.0f, 1.0f, 1.0f, 1.0f));
    window().runCommand("tool.select");
    selection().set(first_);
    window().runCommand("artboard.fitToArt");
    expectRect(first_, 80.0, 30.0, 40.0, 40.0);
    window().runCommand("edit.duplicate");
    EXPECT_EQ(document().artboards().size(), 3u);
    window().runCommand("edit.delete");
    EXPECT_EQ(document().artboards().size(), 2u);
    window().runCommand("artboard.new.a4");
    expectRect(document().activeArtboard(), document().artboard(document().activeArtboard()).rect.x, document().artboard(document().activeArtboard()).rect.y,
               595.0, 842.0);
}

TEST_F(ArtboardToolTest, thePanelsListRenamesReordersAndChooses) {
    const NodeRef other = document().addArtboard(BLRect(0.0, 200.0, 300.0, 100.0), "Cover");
    ASSERT_EQ(list().rows().size(), 2u);
    EXPECT_TRUE(list().rowOf(first_)->active());
    EXPECT_EQ(list().rowOf(other)->name().text(), "Cover");
    EXPECT_NE(list().rowOf(other)->size().text().find("300 \xC3\x97 100"), std::string::npos) << list().rowOf(other)->size().text();
    curvy::ArtboardRow& row = *list().rowOf(other);
    row.onMouseDown(row, newui::Point(3.0f, 3.0f), newui::mbmLeftButton, 0);
    EXPECT_EQ(document().activeArtboard(), other);
    EXPECT_TRUE(list().rowOf(other)->active());
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{other});

    window().runCommand("artboard.rename");
    ASSERT_TRUE(list().renaming().has_value());
    list().renameField().setText(u"Back");
    list().renameField().onReturnPressed(list().renameField());
    EXPECT_FALSE(list().renaming().has_value());
    EXPECT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Back"}));
    EXPECT_FALSE(list().rename(other, "  ")) << "a blank name is refused";

    newui::SubView& grip = list().rowOf(other)->grip();
    EXPECT_TRUE(grip.isVisible()) << "a hidden view gets no mouse";
    grip.onMouseDown(grip, newui::Point(4.0f, 10.0f), newui::mbmLeftButton, 0);
    grip.onMouseMove(grip, newui::Point(4.0f, -20.0f), newui::mbmLeftButton, 0);
    EXPECT_EQ(list().dropIndex(), std::optional<std::size_t>(0));
    grip.onMouseUp(grip, newui::Point(4.0f, -20.0f), newui::mbmLeftButton, 0);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Back", "Artboard 1"}));
    EXPECT_EQ(list().rows()[0]->artboard(), other);
    undo().undo();
    EXPECT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Back"}));
}
