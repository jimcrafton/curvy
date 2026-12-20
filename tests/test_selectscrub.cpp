#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/tools/selectscrub.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color kBlack(0.0f, 0.0f, 0.0f, 1.0f);

    // A red circle (centre 100, 100, radius 30) with a black stroke of width 4, and the Select tool current.
    class SelectScrubTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Scrub", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            window().canvas().zoomToFit(1.0f);
            const curvy::NodeRef layer = document().addLayer();
            fill_ = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
            document().setShapesColor({fill_}, curvy::SketchDocument::LookKind::Stroke, kBlack);
            document().setGraphParam(curvy::findInShape(document(), curvy::SelectionModel::Role::Stroke, fill_), "width", 4.0f);
            ASSERT_EQ(controller().tools().current()->id(), "select");
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectScrub& scrub() { return controller().selectTool().scrub(); }

        curvy::CanvasInputController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::CanvasInputController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no CanvasInputController");
        }

        newui::Point at(double x, double y) {
            const BLPoint p = window().canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }

        void moveTo(const newui::Point& pt, std::uint32_t keys = 0) { controller().mouseMoved(pt, 0, keys); }
        // The pointer rests on a document point long enough for the chip.
        void restOn(double x, double y) {
            moveTo(at(x, y));
            scrub().settle();
        }

        bool keyDown(std::uint32_t vk, std::uint32_t mask = 0) { return window().canvas().filterKey(mask, vk); }
        void keyUp(std::uint32_t vk) { controller().keyUp(vk); }

        std::string chipKeys() {
            std::string text;
            for (const curvy::ScrubEntry& entry : scrub().entries()) {
                text += entry.key;
            }
            return text;
        }

        curvy::ScrubEntry entry(char key, curvy::ShapePart part) {
            for (const curvy::ScrubEntry& e : curvy::scrubEntries(document(), fill_, part)) {
                if (e.key == key) {
                    return e;
                }
            }
            throw std::runtime_error(std::string("no scrub entry ") + key);
        }

        double value(char key, curvy::ShapePart part) { return curvy::scrubValue(document(), entry(key, part)); }

        curvy::NodeRef fill_;
    };

}

namespace {

    // DG-45: X moves and T turns (the `transform` type's keys), as a person could give them in the scrub designer.
    class TransformScrubTest : public SelectScrubTest {
    protected:
        void SetUp() override {
            SelectScrubTest::SetUp();
            auto types = std::make_shared<curvy::ScrubTypes>(*document().scrubTypes());
            curvy::ScrubTemplate move;
            move.key = 'X';
            move.param = "tx";
            curvy::ScrubTemplate turn;
            turn.key = 'T';
            turn.param = "rot";
            (*types)["transform"] = {move, turn};
            document().setScrubTypes(types);
            object_ = curvy::transformObjectOf(document(), fill_, curvy::TransformMode::Object);
            ASSERT_TRUE(object_.valid());
        }

        float param(const curvy::NodeRef& node, const char* name) { return document().networkOf(node.scope).paramValue(node.id, name); }
        void setMode(curvy::TransformMode mode) { window().graph().selectionModel().setTransformMode(mode); }

        // Holds `key` on the fill and moves 40 pixels right.
        void scrubRight(std::uint32_t vk) {
            restOn(100.0, 100.0);
            const newui::Point start = at(100.0, 100.0);
            ASSERT_TRUE(keyDown(vk));
            moveTo(newui::Point(start.x + 40.0f, start.y));
            keyUp(vk);
        }

        const curvy::ScrubEntry* chipEntry(char key) {
            for (const curvy::ScrubEntry& e : scrub().entries()) {
                if (e.key == key) {
                    return &e;
                }
            }
            return nullptr;
        }

        curvy::NodeRef object_;
    };

}

TEST_F(TransformScrubTest, inLocalModeTheMoveKeyWritesTheLocalTransformAsOneUndoStep) {
    const curvy::NodeRef local = document().addLocalTransform(fill_);
    setMode(curvy::TransformMode::Local);
    const std::size_t depth = document().undoStack().depth();
    scrubRight(newui::vkLetterX);
    EXPECT_NEAR(40.0f, param(local, "tx"), 0.5f);
    EXPECT_FLOAT_EQ(0.0f, param(object_, "tx")) << "the object transform is left alone";
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    ASSERT_NE(chipEntry('X'), nullptr);
    EXPECT_EQ(curvy::ScrubEntry::Transform::Local, chipEntry('X')->transform);
    document().undoStack().undo();
    EXPECT_FLOAT_EQ(0.0f, param(local, "tx"));
}

