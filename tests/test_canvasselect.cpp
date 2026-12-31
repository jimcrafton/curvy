#include "curvy/document/inputattributes.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/panels/outlinepanel.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>

namespace {

    class CanvasSelectTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Select", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = window().document().addLayer();
            look_ = window().document().addCircle(layer_, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            second_ = window().document().addCircle(layer_, 300.0f, 100.0f, 30.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        bool press(double x, double y, std::uint32_t keys = 0) { return window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        // Windows sends the double-click in place of the second press.
        bool doubleClick(double x, double y, std::uint32_t keys = 0) { return window().doubleClicked(pen_, at(x, y), newui::mbmLeftButton, keys); }
        std::string primaryType() { return window().document().node(selection().primary()).typeName(); }
        curvy::NodeRef item(const curvy::NodeRef& node) { return window().document().itemOf(node); }

        newui::PenState pen_;
        curvy::NodeRef layer_, look_, second_;
    };

}

TEST_F(CanvasSelectTest, clickingAShapeSelectsTheNodeThatMadeIt) {
    EXPECT_TRUE(selection().empty());
    EXPECT_TRUE(press(100.0, 100.0));
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(primaryType(), "circle");
    EXPECT_EQ(selection().fill(), look_);   // the look nodes of that shape are found from it
}

TEST_F(CanvasSelectTest, clickingATextWhoseFontIsMissingSaysSoNotItsName) {
    window().document().addText(layer_, "IIII", 100.0f, 400.0f, "No Such Font 123", 120.0f, curvy::SketchDocument::PathLook());
    double x = 0.0;
    for (double each = 100.0; each < 200.0 && x == 0.0; each += 2.0) {
        if (canvas().shapeAt(at(each, 360.0)).has_value()) {
            x = each + 1.0;
        }
    }
    ASSERT_GT(x, 0.0);
    ASSERT_TRUE(press(x, 360.0));
    EXPECT_NE(window().workspace().hintKeys().find("No Such Font 123 is not installed"), std::string::npos) << window().workspace().hintKeys();
}

TEST_F(CanvasSelectTest, clickingAnotherShapeReplacesTheSelection) {
    press(100.0, 100.0);
    const curvy::NodeRef first = selection().primary();
    EXPECT_TRUE(press(300.0, 100.0));
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_NE(selection().primary(), first);
    EXPECT_EQ(selection().fill(), second_);
}

TEST_F(CanvasSelectTest, shiftAddsAndEmptyCanvasClears) {
    press(100.0, 100.0);
    EXPECT_TRUE(press(300.0, 100.0, newui::kmShift));
    EXPECT_EQ(selection().items().size(), 2u);

    EXPECT_FALSE(press(600.0, 700.0, newui::kmShift)) << "shift on empty canvas keeps the selection";
    EXPECT_EQ(selection().items().size(), 2u);

    EXPECT_TRUE(press(600.0, 700.0));
    EXPECT_TRUE(selection().empty());
    EXPECT_FALSE(press(600.0, 700.0)) << "nothing to clear: the press is not used";
}

TEST_F(CanvasSelectTest, deleteOnTheCanvasDeletesTheSelectedShapeAndUndoBringsItBack) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_FALSE(window().menu().commandEnabled("edit.delete")) << "nothing selected";
    ASSERT_TRUE(press(100.0, 100.0));
    EXPECT_TRUE(window().menu().commandEnabled("edit.delete"));
    frame_.rootView().setFocusedSubView(&canvas());

    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkDelete));
    EXPECT_FALSE(window().document().hasNode(look_));
    EXPECT_TRUE(window().document().hasNode(second_));
    EXPECT_TRUE(selection().empty()) << "the selection is emptied";
    EXPECT_EQ(window().workspace().hintKeys(), "Deleted 1 item");
    EXPECT_EQ(window().document().undoStack().undoDescription(), "Delete");

    window().document().undoStack().undo();
    EXPECT_TRUE(window().document().hasNode(look_));
    window().document().undoStack().redo();
    EXPECT_FALSE(window().document().hasNode(look_));
}

TEST_F(CanvasSelectTest, theOutlineFollowsADeleteAndKeepsNoDeletedRowSelected) {
    curvy::OutlinePanel& outline = window().outlinePanel();
    outline.refresh();
    ASSERT_TRUE(press(100.0, 100.0));
    const curvy::NodeRef shape = selection().primary();
    ASSERT_TRUE(outline.pathOfNode(shape).has_value()) << "the shape's row is shown, selected";
    EXPECT_FALSE(outline.tree().selectedPaths().empty());

    window().runCommand("edit.delete");
    const auto rowOf = [&outline](const curvy::NodeRef& node) {
        return std::any_of(outline.rows().begin(), outline.rows().end(), [&node](const curvy::OutlineRow& row) { return row.node == node; });
    };
    EXPECT_FALSE(rowOf(shape)) << "the shape's row is gone";
    EXPECT_FALSE(rowOf(look_));
    EXPECT_TRUE(rowOf(curvy::shapeOf(window().document(), second_)));
    EXPECT_TRUE(outline.tree().selectedPaths().empty()) << "no row is left selected";

    window().document().undoStack().undo();
    EXPECT_TRUE(rowOf(shape)) << "undo brings the row back";
}

TEST_F(CanvasSelectTest, backspaceDeletesTooAndSeveralShapesAreOneStep) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    press(100.0, 100.0);
    press(300.0, 100.0, newui::kmShift);
    ASSERT_EQ(selection().items().size(), 2u);
    frame_.rootView().setFocusedSubView(&canvas());
    const std::size_t before = window().document().undoStack().depth();
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkBackSpace));
    EXPECT_EQ(window().document().undoStack().depth(), before + 1);
    EXPECT_EQ(window().document().undoStack().undoDescription(), "Delete 2 shapes");
    EXPECT_TRUE(window().document().itemsOf(layer_).empty());
}

TEST_F(CanvasSelectTest, aShapeInALockedLayerIsLeftAndTheHintSaysSo) {
    press(100.0, 100.0);
    ASSERT_FALSE(selection().empty());
    window().document().setObjectLocked(layer_, true);
    const std::size_t before = window().document().undoStack().depth();
    window().runCommand("edit.delete");
    EXPECT_TRUE(window().document().hasNode(look_));
    EXPECT_EQ(window().document().undoStack().depth(), before) << "nothing deleted: no undo step";
    EXPECT_EQ(window().workspace().hintKeys(), "Nothing deleted, 1 locked item left");
    EXPECT_FALSE(selection().empty()) << "what was left stays selected";
}

TEST_F(CanvasSelectTest, deleteStaysWithOtherToolsAndTextFields) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    press(100.0, 100.0);
    ASSERT_FALSE(selection().empty());

    window().runCommand("tool.pencil");
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_FALSE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkDelete)) << "another tool keeps the key";
    EXPECT_TRUE(window().document().hasNode(look_));

    window().runCommand("tool.traceSelect");
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_FALSE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkDelete)) << "the trace tools delete trace shapes with it";
    EXPECT_FALSE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkBackSpace));
    EXPECT_TRUE(window().document().hasNode(look_));

    window().runCommand("tool.select");
    frame_.rootView().setFocusedSubView(nullptr);
    EXPECT_FALSE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkDelete)) << "not on the canvas";
    EXPECT_TRUE(window().document().hasNode(look_));
}

TEST_F(CanvasSelectTest, theArrangeKeysMoveTheSelectedShapeWithinItsLayer) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    for (const char* id : {"arrange.bringToFront", "arrange.bringForward", "arrange.sendBackward", "arrange.sendToBack"}) {
        EXPECT_FALSE(window().menu().commandEnabled(id)) << id << ": nothing selected";
    }
    ASSERT_TRUE(press(100.0, 100.0));
    for (const char* id : {"arrange.bringToFront", "arrange.bringForward", "arrange.sendBackward", "arrange.sendToBack"}) {
        EXPECT_TRUE(window().menu().commandEnabled(id)) << id;
    }
    ASSERT_EQ(window().document().itemsOf(layer_), (std::vector<curvy::NodeRef>{item(look_), item(second_)}));
    frame_.rootView().setFocusedSubView(&canvas());

    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkCloseBracket));
    EXPECT_EQ(window().document().itemsOf(layer_), (std::vector<curvy::NodeRef>{item(second_), item(look_)}));
    EXPECT_EQ(window().document().undoStack().undoDescription(), "Bring Forward");
    EXPECT_EQ(window().workspace().hintKeys(), "Moved up 1 item");
    EXPECT_FALSE(selection().empty()) << "the selection stays";

    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl | newui::kmShift, newui::vkCloseBracket));
    EXPECT_EQ(window().workspace().hintKeys(), "Already at the front");
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl | newui::kmShift, newui::vkOpenBracket));
    EXPECT_EQ(window().document().itemsOf(layer_), (std::vector<curvy::NodeRef>{item(look_), item(second_)}));
    EXPECT_EQ(window().document().undoStack().undoDescription(), "Send to Back");
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkOpenBracket));
    EXPECT_EQ(window().workspace().hintKeys(), "Already at the back");

    curvy::OutlinePanel& outline = window().outlinePanel();
    outline.refresh();
    const curvy::NodeRef first = curvy::shapeOf(window().document(), look_);
    const curvy::NodeRef other = curvy::shapeOf(window().document(), second_);
    const auto rowIndex = [&outline](const curvy::NodeRef& node) {
        const auto& rows = outline.rows();
        return std::find_if(rows.begin(), rows.end(), [&node](const curvy::OutlineRow& row) { return row.node == node; }) - rows.begin();
    };
    const auto before = rowIndex(first) < rowIndex(other);
    window().runCommand("arrange.bringToFront");
    EXPECT_EQ(window().document().itemsOf(layer_), (std::vector<curvy::NodeRef>{item(second_), item(look_)}));
    EXPECT_NE(before, rowIndex(first) < rowIndex(other)) << "the Outline rows follow";
}

TEST_F(CanvasSelectTest, ctrlDDuplicatesTheSelectionSelectsTheCopyAndRepeatsItsMove) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    curvy::SketchDocument& document = window().document();
    EXPECT_FALSE(window().menu().commandEnabled("edit.duplicate")) << "nothing selected";
    ASSERT_TRUE(press(100.0, 100.0));
    const curvy::NodeRef original = selection().primary();
    EXPECT_TRUE(window().menu().commandEnabled("edit.duplicate"));
    frame_.rootView().setFocusedSubView(&canvas());
    window().settings().duplicateOffset = 10.0;

    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterD));
    ASSERT_EQ(document.itemsOf(layer_).size(), 3u);
    EXPECT_EQ(document.undoStack().undoDescription(), "Duplicate");
    EXPECT_EQ(window().workspace().hintKeys(), "Duplicated 1 item");
    const curvy::NodeRef copy = selection().primary();
    ASSERT_NE(copy, original) << "the copy is selected";
    EXPECT_FLOAT_EQ(document.shapeTransform(copy)["tx"], 10.0f);

    document.setShapeTransform(copy, {{"tx", 50.0f}, {"ty", 10.0f}});   // moved: 50, 10 from the original
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterD));
    const curvy::NodeRef second = selection().primary();
    EXPECT_FLOAT_EQ(document.shapeTransform(second)["tx"], 100.0f) << "the move is repeated";
    EXPECT_FLOAT_EQ(document.shapeTransform(second)["ty"], 20.0f);
}