TEST_F(TransformScrubTest, inObjectModeTheSameScrubWritesTheObjectTransformAsOneUndoStep) {
    const curvy::NodeRef local = document().addLocalTransform(fill_);
    setMode(curvy::TransformMode::Object);
    const std::size_t depth = document().undoStack().depth();
    scrubRight(newui::vkLetterX);
    EXPECT_NEAR(40.0f, param(object_, "tx"), 0.5f);
    EXPECT_FLOAT_EQ(0.0f, param(local, "tx")) << "the local transform is left alone";
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    ASSERT_NE(chipEntry('X'), nullptr);
    EXPECT_EQ(curvy::ScrubEntry::Transform::Object, chipEntry('X')->transform);
    EXPECT_EQ(object_, chipEntry('X')->node);
    document().undoStack().undo();
    EXPECT_FLOAT_EQ(0.0f, param(object_, "tx"));
}

TEST_F(TransformScrubTest, theOtherKeysAreTheSameInBothModesAndObjectModeNeedsNoLocalTransform) {
    setMode(curvy::TransformMode::Local);
    restOn(100.0, 100.0);
    EXPECT_EQ("ROHB", chipKeys()) << "no local transform yet: no move keys in Local mode, as before";
    setMode(curvy::TransformMode::Object);
    moveTo(at(101.0, 100.0));   // the same part: the chip reads its keys again for the new mode
    EXPECT_EQ("ROHBXT", chipKeys()) << "the object transform's keys come last";
    ASSERT_NE(chipEntry('R'), nullptr);
    EXPECT_EQ(curvy::ScrubEntry::Transform::None, chipEntry('R')->transform);

    const std::size_t depth = document().undoStack().depth();
    scrubRight(newui::vkLetterR);
    EXPECT_NEAR(50.0, value('R', curvy::ShapePart::Fill), 0.5) << "the radius scrubs as in Local mode (30 + 0.5 pt a pixel)";
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_FALSE(document().localTransformOf(fill_).valid()) << "and no local transform was made";
}

TEST_F(TransformScrubTest, inObjectModeAutoKeyKeysTheObjectAndAnExpressionStopsTheScrub) {
    setMode(curvy::TransformMode::Object);
    ASSERT_EQ("", document().setGraphExpression(object_, "tx", "5"));
    restOn(105.0, 100.0);
    ASSERT_NE(chipEntry('X'), nullptr);
    EXPECT_TRUE(chipEntry('X')->expression);
    EXPECT_FALSE(scrub().claims(curvy::ToolKeyEvent{newui::vkLetterX, 0})) << "refused, as the handles refuse it";
    ASSERT_EQ("", document().setGraphExpression(object_, "tx", ""));

    restOn(130.0, 100.0);   // another part first, so the chip reads its keys again
    document().setAutoKey(true);
    scrubRight(newui::vkLetterT);
    EXPECT_NEAR(40.0f, param(object_, "rot"), 0.5f);
    EXPECT_TRUE(document().node(object_).isAnimated("rot")) << "auto-key keys the object's rotation, as the knob does";
    document().setAutoKey(false);
}

TEST_F(SelectScrubTest, theChipShowsTheRestingPartsKeysAndHidesOffTheShape) {
    moveTo(at(100.0, 100.0));
    EXPECT_EQ(curvy::ShapePart::Fill, scrub().part());
    EXPECT_FALSE(scrub().chipShown()) << "not before the pointer has rested";
    scrub().settle();
    EXPECT_TRUE(scrub().chipShown());
    EXPECT_EQ("ROHB", chipKeys());

    restOn(130.0, 100.0);
    EXPECT_EQ(curvy::ShapePart::Outline, scrub().part());
    EXPECT_EQ("ROHW", chipKeys());

    moveTo(at(400.0, 500.0));
    EXPECT_FALSE(scrub().chipShown());
    EXPECT_EQ(curvy::ShapePart::None, scrub().part());
}

TEST_F(SelectScrubTest, aNewPartHidesTheChipUntilThePointerRestsAgain) {
    restOn(100.0, 100.0);
    ASSERT_TRUE(scrub().chipShown());
    moveTo(at(101.0, 100.0));
    EXPECT_TRUE(scrub().chipShown()) << "the same part keeps it";
    moveTo(at(130.0, 100.0));
    EXPECT_FALSE(scrub().chipShown());
}