TEST_F(CanvasSelectTest, aDuplicatedStrokeMovedAwayIsPickedWhereItIsDrawnNotAsItsOriginal) {
    curvy::SketchDocument& document = window().document();
    curvy::SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    look.strokeWidth = 4.0f;
    curvy::StrokeData stroke;
    stroke.samples.resize(40);
    for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
        stroke.samples[i].x = 400.0 + 4.0 * double(i);
        stroke.samples[i].y = 500.0;
        stroke.samples[i].time = 0.01 * double(i);
        stroke.samples[i].pressure = 0.5f;
    }
    const curvy::NodeRef drawn = document.addStroke(layer_, curvy::InputAttributePipeline::standard().build(stroke), look);
    const curvy::NodeRef copy = document.duplicateItems({drawn}, 0.0f, 100.0f).copies.front();
    selection().clear();
    ASSERT_TRUE(press(450.0, 600.0));
    EXPECT_EQ(curvy::shapeOf(document, selection().primary()), curvy::shapeOf(document, copy)) << "the copy, not its original";
    selection().clear();
    ASSERT_TRUE(press(450.0, 500.0));
    EXPECT_NE(curvy::shapeOf(document, selection().primary()), curvy::shapeOf(document, copy)) << "the original where it was";
}

namespace {
    class FakeScreenPointer : public newui::PointerDevice {
    public:
        newui::Point position() const override { return at; }
        bool setPosition(const newui::Point& screen) override {
            at = screen;
            return true;
        }
        void setVisible(bool) override {}
        newui::Point at;
    };
}

TEST_F(CanvasSelectTest, ctrlCAndCtrlVPasteTheSelectionAtThePointerAndCtrlShiftVInPlace) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    curvy::SketchDocument& document = window().document();
    curvy::CanvasInputController& controller = window().canvasInput();
    std::string clipboard;
    const newui::ScopedConnection setting = controller.setClipboard.add([&](curvy::CanvasInputController&, const std::string& text) {
        clipboard = text;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    const newui::ScopedConnection getting = controller.getClipboard.add([&](curvy::CanvasInputController&, std::string& text) {
        text = clipboard;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    FakeScreenPointer pointer;
    newui::UIInputManager::instance().setPointerDevice(&pointer);
    struct Restore {
        ~Restore() { newui::UIInputManager::instance().setPointerDevice(nullptr); }
    } restore;

    ASSERT_TRUE(press(100.0, 100.0));
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterC));
    EXPECT_TRUE(curvy::SketchDocument::isCopiedItems(clipboard));
    EXPECT_EQ(window().workspace().hintKeys(), "Copied to the clipboard");

    pointer.at = canvas().localToScreen(at(400.0, 500.0));   // over the canvas
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterV));
    ASSERT_EQ(document.itemsOf(layer_).size(), 3u);
    EXPECT_EQ(document.undoStack().undoDescription(), "Paste");
    EXPECT_EQ(window().workspace().hintKeys(), "Pasted 1 item");
    const curvy::NodeRef atPointer = selection().primary();
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(document.copyItems({atPointer}), x0, y0, x1, y1));
    const double pixel = 1.0 / double(canvas().zoom()) + 0.01;   // the pointer is at whole screen pixels
    EXPECT_NEAR((x0 + x1) * 0.5, 400.0, pixel) << "centred on the pointer";
    EXPECT_NEAR((y0 + y1) * 0.5, 500.0, pixel);

    pointer.at = newui::Point(-5000.0f, -5000.0f);   // not over the canvas: the middle of the view
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterV));
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(document.copyItems({selection().primary()}), x0, y0, x1, y1));
    const newui::Rect client = canvas().getClientBounds();
    const BLPoint middle = canvas().toDocument(newui::Point(client.left() + client.width() * 0.5f, client.top() + client.height() * 0.5f));
    EXPECT_NEAR((x0 + x1) * 0.5, middle.x, 0.5);
    EXPECT_NEAR((y0 + y1) * 0.5, middle.y, 0.5);

    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl | newui::kmShift, newui::vkLetterV));
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(document.copyItems({selection().primary()}), x0, y0, x1, y1));
    EXPECT_NEAR(x0, 70.0, 0.5) << "in place: the circle at 100, 100 of radius 30";
    EXPECT_NEAR(y0, 70.0, 0.5);
    EXPECT_EQ(document.itemsOf(layer_).size(), 5u);
}

TEST_F(CanvasSelectTest, ctrlXCutsTheSelectionAndOtherClipboardTextPastesNothing) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    curvy::SketchDocument& document = window().document();
    curvy::CanvasInputController& controller = window().canvasInput();
    std::string clipboard = "some words";
    const newui::ScopedConnection setting = controller.setClipboard.add([&](curvy::CanvasInputController&, const std::string& text) {
        clipboard = text;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    const newui::ScopedConnection getting = controller.getClipboard.add([&](curvy::CanvasInputController&, std::string& text) {
        text = clipboard;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterV));
    EXPECT_EQ(window().workspace().hintKeys(), "The clipboard holds no items to paste");
    EXPECT_EQ(document.itemsOf(layer_).size(), 2u);

    ASSERT_TRUE(press(300.0, 100.0));
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterX));
    EXPECT_EQ(document.itemsOf(layer_).size(), 1u);
    EXPECT_TRUE(selection().empty());
    EXPECT_EQ(document.undoStack().undoDescription(), "Cut");
    EXPECT_EQ(window().workspace().hintKeys(), "Cut 1 item");
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl | newui::kmShift, newui::vkLetterV));
    EXPECT_EQ(document.itemsOf(layer_).size(), 2u) << "back where it was";
}

TEST_F(CanvasSelectTest, clickingTheSelectedShapeAgainKeepsItSelected) {
    press(100.0, 100.0);
    const curvy::NodeRef first = selection().primary();
    EXPECT_TRUE(press(100.0, 100.0));
    EXPECT_EQ(selection().primary(), first) << "a layer is never the pick, and a shape in no group has nothing above it to step to";
    EXPECT_FALSE(selection().isolation().valid());
}

TEST_F(CanvasSelectTest, stepUpDoesNothingWhenNothingEncloses) {
    EXPECT_FALSE(selection().stepUp());
    press(100.0, 100.0);
    EXPECT_TRUE(selection().stepUp()) << "the script call still reaches the layer";
    EXPECT_FALSE(selection().stepUp()) << "a layer is the top";
}

namespace {

    // A group of two circles next to the fixture's two loose ones: (450,400) and (520,400), radius 30.
    class IsolationTest : public CanvasSelectTest {
    protected:
        void SetUp() override {
            CanvasSelectTest::SetUp();
            group_ = window().document().addGroup(layer_, "G");
            window().document().addCircle(group_, 450.0f, 400.0f, 30.0f, newui::Color(1.0f, 1.0f, 0.0f, 1.0f));
            window().document().addCircle(group_, 520.0f, 400.0f, 30.0f, newui::Color(0.0f, 1.0f, 1.0f, 1.0f));
        }

        bool escape() { return canvas().filterKey(0, newui::vkEscape); }
        bool dimmed(double x, double y) {
            const auto hit = canvas().shapeAt(at(x, y));
            return hit.has_value() && selection().isShapeKeyDimmed(hit->key);
        }

        curvy::NodeRef group_;
    };

}

TEST_F(IsolationTest, aClickOnAGroupedShapeSelectsTheWholeGroup) {
    EXPECT_TRUE(press(450.0, 400.0));
    EXPECT_EQ(selection().primary(), group_);
    EXPECT_TRUE(selection().isShapeKeySelected(std::string(window().document().artwork()->shapes().back().key))) << "the group's other circle shows selected too";
    EXPECT_FALSE(selection().isolation().valid());
}

TEST_F(IsolationTest, aCtrlClickPicksTheShapeInsideTheGroupWithoutEnteringItAndCtrlShiftAddsOne) {
    EXPECT_TRUE(press(450.0, 400.0, newui::kmCtrl));
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_NE(selection().primary(), group_);
    EXPECT_EQ(primaryType(), "circle");
    EXPECT_FALSE(selection().isolation().valid()) << "the group is not entered";

    EXPECT_TRUE(press(520.0, 400.0, newui::kmCtrl | newui::kmShift));
    EXPECT_EQ(selection().items().size(), 2u);
    EXPECT_EQ(primaryType(), "circle");
    EXPECT_FALSE(selection().contains(group_));
}

TEST_F(IsolationTest, aDoubleClickEntersTheGroupAndSelectsTheShapeUnderThePointer) {
    press(450.0, 400.0);
    EXPECT_TRUE(doubleClick(450.0, 400.0));
    EXPECT_EQ(selection().isolation(), group_);
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(primaryType(), "circle");
    EXPECT_FALSE(dimmed(450.0, 400.0));
    EXPECT_FALSE(dimmed(520.0, 400.0));
    EXPECT_TRUE(dimmed(100.0, 100.0)) << "the artwork outside the group is dimmed";

    selection().clear();
    EXPECT_TRUE(press(520.0, 400.0));
    EXPECT_EQ(primaryType(), "circle") << "inside the group a click picks one member";
    EXPECT_EQ(selection().isolation(), group_);
}

TEST_F(IsolationTest, insideAGroupTheOutsideCannotBePicked) {
    press(450.0, 400.0);
    doubleClick(450.0, 400.0);
    ASSERT_EQ(selection().isolation(), group_);
    EXPECT_TRUE(press(100.0, 100.0)) << "the press only clears: the dimmed circle is not a hit";
    EXPECT_TRUE(selection().empty());
    EXPECT_EQ(selection().isolation(), group_);
}

TEST_F(IsolationTest, escapeLeavesTheGroupAndSelectsIt) {
    press(450.0, 400.0);
    doubleClick(450.0, 400.0);
    ASSERT_EQ(selection().isolation(), group_);
    EXPECT_TRUE(escape());
    EXPECT_FALSE(selection().isolation().valid());
    EXPECT_EQ(selection().primary(), group_);
    EXPECT_FALSE(dimmed(100.0, 100.0));
    EXPECT_TRUE(escape());
    EXPECT_TRUE(selection().empty()) << "the next Escape clears the selection as before";
}

TEST_F(IsolationTest, aDoubleClickOnEmptyCanvasLeavesTheGroup) {
    press(450.0, 400.0);
    doubleClick(450.0, 400.0);
    ASSERT_EQ(selection().isolation(), group_);
    press(600.0, 700.0);
    EXPECT_TRUE(doubleClick(600.0, 700.0));
    EXPECT_FALSE(selection().isolation().valid());
}