TEST_F(SelectScrubTest, theChipsKeysAreClaimedFromTheKeyMapOnlyWhileItShows) {
    curvy::Tool& tool = *controller().tools().current();
    curvy::ToolKeyEvent b{newui::vkLetterB, 0};
    EXPECT_FALSE(tool.claimsKey(b)) << "no chip: B is Freehand";
    restOn(100.0, 100.0);
    EXPECT_TRUE(tool.claimsKey(b));
    EXPECT_FALSE(tool.claimsKey(curvy::ToolKeyEvent{newui::vkLetterW, 0})) << "W belongs to the outline, not the fill";
    EXPECT_FALSE(tool.claimsKey(curvy::ToolKeyEvent{newui::vkLetterB, newui::kmCtrl})) << "Ctrl and Alt keep their commands";
    EXPECT_TRUE(tool.claimsKey(curvy::ToolKeyEvent{newui::vkLetterB, newui::kmShift})) << "Shift snaps";

    settings_.scrubKeys = false;
    EXPECT_FALSE(tool.claimsKey(b)) << "switched off";
}

TEST_F(SelectScrubTest, aClaimedKeyGoesPastTheHotkeysToTheCanvas) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    frame_.rootView().setFocusedSubView(&window().canvas());
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkLetterB)) << "no chip: the Freehand command takes B";
    EXPECT_EQ(controller().tools().current()->id(), "pencil");
    controller().tools().setCurrent("select");

    restOn(100.0, 100.0);
    EXPECT_FALSE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkLetterB)) << "the chip's B is not a hotkey";
    EXPECT_EQ(controller().tools().current()->id(), "select");

    settings_.scrubKeys = false;
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkLetterB)) << "scrub keys off: the key map has it";
    EXPECT_EQ(controller().tools().current()->id(), "pencil");
}

TEST_F(SelectScrubTest, holdingAKeyAndMovingSidewaysScrubsAndTheReleaseIsOneUndoStep) {
    restOn(100.0, 100.0);
    const newui::Point start = at(100.0, 100.0);
    const std::size_t depth = document().undoStack().depth();
    EXPECT_DOUBLE_EQ(100.0, value('O', curvy::ShapePart::Fill));

    EXPECT_TRUE(keyDown(newui::vkLetterO));
    EXPECT_TRUE(scrub().scrubbing());
    EXPECT_TRUE(keyDown(newui::vkLetterO)) << "the held key's repeats are used";
    moveTo(newui::Point(start.x - 50.0f, start.y + 40.0f));
    EXPECT_NEAR(80.0, value('O', curvy::ShapePart::Fill), 0.5) << "0.4% a pixel, sideways only";
    moveTo(newui::Point(start.x - 100.0f, start.y));
    EXPECT_NEAR(60.0, value('O', curvy::ShapePart::Fill), 0.5);
    EXPECT_EQ(depth, document().undoStack().depth()) << "no step while scrubbing";

    keyUp(newui::vkLetterO);
    EXPECT_FALSE(scrub().scrubbing());
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_NEAR(60.0, value('O', curvy::ShapePart::Fill), 0.5);
    document().undoStack().undo();
    EXPECT_DOUBLE_EQ(100.0, value('O', curvy::ShapePart::Fill));
}

TEST_F(SelectScrubTest, escapePutsTheValueBackAndMakesNoStep) {
    restOn(130.0, 100.0);
    const newui::Point start = at(130.0, 100.0);
    const std::size_t depth = document().undoStack().depth();
    ASSERT_TRUE(keyDown(newui::vkLetterW));
    moveTo(newui::Point(start.x + 50.0f, start.y));
    EXPECT_NEAR(8.0, value('W', curvy::ShapePart::Outline), 0.05) << "0.08 pt a pixel from 4";
    EXPECT_TRUE(keyDown(newui::vkEscape));
    EXPECT_FALSE(scrub().scrubbing());
    EXPECT_DOUBLE_EQ(4.0, value('W', curvy::ShapePart::Outline));
    keyUp(newui::vkLetterW);
    EXPECT_EQ(depth, document().undoStack().depth());
}