TEST_F(IsolationTest, aDoubleClickOnALooseShapeJustSelectsIt) {
    press(100.0, 100.0);
    EXPECT_TRUE(doubleClick(100.0, 100.0)) << "nothing to enter: it is an ordinary press";
    EXPECT_FALSE(selection().isolation().valid());
    EXPECT_EQ(primaryType(), "circle");
}

TEST_F(IsolationTest, aDoubleClickWithAModifierDoesNotEnter) {
    press(450.0, 400.0, newui::kmShift);
    doubleClick(450.0, 400.0, newui::kmShift);
    EXPECT_FALSE(selection().isolation().valid());
}

TEST_F(IsolationTest, theIsolationEndsWhenItsGroupIsDeleted) {
    press(450.0, 400.0);
    doubleClick(450.0, 400.0);
    ASSERT_EQ(selection().isolation(), group_);
    window().document().removeGraphNode(group_);
    EXPECT_FALSE(selection().isolation().valid());
}

TEST_F(CanvasSelectTest, theSelectionIsSharedWithTheGraphView) {
    press(100.0, 100.0);
    EXPECT_EQ(window().graph().selectionModel().primary(), selection().primary());
    EXPECT_TRUE(selection().isShapeKeySelected(std::string(window().document().artwork()->shapes().front().key)));
}

TEST_F(CanvasSelectTest, spaceHeldStillPansInsteadOfSelecting) {
    canvas().filterKey(0, newui::vkSpaceBar);
    EXPECT_TRUE(press(100.0, 100.0));
    EXPECT_TRUE(selection().empty());
    canvas().onMouseUp(canvas(), at(100.0, 100.0), newui::mbmLeftButton, 0);
    canvas().onKeyUp(canvas(), 0, 0, 1, newui::vkSpaceBar);
}

TEST_F(CanvasSelectTest, aClosedPathIsSelectedByClickingInsideItAndItsGeometryNodeIsTheSelection) {
    curvy::SketchDocument::PathLook look;
    look.fill = newui::Color(0.0f, 1.0f, 0.0f, 1.0f);
    const curvy::NodeRef last = window().document().addPath(layer_, {{400.0f, 400.0f}, {500.0f, 400.0f}, {500.0f, 500.0f}, {400.0f, 500.0f}}, true, false, look);
    ASSERT_TRUE(last.valid());
    EXPECT_TRUE(press(450.0, 450.0));
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(primaryType(), "geometry");
    EXPECT_EQ(selection().primary(), window().document().pathNodeOf(last));
}

TEST_F(CanvasSelectTest, aStrokedOpenPathIsSelectedOnItsLineNotInTheGapBesideIt) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    look.strokeWidth = 6.0f;
    window().document().addPath(layer_, {{400.0f, 600.0f}, {550.0f, 600.0f}}, false, false, look);
    EXPECT_FALSE(press(475.0, 640.0));
    EXPECT_TRUE(selection().empty());
    EXPECT_TRUE(press(475.0, 601.0));
    EXPECT_EQ(primaryType(), "geometry");
}

TEST_F(CanvasSelectTest, aPathStaysSelectableAfterItsPointsAreEdited) {
    curvy::SketchDocument::PathLook look;
    const curvy::NodeRef last = window().document().addPath(layer_, {{400.0f, 400.0f}, {500.0f, 400.0f}, {500.0f, 500.0f}}, true, false, look);
    const curvy::NodeRef geometry = window().document().pathNodeOf(last);
    window().document().setPathPoints(geometry, {{300.0f, 600.0f}, {400.0f, 600.0f}, {400.0f, 700.0f}});
    EXPECT_FALSE(press(450.0, 430.0)) << "the old place is empty now";
    EXPECT_TRUE(press(380.0, 620.0));
    EXPECT_EQ(selection().primary(), geometry);
}

namespace {

    // The marquee tests: a drag through the controller as the mouse makes it (press, moves, release), with the two circles of the fixture
    // (centres (100,100) and (300,100), radius 30) as the targets.
    class MarqueeTest : public CanvasSelectTest {
    protected:
        void drag(std::vector<std::pair<double, double>> path, std::uint32_t button = newui::mbmLeftButton, std::uint32_t keys = 0) {
            window().pressed(pen_, at(path.front().first, path.front().second), button, keys);
            for (std::size_t i = 1; i < path.size(); ++i) {
                canvas().onMouseMove(canvas(), at(path[i].first, path[i].second), button, keys);
            }
            canvas().onMouseUp(canvas(), at(path.back().first, path.back().second), button, keys);
        }
    };

}

TEST_F(MarqueeTest, aRectangleFromThePrimaryButtonTakesWhatItFullyContains) {
    drag({{60.0, 60.0}, {200.0, 100.0}, {340.0, 140.0}});
    EXPECT_EQ(selection().items().size(), 2u);
    EXPECT_FALSE(window().marquee().active());
}

TEST_F(MarqueeTest, aLongFreehandLoopAroundDenseStrokesIsAnsweredQuickly) {
    curvy::SketchDocument& document = window().document();
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.hasStroke = false;
    look.calligraphy = true;
    look.nibWidth = 6.0f;
    for (int n = 0; n < 30; ++n) {
        curvy::StrokeData stroke;
        stroke.samples.resize(1500);   // a scribble: very many samples, each a jag in the outline
        const double left = 40.0 + 90.0 * double(n % 6);
        const double top = 200.0 + 80.0 * double(n / 6);
        for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
            stroke.samples[i].x = left + 0.05 * double(i) + 5.0 * std::sin(double(i) * 0.7);
            stroke.samples[i].y = top + 12.0 * std::sin(double(i) * 0.02 + double(n)) + 5.0 * std::cos(double(i) * 0.9);
            stroke.samples[i].time = 0.008 * double(i);
            stroke.samples[i].pressure = 0.3f + 0.6f * float(i) / 1500.0f;
        }
        document.addStroke(layer_, curvy::InputAttributePipeline::standard().build(stroke), look);
    }
    std::vector<BLPoint> loop;
    for (int i = 0; i < 4000; ++i) {
        const double t = 4.0 * double(i) / 4000.0;   // once round the rectangle 10..610 x 170..700
        const double side = std::fmod(t, 1.0);
        const double wobble = 3.0 * std::sin(double(i) * 0.9);
        const int edge = int(t);
        const double x = edge == 0 ? 10.0 + 600.0 * side : edge == 1 ? 610.0 : edge == 2 ? 610.0 - 600.0 * side : 10.0;
        const double y = edge == 0 ? 170.0 : edge == 1 ? 170.0 + 530.0 * side : edge == 2 ? 700.0 : 700.0 - 530.0 * side;
        loop.push_back(BLPoint(x + wobble, y - wobble));
    }
    // Timed like MarqueeSample: the artwork is cooked first. On the canvas it is already cooked for drawing when a marquee moves
    // (SelectTool::updateMarqueeHits), so cooking 30 calligraphy strokes of 1500 samples is not part of a marquee update.
    const auto cookStarted = std::chrono::steady_clock::now();
    const jitnodes::GeometryHandle artwork = document.artwork();
    const double cookSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - cookStarted).count();
    ASSERT_NE(artwork, nullptr);
    const auto started = std::chrono::steady_clock::now();
    const std::vector<std::string> keys = curvy::ShapeGeometry(*artwork).keysInRegion(loop, curvy::RegionMode::Inside);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::printf("dense strokes: cooking took %.3f s, the marquee %.3f s\n", cookSeconds, seconds);
    EXPECT_EQ(keys.size(), 30u) << "the loop takes the strokes it encloses";
    EXPECT_LT(seconds, 0.25) << "one marquee update took " << seconds << " s";
}

TEST(PaintbrushSample, aScribbleOf23StrokesIsNotTensOfThousandsOfPoints) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    const std::string sample = (std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "perf2.curvy").u8string();
    ASSERT_TRUE(document.load(sample)) << document.lastError();
    const jitnodes::GeometryHandle artwork = document.artwork();
    ASSERT_NE(artwork, nullptr);
    EXPECT_EQ(artwork->shapes().size(), 23u);
    EXPECT_LT(artwork->primitiveCount(), 3000u) << "was 3774 before the calligraphy node skipped samples on straight runs";
    EXPECT_LT(artwork->pointCount(), 50000u) << "was 67886";
}

TEST(MarqueeSample, aMarqueeOverTheLotsOfShapesSampleIsAnsweredQuickly) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    const std::string sample = (std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "lots-o-shapes.curvy").u8string();
    ASSERT_TRUE(document.load(sample)) << document.lastError();
    const jitnodes::GeometryHandle artwork = document.artwork();
    ASSERT_NE(artwork, nullptr);
    const double w = double(document.pageWidth());
    const double h = double(document.pageHeight());
    std::size_t points = 0;
    for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
        points += shape.count;
    }
    std::printf("lots-o-shapes: %zu shapes, %zu primitives, page %.0f x %.0f\n", artwork->shapes().size(), points, w, h);

    std::vector<BLPoint> loop;   // a loop round most of the page with 4000 vertices, as a slow freehand drag leaves
    for (int i = 0; i < 4000; ++i) {
        const double a = 6.2831853 * double(i) / 4000.0;
        loop.push_back(BLPoint(w * 0.5 + w * 0.48 * std::cos(a) + 2.0 * std::sin(a * 300.0), h * 0.5 + h * 0.48 * std::sin(a) + 2.0 * std::cos(a * 300.0)));
    }
    const auto started = std::chrono::steady_clock::now();
    const std::vector<std::string> keys = curvy::ShapeGeometry(*artwork).keysInRegion(loop, curvy::RegionMode::Inside);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::printf("lots-o-shapes: loop took %zu shapes in %.3f s\n", keys.size(), seconds);
    EXPECT_LT(seconds, 0.25) << "one marquee update took " << seconds << " s";
}

TEST_F(MarqueeTest, aRectangleTakesEveryOneOfManyPenStrokesAndStaysQuick) {
    curvy::SketchDocument& document = window().document();
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.hasStroke = false;
    look.calligraphy = true;
    look.nibWidth = 6.0f;
    look.inputAsset = "inputPressureCurve";
    for (int n = 0; n < 30; ++n) {
        curvy::StrokeData stroke;
        stroke.samples.resize(300);   // a hand drawn stroke has hundreds of samples
        const double left = 40.0 + 90.0 * double(n % 6);
        const double top = 200.0 + 80.0 * double(n / 6);
        for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
            stroke.samples[i].x = left + 0.25 * double(i);
            stroke.samples[i].y = top + 12.0 * std::sin(double(i) * 0.09 + double(n)) + 3.0 * std::sin(double(i) * 0.9);
            stroke.samples[i].time = 0.008 * double(i);
            stroke.samples[i].pressure = 0.3f + 0.6f * float(i) / 300.0f;
        }
        document.addStroke(layer_, curvy::InputAttributePipeline::standard().build(stroke), look);
    }
    window().runCommand("tool.select");
    {
        std::size_t keyed = 0;
        for (const jitnodes::ShapeRange& shape : document.artwork()->shapes()) {
            keyed += shape.key.empty() ? 0u : 1u;
        }
        EXPECT_EQ(document.artwork()->shapes().size(), 32u) << "30 strokes and the two circles";
        EXPECT_EQ(keyed, 32u) << "every shape has a key";
        std::size_t named = 0;
        for (const jitnodes::ShapeRange& shape : document.artwork()->shapes()) {
            named += selection().pickShapeKey(std::string(shape.key)).valid() ? 1u : 0u;
        }
        EXPECT_EQ(named, 32u) << "every key names a node";
        const std::vector<BLPoint> everything = {BLPoint(0, 0), BLPoint(612, 0), BLPoint(612, 792), BLPoint(0, 792)};
        EXPECT_EQ(curvy::ShapeGeometry(*document.artwork()).keysInRegion(everything, curvy::RegionMode::Inside).size(), 32u) << "the whole page contains every shape";
        const std::vector<BLPoint> mine = {BLPoint(10, 170), BLPoint(620, 170), BLPoint(620, 700), BLPoint(10, 700)};
        EXPECT_EQ(curvy::ShapeGeometry(*document.artwork()).keysInRegion(mine, curvy::RegionMode::Inside).size(), 30u) << "the rectangle of the drag, in document units";
    }

    std::vector<std::pair<double, double>> path;
    for (int i = 0; i <= 40; ++i) {
        path.push_back({30.0 + 560.0 * double(i) / 40.0, 180.0 + 420.0 * double(i) / 40.0});
    }
    const auto started = std::chrono::steady_clock::now();
    drag(path);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    EXPECT_EQ(selection().items().size(), 30u) << "every stroke inside the rectangle is selected when the button is released";
    EXPECT_LT(seconds, 2.0) << "a drag of 40 moves took " << seconds << " s";
}

TEST_F(MarqueeTest, aRectangleThatOnlyCutsACircleTakesItOnlyWithTheSecondaryButton) {
    drag({{60.0, 60.0}, {80.0, 100.0}, {100.0, 140.0}});
    EXPECT_TRUE(selection().empty()) << "inside: the circle is only half in";
    drag({{60.0, 60.0}, {80.0, 100.0}, {100.0, 140.0}}, newui::mbmRightButton);
    EXPECT_EQ(selection().items().size(), 1u) << "touches";
}

TEST_F(MarqueeTest, aRegionInsideABigShapeTouchesItButDoesNotContainIt) {
    const jitnodes::GeometryHandle artwork = window().document().artwork();
    ASSERT_NE(artwork, nullptr);
    EXPECT_TRUE(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::rectRegion(95.0, 95.0, 105.0, 105.0), curvy::RegionMode::Inside).empty());
    EXPECT_EQ(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::rectRegion(95.0, 95.0, 105.0, 105.0), curvy::RegionMode::Touches).size(), 1u);
}

TEST_F(MarqueeTest, withoutTheTwoButtonRuleBothButtonsFollowTheContainmentSetting) {
    settings_.selectTwoButton = false;
    settings_.selectContainment = curvy::Settings::SelectContainment::Touches;
    drag({{60.0, 60.0}, {80.0, 100.0}, {100.0, 140.0}});
    EXPECT_EQ(selection().items().size(), 1u);
    settings_.selectContainment = curvy::Settings::SelectContainment::Inside;
    drag({{60.0, 60.0}, {80.0, 100.0}, {100.0, 140.0}});
    EXPECT_TRUE(selection().empty());
}

TEST_F(MarqueeTest, shiftAddsAndAltSubtracts) {
    press(100.0, 100.0);
    drag({{260.0, 60.0}, {300.0, 100.0}, {340.0, 140.0}}, newui::mbmLeftButton, newui::kmShift);
    EXPECT_EQ(selection().items().size(), 2u);
    drag({{260.0, 60.0}, {300.0, 100.0}, {340.0, 140.0}}, newui::mbmLeftButton, newui::kmAlt);
    EXPECT_EQ(selection().items().size(), 1u);
}

TEST_F(MarqueeTest, aPressWithoutADragIsTheClickThatClears) {
    press(100.0, 100.0);
    ASSERT_FALSE(selection().empty());
    drag({{600.0, 700.0}, {600.0, 700.0}});
    EXPECT_TRUE(selection().empty());
}

TEST_F(MarqueeTest, aDragThatStartsOnAShapeIsNotAMarquee) {
    drag({{100.0, 100.0}, {200.0, 100.0}, {340.0, 140.0}});
    EXPECT_EQ(selection().items().size(), 1u) << "the press selected the circle; nothing was dragged out";
}

TEST_F(MarqueeTest, anEllipseTakesWhatItsOutlineEncloses) {
    settings_.selectRegion = curvy::Settings::SelectRegion::Ellipse;
    drag({{40.0, 40.0}, {200.0, 100.0}, {360.0, 160.0}});
    EXPECT_EQ(selection().items().size(), 2u);
    drag({{40.0, 40.0}, {100.0, 100.0}, {160.0, 160.0}});
    EXPECT_EQ(selection().items().size(), 1u);
}

TEST_F(MarqueeTest, aFreehandLoopTakesWhatItEncloses) {
    settings_.selectRegion = curvy::Settings::SelectRegion::Freehand;
    const std::vector<std::pair<double, double>> diamond = {{60.0, 100.0}, {100.0, 60.0}, {140.0, 100.0}, {100.0, 140.0}, {60.0, 100.0}};
    drag(diamond);
    EXPECT_TRUE(selection().empty()) << "a diamond inside the circle's rim does not contain the circle";
    drag(diamond, newui::mbmRightButton);
    EXPECT_EQ(selection().items().size(), 1u);
}

TEST_F(MarqueeTest, aPolygonTakesOnePressPerCornerAndClosesWithEnter) {
    settings_.selectRegion = curvy::Settings::SelectRegion::Polygon;
    drag({{50.0, 50.0}, {50.0, 50.0}});
    EXPECT_TRUE(window().marquee().polygonOpen());
    drag({{160.0, 50.0}, {160.0, 50.0}});
    drag({{160.0, 150.0}, {160.0, 150.0}});
    drag({{50.0, 150.0}, {50.0, 150.0}});
    EXPECT_TRUE(window().marquee().polygonOpen());
    EXPECT_TRUE(window().marquee().canClose());
    EXPECT_TRUE(canvas().filterKey(0, newui::vkReturn));
    EXPECT_FALSE(window().marquee().active());
    EXPECT_EQ(selection().items().size(), 1u);
}

TEST_F(MarqueeTest, aPolygonClosesOnAPressNearItsFirstCorner) {
    settings_.selectRegion = curvy::Settings::SelectRegion::Polygon;
    drag({{50.0, 50.0}, {50.0, 50.0}});
    drag({{160.0, 50.0}, {160.0, 50.0}});
    drag({{160.0, 150.0}, {160.0, 150.0}});
    drag({{50.0, 150.0}, {50.0, 150.0}});
    EXPECT_TRUE(window().marquee().polygonOpen());
    drag({{52.0, 52.0}, {52.0, 52.0}});
    EXPECT_FALSE(window().marquee().active());
    EXPECT_EQ(selection().items().size(), 1u);
}

TEST_F(MarqueeTest, escapeCancelsAPolygon) {
    settings_.selectRegion = curvy::Settings::SelectRegion::Polygon;
    drag({{50.0, 50.0}, {50.0, 50.0}});
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(window().marquee().active());
    EXPECT_TRUE(selection().empty());
}

TEST_F(MarqueeTest, shiftMCyclesTheRegionShapeAndPlainMIsLeftToTheDimensionTool) {
    EXPECT_EQ(settings_.selectRegion, curvy::Settings::SelectRegion::Rectangle);
    EXPECT_FALSE(canvas().filterKey(0, newui::vkLetterM));
    EXPECT_EQ(settings_.selectRegion, curvy::Settings::SelectRegion::Rectangle);
    EXPECT_TRUE(canvas().filterKey(newui::kmShift, newui::vkLetterM));
    EXPECT_EQ(settings_.selectRegion, curvy::Settings::SelectRegion::Ellipse);
    canvas().filterKey(newui::kmShift, newui::vkLetterM);
    canvas().filterKey(newui::kmShift, newui::vkLetterM);
    canvas().filterKey(newui::kmShift, newui::vkLetterM);
    EXPECT_EQ(settings_.selectRegion, curvy::Settings::SelectRegion::Rectangle);
}

TEST_F(MarqueeTest, theRegionQueryReadsTheArtworkDirectly) {
    const jitnodes::GeometryHandle artwork = window().document().artwork();
    ASSERT_NE(artwork, nullptr);
    EXPECT_EQ(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::rectRegion(0.0, 0.0, 400.0, 200.0), curvy::RegionMode::Inside).size(), 2u);
    EXPECT_EQ(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::rectRegion(0.0, 0.0, 100.0, 200.0), curvy::RegionMode::Inside).size(), 0u);
    EXPECT_EQ(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::rectRegion(0.0, 0.0, 100.0, 200.0), curvy::RegionMode::Touches).size(), 1u);
    EXPECT_EQ(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::ellipseRegion(0.0, 0.0, 200.0, 200.0), curvy::RegionMode::Inside).size(), 1u);
    EXPECT_EQ(curvy::ShapeGeometry(*artwork).keysInRegion(curvy::ShapeGeometry::rectRegion(500.0, 500.0, 600.0, 600.0), curvy::RegionMode::Touches).size(), 0u);
    EXPECT_TRUE(curvy::ShapeGeometry(*artwork).keysInRegion({}, curvy::RegionMode::Touches).empty());
}

TEST_F(MarqueeTest, selectAllSelectsEveryShapeAndIsBoundToControlAInTheCanvasContext) {
    const curvy::CommandRegistry::Entry* entry = window().commands().find("edit.selectAll");
    ASSERT_NE(entry, nullptr);
    ASSERT_EQ(entry->bindings.size(), 1u);
    EXPECT_EQ(entry->bindings[0].context, "canvas");
    EXPECT_EQ(entry->bindings[0].key, std::uint32_t(newui::vkLetterA));
    EXPECT_EQ(entry->bindings[0].mask, std::uint32_t(newui::kmCtrl));
    window().runCommand("edit.selectAll");
    EXPECT_EQ(selection().items().size(), 2u);
}