TEST_F(SelectScrubTest, theTravelFollowsTheAxisAndSensitivitySettings) {
    curvy::Settings& settings = window().settings();
    EXPECT_EQ(curvy::Settings::ScrubAxis::Horizontal, curvy::Settings().scrubAxis) << "the card's track is horizontal";
    settings.scrubAxis = curvy::Settings::ScrubAxis::Horizontal;
    settings.scrubSensitivity = 100;
    EXPECT_DOUBLE_EQ(30.0, scrub().travel(newui::Point(30.0f, 70.0f)));
    settings.scrubAxis = curvy::Settings::ScrubAxis::Vertical;
    EXPECT_DOUBLE_EQ(-70.0, scrub().travel(newui::Point(30.0f, 70.0f))) << "down is less";
    settings.scrubSensitivity = 50;
    EXPECT_DOUBLE_EQ(-35.0, scrub().travel(newui::Point(30.0f, 70.0f)));
    settings.scrubSensitivity = 200;
    EXPECT_DOUBLE_EQ(-140.0, scrub().travel(newui::Point(30.0f, 70.0f)));
}

TEST_F(SelectScrubTest, onTheVerticalAxisMovingUpScrubsUpAndSidewaysDoesNothing) {
    window().settings().scrubAxis = curvy::Settings::ScrubAxis::Vertical;
    restOn(100.0, 100.0);
    const newui::Point start = at(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterO));
    moveTo(newui::Point(start.x + 80.0f, start.y));
    EXPECT_DOUBLE_EQ(100.0, value('O', curvy::ShapePart::Fill)) << "sideways is not the axis";
    moveTo(newui::Point(start.x, start.y + 50.0f));
    EXPECT_NEAR(80.0, value('O', curvy::ShapePart::Fill), 0.5) << "down lowers it, 0.4% a pixel";
    moveTo(newui::Point(start.x, start.y - 10.0f));
    EXPECT_NEAR(100.0, value('O', curvy::ShapePart::Fill), 0.5) << "up raises it";
    keyUp(newui::vkLetterO);
}

TEST_F(SelectScrubTest, theSensitivityHalvesOrDoublesTheChange) {
    const newui::Point start = at(100.0, 100.0);
    for (const auto& [sensitivity, expected] : {std::pair<int, double>{50, 90.0}, std::pair<int, double>{200, 60.0}}) {
        window().settings().scrubSensitivity = sensitivity;
        restOn(100.0, 100.0);
        ASSERT_TRUE(keyDown(newui::vkLetterO));
        moveTo(newui::Point(start.x - 50.0f, start.y));
        EXPECT_NEAR(expected, value('O', curvy::ShapePart::Fill), 0.5) << "sensitivity " << sensitivity << ": 50 pixels left from 100%";
        EXPECT_TRUE(keyDown(newui::vkEscape));
        keyUp(newui::vkLetterO);
        EXPECT_DOUBLE_EQ(100.0, value('O', curvy::ShapePart::Fill));
    }
}

namespace {
    // Stands in for the mouse pointer, so the test does not race the real one (shared with other test processes and the person at the
    // machine).
    class FakePointer : public newui::PointerDevice {
    public:
        newui::Point position() const override { return at; }
        bool setPosition(const newui::Point& screen) override {
            at = screen;
            return true;
        }
        void setVisible(bool shown) override { visible = shown; }

        newui::Point at;
        bool visible = true;
    };

    // Installs a device for one test and puts Windows back however the test ends.
    class PointerDeviceScope {
    public:
        explicit PointerDeviceScope(newui::PointerDevice& device) { newui::UIInputManager::instance().setPointerDevice(&device); }
        ~PointerDeviceScope() { newui::UIInputManager::instance().setPointerDevice(nullptr); }
        PointerDeviceScope(const PointerDeviceScope&) = delete;
        PointerDeviceScope& operator=(const PointerDeviceScope&) = delete;
    };
}