TEST_F(MarqueeTest, undoAndRedoAreBoundGloballyAndTheTextVersionsInTheTextInputContext) {
    const auto contextOf = [this](const char* id, std::uint32_t key, std::uint32_t mask) {
        const curvy::CommandRegistry::Entry* entry = window().commands().find(id);
        EXPECT_NE(entry, nullptr) << id;
        if (entry != nullptr) {
            for (const auto& binding : entry->bindings) {
                if (binding.key == key && binding.mask == mask) {
                    return binding.context;
                }
            }
        }
        return std::string();
    };
    EXPECT_EQ(contextOf("edit.undo", newui::vkLetterZ, newui::kmCtrl), "global");
    EXPECT_EQ(contextOf("edit.redo", newui::vkLetterY, newui::kmCtrl), "global");
    EXPECT_EQ(contextOf("edit.redo", newui::vkLetterZ, newui::kmCtrl | newui::kmShift), "global");
    EXPECT_EQ(contextOf("text.undo", newui::vkLetterZ, newui::kmCtrl), "textInput");
    EXPECT_EQ(contextOf("text.redo", newui::vkLetterY, newui::kmCtrl), "textInput");
    EXPECT_EQ(contextOf("view.graph", newui::vkTab, 0), "graph");
}

TEST_F(MarqueeTest, theToolLettersAreBoundInTheCanvasAndTraceContextsAndNothingClashes) {
    const std::pair<const char*, std::pair<const char*, std::uint32_t>> letters[] = {
        {"tool.select", {"canvas", newui::vkLetterV}}, {"tool.dimension", {"canvas", newui::vkLetterM}}, {"tool.traceLine", {"trace", newui::vkLetterL}}, {"tool.traceRect", {"trace", newui::vkLetterR}},
        {"tool.traceEllipse", {"trace", newui::vkLetterE}}, {"tool.tracePolyline", {"trace", newui::vkLetterP}}, {"tool.traceCurve", {"trace", newui::vkLetterC}},
        {"tool.traceArc", {"trace", newui::vkLetterA}}, {"tool.traceDimension", {"trace", newui::vkLetterM}}, {"tool.traceSelect", {"trace", newui::vkLetterS}},
        {"tool.traceImage", {"trace", newui::vkLetterI}}, {"tool.tracePerspective", {"trace", newui::vkLetterG}},
        {"tool.rect", {"canvas", newui::vkLetterR}}, {"tool.ellipse", {"canvas", newui::vkLetterE}}};
    for (const auto& [id, where] : letters) {
        const curvy::CommandRegistry::Entry* entry = window().commands().find(id);
        ASSERT_NE(entry, nullptr) << id;
        ASSERT_EQ(entry->bindings.size(), 1u) << id;
        EXPECT_EQ(entry->bindings[0].context, where.first) << id;
        EXPECT_EQ(entry->bindings[0].key, where.second) << id;
        EXPECT_EQ(entry->bindings[0].mask, 0u) << id << ": a plain letter, so Shift+letter and Ctrl+letter stay free";
    }
    curvy::KeyMap keys;
    keys.setDefaults(window().commands());
    newui::ActionContextTree tree;
    tree.setParent(newui::ActionContext("canvas"), newui::ActionContext::global());
    tree.setParent(newui::ActionContext("graph"), newui::ActionContext::global());
    tree.setParent(newui::ActionContext("trace"), newui::ActionContext("canvas"));
    tree.setParent(newui::ActionContext("textInput"), newui::ActionContext::global());
    tree.setParent(newui::ActionContext("ring"), newui::ActionContext::global());
    for (const auto& conflict : keys.conflicts(tree)) {
        EXPECT_TRUE(conflict.shadows) << conflict.first.command << " and " << conflict.second.command << " share a key in one context";
    }
}

TEST_F(MarqueeTest, aScriptCanRegisterACommandWithAKeyAndRegisteringAgainReplacesIt) {
    TestOwner owner;
    auto& scratch = *owner.make<curvy::SketchDocument>();
    scratch.newBlank("Scratch", 100.0f, 100.0f);
    auto result = curvytest::sharedConsole().run(
        "import curvy.commands as c\n"
        "c.register('my.mark', 'Mark', lambda d: None, category='Mine', shortcut='Ctrl+K', context='canvas')", &scratch);
    ASSERT_TRUE(result.ok) << result.error;
    const curvy::CommandRegistry::Entry* entry = window().commands().find("my.mark");
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ("Mark", entry->title);
    EXPECT_EQ("Mine", entry->category);
    ASSERT_EQ(1u, entry->bindings.size());
    EXPECT_EQ("canvas", entry->bindings[0].context);
    EXPECT_EQ(newui::vkLetterK, entry->bindings[0].key);
    EXPECT_EQ(newui::kmCtrl, entry->bindings[0].mask);

    const std::size_t count = window().commands().all().size();
    result = curvytest::sharedConsole().run("c.register('my.mark', 'Mark again', lambda d: None)", &scratch);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(count, window().commands().all().size()) << "the same entry, not a second one";
    EXPECT_EQ("Mark again", window().commands().find("my.mark")->title);
    EXPECT_TRUE(window().commands().find("my.mark")->bindings.empty());

    result = curvytest::sharedConsole().run("c.register('edit.undo', 'Mine', lambda d: None)", &scratch);
    EXPECT_FALSE(result.ok) << "a built-in id cannot be taken over";
}

TEST_F(MarqueeTest, escapeClearsTheSelectionAndLeavesAnEmptyOneAlone) {
    press(100.0, 100.0);
    ASSERT_FALSE(selection().empty());
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_TRUE(selection().empty());
    EXPECT_FALSE(canvas().filterKey(0, newui::vkEscape)) << "nothing to clear: Escape is not used";
}

TEST_F(MarqueeTest, tabStepsToTheNextShapeAndShiftTabBackWrappingRound) {
    press(100.0, 100.0);
    ASSERT_EQ(selection().fill(), look_);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkTab));
    EXPECT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(selection().fill(), second_);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkTab));
    EXPECT_EQ(selection().fill(), look_) << "after the last shape it comes round to the first";
    EXPECT_TRUE(canvas().filterKey(newui::kmShift, newui::vkTab));
    EXPECT_EQ(selection().fill(), second_) << "Shift+Tab goes back, wrapping the other way";
}

TEST_F(MarqueeTest, tabWithNothingSelectedStillTogglesTheGraph) {
    ASSERT_TRUE(selection().empty());
    const bool before = window().graphShown();
    EXPECT_TRUE(canvas().filterKey(0, newui::vkTab));
    EXPECT_NE(window().graphShown(), before);
    EXPECT_TRUE(selection().empty());
}

TEST(MarqueeGesture, aDragPastTheThresholdMovesAndAFreehandCollectsItsPath) {
    curvy::Marquee marquee;
    marquee.begin(curvy::Settings::SelectRegion::Freehand, newui::Point(10.0f, 10.0f), curvy::RegionMode::Inside, curvy::SelectionModel::Combine::Replace, false);
    marquee.moveTo(newui::Point(11.0f, 10.0f));
    EXPECT_FALSE(marquee.moved());
    marquee.moveTo(newui::Point(20.0f, 10.0f));
    EXPECT_TRUE(marquee.moved());
    marquee.moveTo(newui::Point(20.0f, 30.0f));
    EXPECT_EQ(marquee.outline().size(), 3u);
    marquee.cancel();
    EXPECT_FALSE(marquee.active());
    EXPECT_TRUE(marquee.outline().empty());
}

TEST(MarqueeGesture, aRectangleOutlineSpansThePressAndThePointer) {
    curvy::Marquee marquee;
    marquee.begin(curvy::Settings::SelectRegion::Rectangle, newui::Point(10.0f, 20.0f), curvy::RegionMode::Touches, curvy::SelectionModel::Combine::Add, true);
    marquee.moveTo(newui::Point(50.0f, 60.0f));
    const std::vector<newui::Point> outline = marquee.outline();
    ASSERT_EQ(outline.size(), 4u);
    EXPECT_FLOAT_EQ(outline[2].x, 50.0f);
    EXPECT_FLOAT_EQ(outline[2].y, 60.0f);
    EXPECT_TRUE(marquee.ringOnClick());
    EXPECT_EQ(marquee.mode(), curvy::RegionMode::Touches);
    EXPECT_EQ(marquee.how(), curvy::SelectionModel::Combine::Add);
}

namespace {

    class CountingTool : public curvy::Tool {
    public:
        explicit CountingTool(std::string id) : id_(std::move(id)) {}
        std::string id() const override { return id_; }
        std::string title() const override { return id_; }
        void activate() override { ++activated; }
        void deactivate() override { ++deactivated; }
        int activated = 0;
        int deactivated = 0;

    private:
        std::string id_;
    };

}

TEST(ToolRegistryTest, theFirstToolIsCurrentAndSwitchingActivatesAndDeactivates) {
    curvy::ToolRegistry registry;
    EXPECT_EQ(registry.current(), nullptr);
    auto& first = static_cast<CountingTool&>(registry.add(std::make_unique<CountingTool>("a")));
    auto& second = static_cast<CountingTool&>(registry.add(std::make_unique<CountingTool>("b")));
    EXPECT_EQ(registry.current(), &first);
    EXPECT_EQ(first.activated, 1);
    EXPECT_EQ(registry.ids(), (std::vector<std::string>{"a", "b"}));

    EXPECT_TRUE(registry.setCurrent("b"));
    EXPECT_EQ(registry.current(), &second);
    EXPECT_EQ(first.deactivated, 1);
    EXPECT_EQ(second.activated, 1);
    EXPECT_FALSE(registry.setCurrent("nope"));
    EXPECT_EQ(registry.current(), &second);
    EXPECT_TRUE(registry.setCurrent("b")) << "already current: nothing to do";
    EXPECT_EQ(second.activated, 1);
    EXPECT_EQ(registry.find("a"), &first);
    EXPECT_EQ(registry.find("zzz"), nullptr);
}

TEST_F(CanvasSelectTest, theSelectToolIsRegisteredAndCurrent) {
    ASSERT_NE(window().tools().current(), nullptr);
    EXPECT_EQ(window().tools().current()->id(), "select");
    EXPECT_EQ(window().tools().find("select"), window().tools().current());
}

TEST_F(CanvasSelectTest, theSelectToolOffersItsSettingsAsOptions) {
    std::vector<curvy::ToolOption> options = window().tools().find("select")->options();
    ASSERT_EQ(options.size(), 7u);
    EXPECT_EQ(options[0].id, "transformMode");
    EXPECT_EQ(options[0].get(), 1.0) << "Local";
    options[0].set(0.0);
    EXPECT_EQ(window().graph().selectionModel().transformMode(), curvy::TransformMode::Object);
    EXPECT_EQ(options[0].reset, 1.0) << "Reset puts Local back";
    options[0].set(1.0);
    EXPECT_EQ(options[4].kind, curvy::ToolOption::Kind::Action);
    EXPECT_EQ(options[5].id, "scrubKeys");
    EXPECT_EQ(options[6].id, "scrubHints");
    EXPECT_TRUE(options[6].enabled());
    options[6].set(1.0);
    EXPECT_EQ(settings_.scrubHints, curvy::Settings::ScrubHints::KeysOnly);
    options[5].set(0.0);
    EXPECT_FALSE(settings_.scrubKeys);
    EXPECT_FALSE(options[6].enabled()) << "hints only matter while the keys scrub";
    EXPECT_EQ(options[1].id, "region");
    EXPECT_EQ(options[1].choices.size(), 4u);
    EXPECT_EQ(options[1].get(), 0.0);
    options[1].set(3.0);
    EXPECT_EQ(settings_.selectRegion, curvy::Settings::SelectRegion::Polygon);

    EXPECT_FALSE(options[3].enabled()) << "containment only matters when the two buttons are off";
    options[2].set(0.0);
    EXPECT_FALSE(settings_.selectTwoButton);
    EXPECT_TRUE(options[3].enabled());
    options[3].set(1.0);
    EXPECT_EQ(settings_.selectContainment, curvy::Settings::SelectContainment::Touches);
}

TEST_F(CanvasSelectTest, theOptionsCardIsBuiltFromTheOptionsAndChangesTheSettings) {
    EXPECT_FALSE(window().showToolOptions("nope", newui::Point(10.0f, 10.0f)));
    EXPECT_FALSE(window().optionsCard().isOpen());

    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    curvy::ToolOptionsCard& card = window().optionsCard();
    EXPECT_TRUE(card.isOpen());
    EXPECT_EQ(card.rowCount(), 7u);
    EXPECT_EQ(card.value(2), 1.0);
    for (std::size_t row = 0; row < card.rowCount(); ++row) {
        ASSERT_NE(card.controlOf(row), nullptr);
        EXPECT_TRUE(card.controlOf(row)->isVisible()) << "row " << row << ": a view made in code starts hidden";
    }

    auto* mode = dynamic_cast<newui::SegmentedControl*>(card.controlOf(0));
    ASSERT_NE(mode, nullptr);
    mode->setSelectedIndex(0);
    EXPECT_EQ(window().graph().selectionModel().transformMode(), curvy::TransformMode::Object) << "the mode's segment switches it";

    auto* region = dynamic_cast<newui::SegmentedControl*>(card.controlOf(1));
    ASSERT_NE(region, nullptr);
    region->setSelectedIndex(2);
    EXPECT_EQ(settings_.selectRegion, curvy::Settings::SelectRegion::Freehand) << "a click on the segment sets the option";

    auto* two = dynamic_cast<newui::Toggle*>(card.controlOf(2));
    ASSERT_NE(two, nullptr);
    two->setChecked(false);
    EXPECT_FALSE(settings_.selectTwoButton);

    card.apply(3, 1.0);
    EXPECT_EQ(settings_.selectContainment, curvy::Settings::SelectContainment::Touches);
    card.apply(2, 1.0);
    card.apply(3, 0.0);
    EXPECT_EQ(settings_.selectContainment, curvy::Settings::SelectContainment::Touches) << "greyed while the two buttons decide";
}

TEST_F(CanvasSelectTest, theCardIsAViewOfTheCanvasAndItsCloseButtonGivesTheKeysBackToTheCanvas) {
    curvy::ToolOptionsCard& card = window().optionsCard();
    EXPECT_EQ(card.parent(), &canvas());
    EXPECT_EQ(canvas().findView("toolOptionsCard"), &card);
    EXPECT_FALSE(card.isVisible());

    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    EXPECT_TRUE(card.isVisible());
    auto* close = dynamic_cast<newui::ToolbarButton*>(card.findView("optionsClose"));
    ASSERT_NE(close, nullptr);
    newui::RootView* root = canvas().rootView();
    ASSERT_NE(root, nullptr);
    root->setFocusedSubView(close);
    close->onClick(*close);
    EXPECT_FALSE(card.isOpen());
    EXPECT_FALSE(card.isVisible());
    EXPECT_EQ(root->focusedSubView(), newui::UIInputManager::instance().resolveClickFocusTarget(&canvas()));
    EXPECT_NE(root->focusedSubView(), close);
}

TEST_F(CanvasSelectTest, theCardsSelectByRowHasTwoButtonsAndResetLeavesItAlone) {
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    curvy::ToolOptionsCard& card = window().optionsCard();
    ASSERT_EQ(card.rowCount(), 7u);
    const newui::View* by = card.controlOf(4);
    ASSERT_NE(by, nullptr);
    EXPECT_EQ(by->name(), "option_selectBy");
    ASSERT_NE(card.footView(), nullptr);
    const newui::View* similar = by->parent()->findView("option_selectBy_1");
    ASSERT_NE(similar, nullptr);
    EXPECT_TRUE(similar->isVisible());
    EXPECT_GT(similar->bounds().left(), by->bounds().right() - 0.5f) << "the two buttons sit side by side";

    card.apply(4, 1.0);   // Similar: runs the command, which has nothing to say about the options themselves
    EXPECT_TRUE(card.isOpen());
}

TEST_F(CanvasSelectTest, everyRowAndTheFootLieInsideTheCardWithoutOverlap) {
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    curvy::ToolOptionsCard& card = window().optionsCard();
    const newui::Rect cardBounds = card.bounds();
    float previousBottom = 0.0f;   // row bounds are in the body, which starts under the 24 px head
    for (std::size_t row = 0; row < card.rowCount(); ++row) {
        const newui::View* holder = card.controlOf(row)->parent();
        ASSERT_NE(holder, nullptr);
        const newui::Rect b = holder->bounds();
        EXPECT_GE(b.top(), previousBottom - 0.5f) << "row " << row << " overlaps the one above";
        EXPECT_GT(b.height(), 10.0f) << "row " << row;
        EXPECT_LE(b.bottom(), cardBounds.height() - 24.0f - 24.0f - 7.0f + 0.5f) << "row " << row << " runs into the foot";
        previousBottom = b.bottom();
        EXPECT_TRUE(holder->isVisible()) << "row " << row;
    }
    newui::View* foot = card.footView();
    ASSERT_NE(foot, nullptr);
    EXPECT_TRUE(foot->isVisible());
    EXPECT_GE(foot->bounds().top(), previousBottom - 0.5f) << "the foot sits under the last row";
    EXPECT_GT(foot->bounds().height(), 10.0f);
    EXPECT_LE(foot->bounds().bottom(), cardBounds.height() - 24.0f + 0.5f);
}

TEST_F(CanvasSelectTest, theCardOpensBesideTheAnchorAndFlipsOrSlidesToStayInsideTheCanvas) {
    const newui::Rect client = canvas().getClientBounds();
    ASSERT_GT(client.width(), 400.0f);
    const newui::Point anchor(40.0f, 60.0f);
    ASSERT_TRUE(window().showToolOptions("select", anchor));
    newui::Rect card = window().optionsCard().bounds();
    EXPECT_GT(card.left(), anchor.x) << "to the right of the anchor";
    EXPECT_LT(card.left() - anchor.x, 30.0f) << "close to it";
    EXPECT_FALSE(card.contains(anchor));

    const newui::Point right(client.width() - 20.0f, 60.0f);
    ASSERT_TRUE(window().showToolOptions("select", right));
    card = window().optionsCard().bounds();
    EXPECT_LT(card.right(), right.x) << "no room on the right: it opens to the left";
    EXPECT_FALSE(card.contains(right));
    EXPECT_LE(card.right(), client.width());

    const newui::Point bottom(client.width() * 0.5f, client.height() - 5.0f);
    ASSERT_TRUE(window().showToolOptions("select", bottom));
    card = window().optionsCard().bounds();
    EXPECT_LE(card.bottom(), client.height()) << "a tall card slides up";
    EXPECT_GE(card.top(), 0.0f);
}

TEST_F(CanvasSelectTest, escapeAndAPressOutsideCloseTheOptionsCard) {
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(window().optionsCard().isOpen());

    ASSERT_TRUE(window().showToolOptions("select", newui::Point(10.0f, 10.0f)));
    press(600.0, 700.0);
    EXPECT_FALSE(window().optionsCard().isOpen());
}

TEST_F(CanvasSelectTest, theOptionsCommandOfTheSelectSlotOpensTheCard) {
    window().runCommand("options.select");
    EXPECT_TRUE(window().optionsCard().isOpen());
    EXPECT_EQ(window().optionsCard().toolId(), "select");
}

namespace {

    class RingChoiceTest : public CanvasSelectTest {
    protected:
        // Leaves the pointer at a document point (a click that selects nothing there), then opens the ring as Space would.
        std::string ringAt(double x, double y) {
            press(x, y);
            canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, 0);
            window().openRing(false);
            return window().menu().isOpen() ? window().menu().ring().title : std::string();
        }
    };

}

TEST_F(RingChoiceTest, overAShapeItIsTheObjectRingAndTheShapeIsSelected) {
    selection().clear();
    EXPECT_EQ(ringAt(100.0, 100.0), "Object");
    EXPECT_EQ(selection().items().size(), 1u);
}

TEST_F(RingChoiceTest, overTheEmptyPageItIsTheCreationRing) {
    EXPECT_EQ(ringAt(400.0, 500.0), "Create");
}

TEST_F(RingChoiceTest, overTheWorkspaceAroundThePageItIsTheDocumentRing) {
    EXPECT_EQ(ringAt(-60.0, -60.0), "Document");
}

TEST_F(RingChoiceTest, theCreationRingsSelectSlotHasAnOptionBoxAndPicksTheSelectTool) {
    ASSERT_EQ(ringAt(400.0, 500.0), "Create");
    const auto& slots = window().menu().ring().slots;
    const auto select = std::find_if(slots.begin(), slots.end(), [](const curvy::RadialSlot& slot) { return slot.label == "Select"; });
    ASSERT_NE(select, slots.end());
    EXPECT_EQ(select->command, "tool.select");
    EXPECT_EQ(select->optionsCommand, "options.select");

    window().runCommand("tool.select");
    EXPECT_EQ(window().tools().current()->id(), "select");
}

TEST_F(RingChoiceTest, whileATraceToolIsCurrentTheTraceRingOpensEverywhereAndDoneLeavesIt) {
    window().runCommand("tool.traceLine");
    EXPECT_EQ(ringAt(100.0, 100.0), "Trace") << "even over a shape";
    EXPECT_EQ(ringAt(400.0, 500.0), "Trace");
    EXPECT_EQ(ringAt(-60.0, -60.0), "Trace") << "and over the grey workspace";
    window().menu().close();

    window().runCommand("tool.select");
    EXPECT_EQ(ringAt(400.0, 500.0), "Create");
}