TEST_F(SelectScrubTest, thePointerIsHiddenWhileScrubbingAndPutBackHoweverTheScrubEnds) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    FakePointer pointer;
    const PointerDeviceScope scope(pointer);
    const newui::Point down(640.0f, 480.0f);
    input.setPointerScreenPosition(down);
    const auto movedAway = [&] {
        input.setPointerScreenPosition(newui::Point(down.x + 25.0f, down.y + 15.0f));   // as a scrub moves it
    };
    const auto putBack = [&](const char* how) {
        EXPECT_FALSE(scrub().scrubbing()) << how;
        EXPECT_FALSE(scrub().hidesPointer()) << how;
        EXPECT_FALSE(input.pointerHidden()) << how;
        EXPECT_TRUE(pointer.visible) << how;
        const newui::Point now = input.pointerScreenPosition();
        EXPECT_FLOAT_EQ(down.x, now.x) << how;
        EXPECT_FLOAT_EQ(down.y, now.y) << how;
    };

    restOn(100.0, 100.0);
    EXPECT_FALSE(input.pointerHidden()) << "the chip alone does not hide it";
    ASSERT_TRUE(keyDown(newui::vkLetterO));
    EXPECT_TRUE(scrub().hidesPointer());
    EXPECT_TRUE(input.pointerHidden());
    EXPECT_FALSE(pointer.visible);
    movedAway();
    keyUp(newui::vkLetterO);
    putBack("the release");

    restOn(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterO));
    movedAway();
    ASSERT_TRUE(keyDown(newui::vkEscape));
    putBack("Esc");
    keyUp(newui::vkLetterO);

    restOn(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterO));
    movedAway();
    controller().tools().setCurrent("pencil");
    putBack("another tool");
    controller().tools().setCurrent("select");

    restOn(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterO));
    movedAway();
    window().canvas().onLostFocus(window().canvas());
    putBack("the canvas lost the keys");
    EXPECT_DOUBLE_EQ(100.0, value('O', curvy::ShapePart::Fill)) << "and the value is put back";
    EXPECT_TRUE(pointer.visible);
}

TEST_F(SelectScrubTest, theCardPutsTheThumbUnderThePointerAndStaysPut) {
    restOn(100.0, 100.0);
    const newui::Point start = at(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterH));
    const std::optional<newui::Point> thumb = scrub().thumbCentre();
    ASSERT_TRUE(thumb.has_value());
    EXPECT_NEAR(start.x, thumb->x, 0.5) << "hue 0: the thumb at the track's left end, under the pointer";
    EXPECT_NEAR(start.y, thumb->y, 0.5);

    const newui::Rect card = scrub().cardBounds();
    moveTo(newui::Point(start.x + 90.0f, start.y + 25.0f));
    EXPECT_EQ(card.left(), scrub().cardBounds().left()) << "the card does not follow the pointer";
    EXPECT_EQ(card.top(), scrub().cardBounds().top());
    EXPECT_GT(scrub().thumbCentre()->x, thumb->x) << "the thumb moves with the value";
    keyUp(newui::vkLetterH);
}

TEST_F(SelectScrubTest, theCardStaysInsideTheCanvasNearItsEdges) {
    const newui::Rect client = window().canvas().getClientBounds();
    const auto inside = [&client](const newui::Rect& r) {
        return r.left() >= 0.0f && r.top() >= 0.0f && r.right() <= client.width() && r.bottom() <= client.height();
    };
    restOn(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterO));
    const newui::Point start = at(100.0, 100.0);
    EXPECT_TRUE(inside(scrub().cardBounds())) << "opacity 100%: the thumb is at the track's right end";
    if (start.x < 250.0f) {
        EXPECT_FLOAT_EQ(4.0f, scrub().cardBounds().left()) << "moved right only as far as it had to";
    } else {
        EXPECT_NEAR(start.x, scrub().thumbCentre()->x, 0.5);
    }
    keyUp(newui::vkLetterO);

    const newui::Point corner = at(100.0, 100.0);
    window().canvas().panBy(client.width() - 3.0f - corner.x, client.height() - 3.0f - corner.y);
    ASSERT_NEAR(client.width() - 3.0f, at(100.0, 100.0).x, 0.5);
    restOn(100.0, 100.0);
    ASSERT_TRUE(scrub().chipShown());
    ASSERT_TRUE(keyDown(newui::vkLetterH));
    EXPECT_TRUE(inside(scrub().cardBounds())) << "hue 0 at the bottom right corner";
    keyUp(newui::vkLetterH);
}

TEST_F(SelectScrubTest, shiftSnapsAndTheRangeHolds) {
    restOn(130.0, 100.0);
    const newui::Point start = at(130.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterW));
    moveTo(newui::Point(start.x + 30.0f, start.y), newui::kmShift);
    EXPECT_DOUBLE_EQ(8.0, value('W', curvy::ShapePart::Outline)) << "6.4 snaps to 8 of 1 2 4 8 16 32";
    moveTo(newui::Point(start.x - 400.0f, start.y));
    EXPECT_DOUBLE_EQ(0.5, value('W', curvy::ShapePart::Outline)) << "the width's minimum";
    keyUp(newui::vkLetterW);
}