TEST_F(RingChoiceTest, theTraceRingGroupsItsToolsIntoSubRingsThatGoBackToIt) {
    window().runCommand("tool.traceSelect");
    ASSERT_EQ(ringAt(400.0, 500.0), "Trace");
    std::vector<std::string> labels;
    for (const curvy::RadialSlot& slot : window().menu().ring().slots) {
        labels.push_back(slot.label);
    }
    EXPECT_EQ(labels, (std::vector<std::string>{"Draw", "Select", "Dimension", "Snap", "Perspective", "Done"}));

    for (const char* sub : {"ring.traceDraw", "ring.traceLayer"}) {
        window().runCommand(sub);
        ASSERT_TRUE(window().menu().isOpen()) << sub;
        EXPECT_EQ(window().menu().ring().hubCommand, "ring.trace") << sub;
    }

    window().runCommand("ring.traceDraw");
    EXPECT_TRUE(window().menu().commandEnabled("tool.traceLine"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.traceRect"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.traceEllipse"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.tracePolyline"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.traceCurve"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.traceArc"));
}

TEST_F(RingChoiceTest, theSnapSlotSwitchesSnappingAndItsOptionBoxOpensTheSnapCard) {
    window().runCommand("tool.traceSelect");
    ASSERT_EQ(ringAt(400.0, 500.0), "Trace");
    const auto& slots = window().menu().ring().slots;
    const auto snap = std::find_if(slots.begin(), slots.end(), [](const curvy::RadialSlot& slot) { return slot.label == "Snap"; });
    ASSERT_NE(snap, slots.end());
    EXPECT_EQ(snap->command, "snap.toggle");
    EXPECT_EQ(snap->optionsCommand, "options.snap");
    window().menu().close();

    EXPECT_TRUE(window().settings().snap.enabled);
    window().runCommand("snap.toggle");
    EXPECT_FALSE(window().settings().snap.enabled);
    window().runCommand("snap.toggle");
    EXPECT_TRUE(window().settings().snap.enabled);

    ASSERT_TRUE(window().showToolOptions("snap", newui::Point(10.0f, 10.0f)));
    curvy::ToolOptionsCard& card = window().optionsCard();
    EXPECT_EQ(card.rowCount(), 12u);
    card.apply(0, 0.0);   // master off
    EXPECT_FALSE(window().settings().snap.enabled);
    card.apply(1, 0.0);   // greyed while snapping is off: refused
    EXPECT_TRUE(window().settings().snap.artwork);
    card.apply(0, 1.0);
    card.apply(1, 0.0);
    EXPECT_FALSE(window().settings().snap.artwork);
    card.apply(2, 0.0);
    EXPECT_FALSE(window().settings().snap.smartGuides);
    card.apply(3, 1.0);
    EXPECT_TRUE(window().settings().snap.lockedArtwork);
    card.apply(5, 0.0);
    EXPECT_FALSE(window().settings().snap.edges);
}

TEST_F(RingChoiceTest, everyControlOnTheSnapCardHasAStandardSize) {
    ASSERT_TRUE(window().showToolOptions("snap", newui::Point(10.0f, 10.0f)));
    curvy::ToolOptionsCard& card = window().optionsCard();
    ASSERT_EQ(card.rowCount(), 12u);
    for (std::size_t row = 0; row < card.rowCount(); ++row) {
        const newui::View* toggle = card.controlOf(row);
        ASSERT_NE(toggle, nullptr);
        EXPECT_FLOAT_EQ(toggle->bounds().width(), 18.0f) << "row " << row << " check box width (the Settings dialog's size)";
        EXPECT_FLOAT_EQ(toggle->bounds().height(), 18.0f) << "row " << row << " check box height";
        EXPECT_FLOAT_EQ(toggle->parent()->bounds().height(), 24.0f) << "row " << row << " is one standard control height";
    }
}

TEST_F(RingChoiceTest, theDocumentRingEntersTheTraceModeAndTheRulersRingNoLongerCarriesTraceTools) {
    ASSERT_EQ(ringAt(-60.0, -60.0), "Document");
    const auto& slots = window().menu().ring().slots;
    const auto trace = std::find_if(slots.begin(), slots.end(), [](const curvy::RadialSlot& slot) { return slot.label == "Trace"; });
    ASSERT_NE(trace, slots.end());
    window().runCommand(trace->command);
    EXPECT_EQ(window().tools().current()->id(), "traceLine");

    window().runCommand("ring.rulers");
    EXPECT_EQ(window().menu().ring().slots.size(), 11u);
}

TEST_F(RingChoiceTest, theLayerRingLocksAndClearsTheTraceLayer) {
    window().runCommand("trace.lock");
    EXPECT_TRUE(window().document().trace().locked());
    window().runCommand("trace.lock");
    EXPECT_FALSE(window().document().trace().locked());
    EXPECT_NO_THROW(window().runCommand("trace.clear"));
}

TEST_F(RingChoiceTest, onlyWhatIsRegisteredIsWired) {
    for (const char* command : {"file.open", "file.save", "new.a4", "ring.create", "tool.select", "options.select", "select.by",
                                "dialog.settings", "graph.bypass", "view.theme", "view.toggleRulers", "trace.toggleGuides", "trace.lock", "trace.clear",
                                "edit.delete", "arrange.bringToFront", "arrange.sendToBack", "edit.duplicate", "object.group", "tool.rect",
                                "tool.ellipse", "options.rect", "tool.polygon", "tool.star", "tool.line", "options.polygon", "options.star",
                                "file.exportPdf", "tool.text"}) {
        EXPECT_TRUE(window().commandWired(command)) << command;
    }
    for (const char* command : {"ring.select", "ring.traceSnap", "tool.scissors", "file.exportEps", "file.exportArtboards", "dialog.shape",
                                "dialog.object", ""}) {
        EXPECT_FALSE(window().commandWired(command)) << command;
    }
}

TEST_F(RingChoiceTest, everyRingAndPageCommandIsRegisteredAndEveryEntryHasATitleAndCategory) {
    for (const char* command : {"ring.new", "ring.create", "ring.document", "ring.export", "ring.import", "ring.view", "ring.object", "ring.arrange",
                                "ring.rulers", "ring.trace", "ring.traceDraw", "ring.traceLayer", "ring.timeline", "ring.timelineEase", "ring.timelineScale",
                                "ring.timelineRows", "new.letter", "new.a4", "new.fullhd", "new.square"}) {
        EXPECT_TRUE(window().commands().has(command)) << command;
    }
    for (const curvy::CommandRegistry::Entry& entry : window().commands().all()) {
        EXPECT_FALSE(entry.title.empty()) << entry.id;
        EXPECT_FALSE(entry.category.empty()) << entry.id;
    }
    EXPECT_TRUE(window().commands().find("view.theme")->allowedWhileBusy);
    EXPECT_TRUE(window().commands().find("ring.view")->allowedWhileBusy);
    EXPECT_FALSE(window().commands().find("file.save")->allowedWhileBusy);
}

TEST_F(RingChoiceTest, everyRingSlotHubAndOptionBoxCommandIsRegisteredAndTheUnbuiltOnesAreDisabledPlannedEntries) {
    std::set<std::string> planned;
    for (const char* ring : {"ring.new", "ring.create", "ring.document", "ring.export", "ring.import", "ring.view", "ring.object", "ring.arrange",
                             "ring.rulers", "ring.trace", "ring.traceDraw", "ring.traceLayer", "ring.timeline", "ring.timelineEase",
                             "ring.timelineScale", "ring.timelineRows", "ring.newArtboard", "ring.artboard", "ring.text", "ring.textAnimate"}) {
        window().runCommand(ring);
        const curvy::RadialRing& open = window().menu().ring();
        std::vector<std::string> commands = {open.hubCommand};
        for (const curvy::RadialSlot& slot : open.slots) {
            commands.push_back(slot.command);
            commands.push_back(slot.optionsCommand);
        }
        for (const std::string& command : commands) {
            if (command.empty()) {
                continue;
            }
            const curvy::CommandRegistry::Entry* entry = window().commands().find(command);
            ASSERT_NE(entry, nullptr) << ring << " has a slot for " << command << " that is not registered";
            if (entry->planned) {
                planned.insert(command);
                EXPECT_FALSE(window().commands().enabled(command)) << command;
                EXPECT_FALSE(window().commandWired(command)) << command;
            }
        }
        window().menu().handleEscape();
    }
    for (const char* command : {"file.exportEps", "file.exportArtboards", "dialog.shape"}) {
        EXPECT_TRUE(planned.count(command) == 1) << command;
    }
    EXPECT_EQ(planned.count("tool.text"), 0u) << "built in TX-12";
    EXPECT_EQ(planned.count("doc.newArtboard"), 0u) << "built in EX-22";
    EXPECT_EQ(planned.count("tool.rect"), 0u) << "built in TC-14";
    for (const char* command : {"tool.polygon", "tool.star", "tool.line", "options.polygon", "options.star"}) {
        EXPECT_EQ(planned.count(command), 0u) << command << " built in TC-15";
    }
    EXPECT_EQ(planned.count("tool.ellipse"), 0u);
    EXPECT_EQ(planned.count("timeline.curves"), 0u) << "built in stage 5";
    EXPECT_EQ(planned.count("timeline.fullView"), 0u);
    EXPECT_EQ(planned.count("tool.select"), 0u);
    EXPECT_EQ(planned.count("file.open"), 0u);
    EXPECT_EQ(planned.count("arrange.sendToBack"), 0u) << "built in ED-05";
    EXPECT_EQ(planned.count("edit.duplicate"), 0u) << "built in ED-02";
    EXPECT_EQ(planned.count("object.group"), 0u) << "built in ED-04";
}

TEST_F(RingChoiceTest, runningAPlannedCommandOnlySaysItIsNotBuilt) {
    window().runCommand("tool.scissors");
    EXPECT_EQ(window().tools().current()->id(), "select");
    EXPECT_EQ(window().workspace().hintKeys(), "The scissors tool is not built yet");
    window().runCommand("file.exportEps");
    EXPECT_EQ(window().workspace().hintKeys(), "Export EPS is not built yet");
}

TEST_F(RingChoiceTest, runCommandRunsARegisteredHandlerAndAnUnknownOneIsHarmless) {
    window().runCommand("trace.lock");
    EXPECT_TRUE(window().document().trace().locked());
    window().runCommand("trace.lock");
    EXPECT_FALSE(window().document().trace().locked());
    EXPECT_NO_THROW(window().runCommand("tool.scissors"));
    EXPECT_NO_THROW(window().runCommand("no.suchCommand"));
}

TEST_F(RingChoiceTest, theCardOpensBesideTheOptionBoxThatWasChosen) {
    ASSERT_EQ(ringAt(400.0, 500.0), "Create");
    EXPECT_TRUE(window().menu().handleKey("V", true));
    ASSERT_TRUE(window().optionsCard().isOpen());
    const newui::Point anchor = window().menu().optionAnchor();
    const newui::Rect card = window().optionsCard().bounds();
    EXPECT_FALSE(card.contains(anchor)) << "the card does not cover the box that opened it";
    const float nearestX = anchor.x < card.left() ? card.left() - anchor.x : anchor.x - card.right();
    EXPECT_LT(nearestX, 30.0f) << "and it is right next to it";
}

TEST_F(RingChoiceTest, aSlotThatIsNotBuiltDoesNothingAndTheRingStaysOpen) {
    window().runCommand("ring.export");
    EXPECT_FALSE(window().menu().commandEnabled("file.exportEps"));
    EXPECT_TRUE(window().menu().handleKey("E")) << "the key is taken, but nothing runs";
    EXPECT_TRUE(window().menu().isOpen());
    window().menu().handleEscape();

    ASSERT_EQ(ringAt(400.0, 500.0), "Create");
    EXPECT_TRUE(window().menu().commandEnabled("tool.text")) << "built in TX-12";
    EXPECT_TRUE(window().menu().commandEnabled("tool.select"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.rect"));
    EXPECT_TRUE(window().menu().commandEnabled("tool.star")) << "built in TC-15";
    EXPECT_TRUE(window().menu().handleKey("V"));
    EXPECT_FALSE(window().menu().isOpen());
    EXPECT_EQ(window().tools().current()->id(), "select");

    ASSERT_EQ(ringAt(400.0, 500.0), "Create");
    EXPECT_TRUE(window().menu().handleKey("R"));
    EXPECT_FALSE(window().menu().isOpen());
    EXPECT_EQ(window().tools().current()->id(), "rect") << "the Create ring's R picks the rectangle tool (TC-14)";

    for (const auto& [key, tool] : std::vector<std::pair<std::string, std::string>>{{"P", "polygon"}, {"S", "star"}, {"L", "line"}, {"T", "text"}}) {
        ASSERT_EQ(ringAt(400.0, 500.0), "Create");
        EXPECT_TRUE(window().menu().handleKey(key));
        EXPECT_FALSE(window().menu().isOpen());
        EXPECT_EQ(window().tools().current()->id(), tool) << "the Create ring's " << key;
    }
}

TEST_F(RingChoiceTest, theTwelveSlotCreateRingIsDenseAndReachesItsOuterPills) {
    ASSERT_EQ(ringAt(400.0, 500.0), "Create");
    curvy::RadialMenu& menu = window().menu();
    ASSERT_EQ(menu.ring().slots.size(), 12u);
    EXPECT_GT(menu.reachLimit(), curvy::radiallayout::reach);
    const newui::Point pill = curvy::radiallayout::pillCenter(2, 12);
    const newui::Point outer(menu.center().x + pill.x + float(curvy::radiallayout::slotWidth) * 0.5f - 4.0f, menu.center().y + pill.y);
    EXPECT_GT(std::hypot(double(outer.x - menu.center().x), double(outer.y - menu.center().y)), curvy::radiallayout::reach);
    EXPECT_EQ(menu.slotAtPoint(outer), 2) << "the far end of a pushed-out pill still picks its slot";
}

TEST(RadialLayoutTest, anOptionBoxSitsInsideTheSlotAtItsOuterEnd) {
    const int count = 8;
    for (int i = 0; i < count; ++i) {
        const newui::Point slot = curvy::radiallayout::slotCenter(i, count);
        const newui::Point box = curvy::radiallayout::optionBoxCenter(i, count);
        EXPECT_FLOAT_EQ(box.y, slot.y);
        EXPECT_LT(std::fabs(box.x - slot.x), curvy::radiallayout::slotWidth * 0.5f);
        if (curvy::radiallayout::slotOnLeft(i, count)) {
            EXPECT_LT(box.x, slot.x);
        } else {
            EXPECT_GT(box.x, slot.x);
        }
    }
    EXPECT_TRUE(curvy::radiallayout::slotOnLeft(6, count)) << "the slot at nine o'clock is on the left";
    EXPECT_FALSE(curvy::radiallayout::slotOnLeft(2, count));
}

TEST(RadialLayoutTest, aRingOfEightOrFewerKeepsItsLayout) {
    using namespace curvy::radiallayout;
    for (int count = 1; count <= denseCount; ++count) {
        EXPECT_DOUBLE_EQ(radiusFor(count), ringRadius);
        EXPECT_DOUBLE_EQ(pillWidth(count, 400.0), slotWidth) << "a long label does not grow the pill";
        for (int i = 0; i < count; ++i) {
            const newui::Point at = slotCenter(i, count);
            const newui::Point pill = pillCenter(i, count, 0.0, 300.0);
            EXPECT_FLOAT_EQ(pill.x, at.x);
            EXPECT_FLOAT_EQ(pill.y, at.y);
        }
    }
    curvy::RadialRing ring;
    ring.slots.resize(8);
    EXPECT_DOUBLE_EQ(phaseOf(ring), 0.0);
}

TEST(RadialLayoutTest, aDenseRingIsLargerAndAnEvenOneIsTurnedHalfASlot) {
    using namespace curvy::radiallayout;
    curvy::RadialRing ring;
    ring.slots.resize(12);
    EXPECT_DOUBLE_EQ(radiusFor(12), denseRadius);
    EXPECT_DOUBLE_EQ(phaseOf(ring), 0.5 / 12.0);
    const double phase = phaseOf(ring);
    for (int i = 0; i < 12; ++i) {
        EXPECT_GT(std::fabs(slotCenter(i, 12, phase).x), 0.2 * denseRadius) << "no slot straight up or down, slot " << i;
    }
    ring.slots.resize(9);
    EXPECT_DOUBLE_EQ(phaseOf(ring), 0.0) << "an odd count keeps a slot at the top";
    ring.bottomSlot = 3;
    EXPECT_DOUBLE_EQ(phaseOf(ring), ring.phase()) << "a ring's own bottomSlot wins";
}

TEST(RadialLayoutTest, aDenseRingPushesSidePillsOutwardAndGrowsLongLabelsOutwardOnly) {
    using namespace curvy::radiallayout;
    const int count = 12;
    const double phase = 0.5 / count;
    for (int i = 0; i < count; ++i) {
        const newui::Point at = slotCenter(i, count, phase);
        const newui::Point pill = pillCenter(i, count, phase);
        const double side = at.x < 0.0f ? -1.0 : 1.0;
        EXPECT_FLOAT_EQ(pill.y, at.y);
        EXPECT_GE(side * (pill.x - at.x), densePush - 0.01) << "slot " << i;
        EXPECT_GE(side * pill.x - slotWidth * 0.5, 6.0 - 0.01) << "the pill never crosses the middle, slot " << i;
        const double wide = slotWidth + 40.0;
        const newui::Point longer = pillCenter(i, count, phase, wide);
        EXPECT_NEAR(side * pill.x - slotWidth * 0.5, side * longer.x - wide * 0.5, 0.01) << "the inner end stays put, slot " << i;
        const newui::Point box = optionBoxCenter(i, count, phase, wide);
        EXPECT_NEAR(side * (box.x - longer.x), wide * 0.5 - 17.0, 0.01) << "the option box follows the outer end, slot " << i;
    }
    const newui::Point top = pillCenter(0, 9, 0.0);
    EXPECT_FLOAT_EQ(top.x, slotCenter(0, 9).x) << "an odd ring's top slot stays centred";
    EXPECT_GT(pillWidth(count, 200.0), slotWidth);
    EXPECT_DOUBLE_EQ(pillWidth(count, 10.0), slotWidth);
}

TEST(RadialLayoutTest, slotAtPicksPastTheDefaultReachWhenGivenALongerOne) {
    using namespace curvy::radiallayout;
    EXPECT_EQ(slotAt(240.0, 0.0, 12, 0.0), outside);
    EXPECT_EQ(slotAt(240.0, 0.0, 12, 0.0, 260.0), 3);
}

TEST_F(CanvasSelectTest, theBodyOfTheCardIsAsTallAsItsRowsAndFootSoNothingIsClipped) {
    ASSERT_TRUE(window().showToolOptions("select", newui::Point(40.0f, 60.0f)));
    curvy::ToolOptionsCard& card = window().optionsCard();
    const newui::View* body = card.footView()->parent();
    ASSERT_NE(body, nullptr);
    EXPECT_GE(body->bounds().height(), card.footView()->bounds().bottom()) << "a child below the body's bottom edge is not painted";
    EXPECT_NEAR(body->bounds().bottom(), card.bounds().height(), 1.0f);
}

TEST_F(CanvasSelectTest, ctrlGGroupsTheSelectionAndCtrlShiftGUngroupsItKeepingThePlace) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    curvy::SketchDocument& document = window().document();
    ASSERT_TRUE(press(100.0, 100.0));
    ASSERT_TRUE(press(300.0, 100.0, newui::kmShift));
    ASSERT_EQ(selection().items().size(), 2u);
    frame_.rootView().setFocusedSubView(&canvas());

    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterG));
    ASSERT_EQ(document.itemsOf(layer_).size(), 1u);
    const curvy::NodeRef group = document.itemsOf(layer_).front();
    EXPECT_TRUE(document.node(group).hasTag(curvy::groupTag));
    EXPECT_EQ(document.undoStack().undoDescription(), "Group");
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(selection().items().front(), group) << "the new group is selected";

    document.setObjectTransform(group, {{"tx", 25.0f}});
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl | newui::kmShift, newui::vkLetterG));
    ASSERT_EQ(document.itemsOf(layer_).size(), 2u);
    EXPECT_EQ(document.undoStack().undoDescription(), "Ungroup");
    EXPECT_EQ(selection().items().size(), 2u) << "the released items are selected";
    for (const curvy::NodeRef& item : document.itemsOf(layer_)) {
        EXPECT_NEAR(document.node(document.ownTransformOf(item)).transformOffset().e, 25.0, 1e-4) << "the group's move went into each item";
    }
}