TEST_F(SelectScrubTest, theHueScrubsTheColourAsAWhole) {
    restOn(100.0, 100.0);
    const newui::Point start = at(100.0, 100.0);
    ASSERT_TRUE(keyDown(newui::vkLetterH));
    moveTo(newui::Point(start.x + 120.0f, start.y));
    keyUp(newui::vkLetterH);
    EXPECT_NEAR(120.0, value('H', curvy::ShapePart::Fill), 0.5) << "red moved to green";
    EXPECT_NEAR(100.0, value('B', curvy::ShapePart::Fill), 0.5);
}

TEST_F(SelectScrubTest, aPressOrAnotherToolHidesTheChip) {
    restOn(100.0, 100.0);
    controller().mouseMoved(at(100.0, 100.0), newui::mbmLeftButton, 0);
    EXPECT_FALSE(scrub().chipShown()) << "a drag is not a rest";

    restOn(100.0, 100.0);
    controller().tools().setCurrent("pencil");
    EXPECT_FALSE(scrub().chipShown());
}

TEST_F(SelectScrubTest, anExpressionDrivenParameterIsShownButNotClaimed) {
    document().setGraphExpression(fill_, "opacity", "0.5");
    restOn(100.0, 100.0);
    EXPECT_NE(std::string::npos, chipKeys().find('O'));
    EXPECT_FALSE(controller().tools().current()->claimsKey(curvy::ToolKeyEvent{newui::vkLetterO, 0}));
    EXPECT_FALSE(keyDown(newui::vkLetterO));
}

TEST_F(SelectScrubTest, theSettingsKeepScrubKeysAndHints) {
    settings_.scrubKeys = false;
    settings_.scrubHints = curvy::Settings::ScrubHints::KeysOnly;
    curvy::Settings read;
    read.fromText(settings_.toText());
    EXPECT_FALSE(read.scrubKeys);
    EXPECT_EQ(curvy::Settings::ScrubHints::KeysOnly, read.scrubHints);
}

TEST_F(TransformScrubTest, aLiveStarsPointsAndARectsCornerRadiusScrubAsOneKeyedUndoStep) {
    const curvy::NodeRef layer = document().childrenOf().front();
    const curvy::NodeRef star = document().addShape(layer, "star", {{"cx", 300.0f}, {"cy", 300.0f}, {"outer", 60.0f}, {"inner", 30.0f}},
                                                    curvy::SketchDocument::PathLook());
    const curvy::NodeRef generator = document().shapeGenerator(star);
    document().setGraphKey(generator, "points", 5.0f);
    document().setTime(1.0);
    restOn(300.0, 300.0);
    ASSERT_NE(chipEntry('P'), nullptr) << "the star's points are on the chip";
    const std::size_t depth = document().undoStack().depth();
    const newui::Point start = at(300.0, 300.0);
    ASSERT_TRUE(keyDown(newui::vkLetterP));
    moveTo(newui::Point(start.x + 40.0f, start.y));
    keyUp(newui::vkLetterP);
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_EQ(7.0f, param(generator, "points"));
    EXPECT_TRUE(document().hasKeyAtTime(generator, "points")) << "a keyed parameter gets a key where the scrub ends";
    document().undoStack().undo();
    EXPECT_EQ(5.0f, param(generator, "points"));
    EXPECT_FALSE(document().hasKeyAtTime(generator, "points"));

    document().setTime(0.0);
    const curvy::NodeRef rect = document().addShape(layer, "rect", {{"x", 400.0f}, {"y", 100.0f}, {"width", 100.0f}, {"height", 80.0f}},
                                                    curvy::SketchDocument::PathLook());
    restOn(450.0, 140.0);
    ASSERT_NE(chipEntry('R'), nullptr) << "the rect's corner radius is on the chip";
    const newui::Point corner = at(450.0, 140.0);
    ASSERT_TRUE(keyDown(newui::vkLetterR));
    moveTo(newui::Point(corner.x + 20.0f, corner.y));
    keyUp(newui::vkLetterR);
    EXPECT_NEAR(10.0f, param(document().shapeGenerator(rect), "radius"), 0.5f);
}

TEST_F(SelectScrubTest, aScriptSetsAScrubValueAsOneUndoStep) {
    const std::size_t depth = document().undoStack().depth();
    document().setScrubValue(entry('B', curvy::ShapePart::Fill), 50.0);
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_NEAR(50.0, value('B', curvy::ShapePart::Fill), 0.5);
    EXPECT_NEAR(0.0, value('H', curvy::ShapePart::Fill), 0.5);
}