TEST_F(CanvasSelectTest, aGroupLogsThePathsItRewritesAndARefusedUngroupSaysWhy) {
    curvy::SketchDocument& document = window().document();
    ASSERT_TRUE(press(100.0, 100.0));
    document.node(document.itemOf(look_)).setExpression("tx", "parent.ty + 30");   // the shape object reads its layer
    curvy::MessageLog& log = window().activity().log();
    std::size_t logged = log.messages().size();
    window().runCommand("object.group");
    ASSERT_EQ(selection().items().size(), 1u);
    const curvy::NodeRef group = selection().items().front();
    ASSERT_TRUE(document.node(group).hasTag(curvy::groupTag)) << "grouped: the expression is rewritten, not refused";
    ASSERT_EQ(document.itemsOf(group).size(), 1u);
    const curvy::NodeRef item = document.itemsOf(group).front();
    EXPECT_EQ(document.node(item).expression("tx"), "ch(\"../../ty\") + 30") << "it still reads the layer";
    ASSERT_GT(log.messages().size(), logged);
    EXPECT_NE(log.messages().back().text.find("Rewrote a parameter path"), std::string::npos) << log.messages().back().text;

    document.node(item).setExpression("tx", "parent.tx + 30");   // now it reads the group, which an ungroup takes away
    logged = log.messages().size();
    window().runCommand("object.ungroup");
    EXPECT_TRUE(document.hasNode(group) && document.node(group).hasTag(curvy::groupTag)) << "nothing was ungrouped";
    ASSERT_EQ(log.messages().size(), logged + 1);
    EXPECT_NE(log.messages().back().text.find("parent."), std::string::npos) << log.messages().back().text;
}
