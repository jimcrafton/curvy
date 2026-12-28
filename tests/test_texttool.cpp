#include "curvy/base/utf8.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/textsection.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/tools/texttool.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "testsupport.h"

#include <jitnodes/core/matrix2d.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using namespace newui;

    // TX-12: the Text tool and typing on the canvas.
    class TextToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Texts", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().runCommand("tool.text");
            frame_.rootView().setFocusedSubView(&canvas());
            curvy::CanvasInputController& controller = window().canvasInput();
            setting_ = controller.setClipboard.add([this](curvy::CanvasInputController&, const std::string& text) {
                clipboard_ = text;
                return SyncReturn(SyncReturn::Handled);
            });
            getting_ = controller.getClipboard.add([this](curvy::CanvasInputController&, std::string& text) {
                text = clipboard_;
                return SyncReturn(SyncReturn::Handled);
            });
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::TextTool& tool() { return window().canvasInput().textTool(); }
        curvy::TextEditor& editor() { return tool().editor(); }
        std::string current() { return window().tools().current()->id(); }
        UndoStack& undo() { return document().undoStack(); }

        Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return Point(float(p.x), float(p.y));
        }
        void press(double x, double y, std::uint32_t keys = 0) { window().pressed(pen_, at(x, y), mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t buttons = mbmLeftButton, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), buttons, keys); }
        void release(double x, double y, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), at(x, y), mbmLeftButton, keys); }
        void click(double x, double y, std::uint32_t keys = 0) {
            press(x, y, keys);
            release(x, y, keys);
        }
        void drag(double x1, double y1, double x2, double y2, std::uint32_t keys = 0) {
            press(x1, y1, keys);
            moveTo((x1 + x2) / 2.0, (y1 + y2) / 2.0, mbmLeftButton, keys);
            moveTo(x2, y2, mbmLeftButton, keys);
            release(x2, y2, keys);
        }
        void type(const std::string& text) {
            for (const char c : text) {
                canvas().onKeyPress(canvas(), 0, c, 1, 0);
            }
        }
        // As the window sends it: the key map first, then the canvas's filter.
        bool key(std::uint32_t vk, std::uint32_t mask = 0) {
            return UIInputManager::instance().routeHotkeyDown(&frame_.rootView(), mask, vk) ||
                   canvas().onKeyFilter.syncCallFirst(canvas(), mask, vk).handled();
        }
        curvy::DocumentsController& documents() {
            for (Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::DocumentsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no DocumentsController");
        }
        std::vector<NodeRef> texts() { return document().texts(); }
        const jitnodes::Node& inner(const NodeRef& text) { return document().node(document().textNodeOf(text)); }
        std::string says(const NodeRef& text) { return inner(text).getString("text"); }
        // The document place of the caret before a character.
        BLPoint placeOf(const NodeRef& text, std::size_t character) {
            const BLBox box = curvy::TextCarets(curvy::textLayoutOf(inner(text))).caretAt(character);
            const auto [x, y] = document().textToDocument(text).apply(box.x0, (box.y0 + box.y1) / 2.0);
            return BLPoint(x, y);
        }
        NodeRef typed(const std::string& text, double x = 100.0, double y = 200.0) {
            click(x, y);
            type(text);
            key(vkEscape);
            return texts().empty() ? curvy::kNoNode : texts().back();
        }

        PenState pen_;
        std::string clipboard_;
        ScopedConnection setting_;
        ScopedConnection getting_;
    };

}

TEST_F(TextToolTest, theUndoBudgetWaitsForTheTypingToEnd) {
    for (int i = 0; i < 20; ++i) {
        document().addLayer();
    }
    settings_.undoMemoryMegabytes = 0;
    curvytest::settleRunLoop();
    EXPECT_GT(undo().undoCount(), 1u) << "0 is no limit";
    click(100.0, 200.0);
    ASSERT_TRUE(editor().active());
    undo().setMemoryLimit(1);
    const std::size_t steps = undo().undoCount();
    type("Hello");
    curvytest::settleRunLoop();
    EXPECT_EQ(undo().undoCount(), steps);
    settings_.undoMemoryMegabytes = 1;
    key(vkEscape);
    ASSERT_EQ(texts().size(), 1u);
    EXPECT_EQ(says(texts()[0]), "Hello");
    undo().undo();
    EXPECT_TRUE(texts().empty()) << "the text is one step";
}

TEST_F(TextToolTest, aClickStartsPointTextAndEscapeMakesItOneStep) {
    const std::size_t steps = undo().depth();
    click(100.0, 200.0);
    ASSERT_TRUE(editor().active());
    EXPECT_EQ(canvas().textInputClient(), &editor());
    type("Hello you");
    key(vkEscape);
    EXPECT_FALSE(editor().active());
    EXPECT_EQ(canvas().textInputClient(), nullptr);
    ASSERT_EQ(texts().size(), 1u);
    EXPECT_EQ(says(texts()[0]), "Hello you");
    EXPECT_FALSE(document().isAreaText(texts()[0]));
    EXPECT_NEAR(inner(texts()[0]).getFloat("x"), 100.0f, 0.6f);
    EXPECT_NEAR(inner(texts()[0]).getFloat("y"), 200.0f, 0.6f);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Add Text");
    EXPECT_EQ(current(), "text");
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(document().itemOf(selection().items()[0]), texts()[0]);
    undo().undo();
    EXPECT_TRUE(texts().empty());
    undo().redo();
    ASSERT_EQ(texts().size(), 1u);
    EXPECT_EQ(says(texts()[0]), "Hello you");
}

TEST_F(TextToolTest, aNewTextIsFilledAlsoWhenTheNextShapeHasOnlyAStroke) {
    const curvy::SketchDocument::PathLook next = settings_.nextShapeLook();
    ASSERT_FALSE(next.hasFill);
    ASSERT_TRUE(next.hasStroke);
    const NodeRef text = typed("Hello");
    const jitnodes::Network& chain = *document().node(text).childNetwork();
    int fills = 0, strokes = 0;
    for (const jitnodes::NodeId id : chain.nodeIds()) {
        fills += chain.node(id).typeName() == "curvyFill" ? 1 : 0;
        strokes += chain.node(id).typeName() == "curvyStroke" ? 1 : 0;
        if (chain.node(id).typeName() == "curvyFill") {
            EXPECT_NEAR(chain.node(id).getFloat("r"), next.stroke.r, 1e-3f);
        }
    }
    EXPECT_EQ(fills, 1);
    EXPECT_EQ(strokes, 0);
}

TEST_F(TextToolTest, aTextLeftEmptyIsGoneWithoutAStep) {
    const std::size_t steps = undo().depth();
    click(100.0, 200.0);
    ASSERT_TRUE(editor().active());
    key(vkEscape);
    EXPECT_TRUE(texts().empty());
    EXPECT_EQ(undo().depth(), steps);
    click(100.0, 200.0);
    type("ab");
    key(vkBackSpace);
    key(vkBackSpace);
    click(400.0, 500.0);
    EXPECT_FALSE(editor().active()) << "a press elsewhere only ends it";
    EXPECT_TRUE(texts().empty());
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(TextToolTest, aDragMakesAreaTextThatWraps) {
    drag(100.0, 100.0, 250.0, 300.0, kmCtrl);
    ASSERT_TRUE(editor().active());
    type("one two three four five six");
    key(vkReturn, kmCtrl);
    EXPECT_FALSE(editor().active());
    ASSERT_EQ(texts().size(), 1u);
    const NodeRef text = texts()[0];
    ASSERT_TRUE(document().isAreaText(text));
    EXPECT_NEAR(inner(text).getFloat("width"), 150.0f, 0.6f);
    EXPECT_NEAR(inner(text).getFloat("height"), 200.0f, 0.6f);
    EXPECT_GT(curvy::textLayoutOf(inner(text)).lines.size(), 2u);
    EXPECT_EQ(undo().undoDescription(), "Add Text");
}

TEST_F(TextToolTest, aClickOnATextEditsItThereAsOneStep) {
    const NodeRef text = typed("Hello");
    const std::size_t steps = undo().depth();
    const BLPoint place = placeOf(text, 2);
    click(place.x, place.y);
    ASSERT_TRUE(editor().active());
    EXPECT_EQ(editor().text(), text);
    EXPECT_EQ(editor().caret(), 2u);
    type("XY");
    key(vkEscape);
    EXPECT_EQ(says(text), "HeXYllo");
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Edit Text");
    undo().undo();
    EXPECT_EQ(says(text), "Hello");

    click(place.x, place.y);
    key(vkEscape);
    EXPECT_EQ(undo().depth(), steps) << "looking is no step";
}

TEST_F(TextToolTest, anExistingTextEmptiedIsDeletedAndUndoBringsItBack) {
    const NodeRef text = typed("Hello");
    const std::size_t steps = undo().depth();
    const BLPoint place = placeOf(text, 2);
    click(place.x, place.y);
    key(vkLetterA, kmCtrl);
    key(vkDelete);
    key(vkEscape);
    EXPECT_TRUE(texts().empty());
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();
    ASSERT_EQ(texts().size(), 1u);
    EXPECT_EQ(says(texts()[0]), "Hello");
}

TEST_F(TextToolTest, keysTypeInsteadOfRunningCommands) {
    click(100.0, 200.0);
    EXPECT_FALSE(UIInputManager::instance().routeHotkeyDown(&frame_.rootView(), 0, vkLetterV)) << "V is a letter now, not the Select tool";
    EXPECT_TRUE(key(vkLetterV));
    EXPECT_TRUE(key(vkSpaceBar));
    EXPECT_TRUE(key(vkTab));
    type("v w");
    EXPECT_EQ(current(), "text");
    key(vkReturn);
    type("x");
    key(vkEscape);
    ASSERT_EQ(texts().size(), 1u);
    EXPECT_EQ(says(texts()[0]), "v w\nx");
    EXPECT_TRUE(key(vkLetterV));
    EXPECT_EQ(current(), "select") << "and a shortcut again";
}

TEST_F(TextToolTest, theCaretMovesByCharactersWordsAndLines) {
    click(100.0, 200.0);
    type("one two");
    key(vkReturn);
    type("three");
    key(vkHome);
    EXPECT_EQ(editor().caret(), 8u);
    key(vkUpArrow);
    EXPECT_EQ(editor().caret(), 0u);
    key(vkRightArrow, kmCtrl);
    EXPECT_EQ(editor().caret(), 4u);
    key(vkEnd, kmShift);
    EXPECT_EQ(editor().anchor(), 4u);
    EXPECT_EQ(curvy::utf16ToUtf8(editor().selected()), "two");
    key(vkLeftArrow);
    EXPECT_EQ(editor().caret(), 4u) << "to the selection's start";
    key(vkLeftArrow, kmCtrl);
    EXPECT_EQ(editor().caret(), 0u);
    key(vkEnd, kmCtrl);
    EXPECT_EQ(editor().caret(), 13u);
    key(vkBackSpace, kmCtrl);
    key(vkUpArrow);
    key(vkEnd);
    key(vkBackSpace, kmCtrl);
    EXPECT_EQ(curvy::utf16ToUtf8(editor().content()), "one \n");
}

TEST_F(TextToolTest, upAndDownKeepTheirColumn) {
    click(100.0, 200.0);
    type("mmmmmm");
    key(vkReturn);
    type("i");
    key(vkReturn);
    type("mmmmmm");
    key(vkUpArrow);
    EXPECT_EQ(editor().caret(), 8u);
    key(vkUpArrow);
    EXPECT_EQ(editor().caret(), 6u);
}

TEST_F(TextToolTest, anAccentGoesBeforeItsLetterAndAnEmojiWhole) {
    click(100.0, 200.0);
    editor().insert(u"e\u0301");
    key(vkBackSpace);
    EXPECT_EQ(editor().content(), u"e");
    editor().insert(u"\U0001F44D\U0001F3FD");
    key(vkLeftArrow);
    EXPECT_EQ(editor().caret(), 1u);
    key(vkRightArrow);
    key(vkBackSpace);
    EXPECT_EQ(editor().content(), u"e");
    canvas().onKeyPress(canvas(), 0, 0x1F44D, 1, 0);
    EXPECT_EQ(editor().content(), u"e\U0001F44D");
}

TEST_F(TextToolTest, copyCutAndPaste) {
    click(100.0, 200.0);
    type("one two");
    key(vkLeftArrow, kmCtrl | kmShift);
    key(vkLetterC, kmCtrl);
    EXPECT_EQ(clipboard_, "two");
    key(vkLetterX, kmCtrl);
    EXPECT_EQ(editor().content(), u"one ");
    clipboard_ = "a\r\nb\tc\x01";
    key(vkLetterV, kmCtrl);
    EXPECT_EQ(editor().content(), u"one a\nb c");
    EXPECT_EQ(texts().size(), 1u) << "nothing was pasted as shapes";
}

TEST_F(TextToolTest, undoWhileTypingIsTheTextsOwn) {
    const std::size_t steps = undo().depth();
    click(100.0, 200.0);
    editor().insert(u"one");
    editor().insert(u" two");
    window().runCommand("text.undo");
    EXPECT_EQ(editor().content(), u"one");
    EXPECT_TRUE(key(vkLetterY, kmCtrl));
    EXPECT_EQ(editor().content(), u"one two");
    EXPECT_TRUE(key(vkLetterZ, kmCtrl));
    EXPECT_EQ(editor().content(), u"one");
    EXPECT_TRUE(editor().active());
    key(vkEscape);
    EXPECT_EQ(undo().depth(), steps + 1);
}

TEST_F(TextToolTest, aCommandEndsTheEditingFirst) {
    click(100.0, 200.0);
    type("Hello");
    window().runCommand("view.zoomIn");
    EXPECT_TRUE(editor().active()) << "the view may move";
    window().runCommand("edit.undo");
    EXPECT_FALSE(editor().active());
    EXPECT_TRUE(texts().empty()) << "the whole session is undone";
    click(100.0, 200.0);
    type("Hello");
    window().runCommand("tool.rect");
    EXPECT_FALSE(editor().active());
    EXPECT_EQ(current(), "rect");
    EXPECT_EQ(texts().size(), 1u);
}

TEST_F(TextToolTest, aDocumentPutInTheOthersPlaceIsNotTouched) {
    const NodeRef text = typed("Hello");
    ASSERT_TRUE(tool().edit(text));
    document().newBlank("Other", 300.0f, 300.0f);
    documents().onShowing(documents());
    EXPECT_FALSE(editor().active());
    EXPECT_TRUE(texts().empty());
    EXPECT_FALSE(document().isModified());
    EXPECT_EQ(canvas().textInputClient(), nullptr);
}

TEST_F(TextToolTest, closingAsksAboutWhatIsBeingTyped) {
    const NodeRef text = typed("Hello");
    const std::filesystem::path file = curvytest::tempFile("curvyTextTool.curvy");
    ASSERT_TRUE(document().save(file.u8string()));
    ASSERT_FALSE(document().isModified());
    ASSERT_TRUE(tool().edit(text));
    type(" you");
    documents().onBeforeDiscard(documents());   // what confirmDiscard does before it looks for unsaved changes
    EXPECT_TRUE(document().isModified());
    std::filesystem::remove(file);
    EXPECT_FALSE(editor().active());
    EXPECT_EQ(says(text), "Hello you");
}

TEST_F(TextToolTest, dragSelectsAndADoubleClickTakesAWord) {
    const NodeRef text = typed("one two six");
    const BLPoint from = placeOf(text, 1), to = placeOf(text, 6);
    press(from.x, from.y);
    moveTo(to.x, to.y);
    release(to.x, to.y);
    EXPECT_EQ(curvy::utf16ToUtf8(editor().selected()), "ne tw");
    const BLPoint middle = placeOf(text, 5);
    window().doubleClicked(pen_, at(middle.x, middle.y), mbmLeftButton, 0);
    EXPECT_EQ(curvy::utf16ToUtf8(editor().selected()), "two");
    const BLPoint start = placeOf(text, 0);
    click(start.x, start.y, kmShift);
    EXPECT_EQ(curvy::utf16ToUtf8(editor().selected()), "one ");
}

TEST_F(TextToolTest, theBadgeSaysWhatAClickDoes) {
    const NodeRef text = typed("Hello");
    moveTo(400.0, 500.0, 0);
    EXPECT_EQ(tool().badge(), "click to type");
    const BLPoint place = placeOf(text, 2);
    moveTo(place.x, place.y, 0);
    EXPECT_EQ(tool().badge(), "edit text");
    click(place.x, place.y);
    moveTo(place.x, place.y, 0);
    EXPECT_EQ(tool().badge(), "");
}

TEST_F(TextToolTest, aLockedTextIsLeftAlone) {
    const NodeRef text = typed("Hello");
    document().setObjectLocked(document().childrenOf().front(), true);
    EXPECT_FALSE(tool().edit(text));
    EXPECT_FALSE(editor().active());
}

TEST_F(TextToolTest, typingMovesTheKerningAlong) {
    const NodeRef text = typed("Wave");
    document().setGraphString(document().textNodeOf(text), "kerning", "2:50");
    ASSERT_TRUE(tool().edit(text));
    key(vkHome);
    type("A");
    EXPECT_EQ(inner(text).getString("kerning"), "3:50");
    window().runCommand("text.undo");
    EXPECT_EQ(inner(text).getString("kerning"), "2:50");
    EXPECT_EQ(says(text), "Wave");
}

TEST_F(TextToolTest, anInputMethodComposesInTheText) {
    click(100.0, 200.0);
    type("ab");
    key(vkLeftArrow);
    editor().beginComposition();
    editor().replaceInput(text::TextRange(1, 0), u"\u306B");
    editor().markComposition(text::TextRange(1, 1), text::TextRange(1, 1));
    editor().selectInput(text::TextRange(2, 0));
    editor().replaceInput(text::TextRange(1, 1), u"\u65E5\u672C");
    editor().selectInput(text::TextRange(3, 0));
    editor().endComposition();
    editor().markComposition(text::TextRange(0, 0), text::TextRange(0, 0));
    EXPECT_EQ(editor().content(), u"a\u65E5\u672Cb");
    EXPECT_EQ(editor().caret(), 3u);
    EXPECT_EQ(says(texts()[0]), "a\xE6\x97\xA5\xE6\x9C\xAC" "b");
    window().runCommand("text.undo");
    EXPECT_EQ(editor().content(), u"ab") << "the composition is one step";
    const Rect caret = editor().caretScreenBounds(1);
    EXPECT_GT(caret.height(), 5.0f);
}

TEST_F(TextToolTest, losingTheKeyboardToAPanelEndsItAndToAnotherWindowDoesNot) {
    click(100.0, 200.0);
    type("Hello");
    frame_.rootView().onLostFocus(frame_.rootView());
    canvas().onLostFocus(canvas());
    EXPECT_TRUE(editor().active());
    frame_.rootView().onGotFocus(frame_.rootView());
    canvas().onGotFocus(canvas());
    EXPECT_TRUE(editor().active());
    canvas().onLostFocus(canvas());
    EXPECT_FALSE(editor().active());
    EXPECT_EQ(texts().size(), 1u);
}

TEST_F(TextToolTest, aDoubleClickWithSelectEditsAndSelectIsBackAfterwards) {
    const NodeRef text = typed("Hello");
    window().runCommand("tool.select");
    // On ink: the H's left stem.
    const BLPoint stem = placeOf(text, 0);
    window().doubleClicked(pen_, at(stem.x + 6.0, stem.y), mbmLeftButton, 0);
    ASSERT_TRUE(editor().active());
    EXPECT_EQ(current(), "text");
    type("X");
    key(vkEscape);
    EXPECT_EQ(current(), "select");
    EXPECT_NE(says(text).find('X'), std::string::npos);
}

TEST_F(TextToolTest, theSelectToolResizesTheBoxOfAnAreaText) {
    drag(100.0, 100.0, 300.0, 300.0, kmCtrl);
    type("one two three four five six");
    key(vkEscape);
    window().runCommand("tool.select");
    auto& select = window().canvasInput().selectTool();
    const std::optional<BLBox> box = select.handleBox();
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->x0, 100.0, 0.6);
    EXPECT_NEAR(box->y1, 300.0, 0.6);
    const NodeRef text = texts()[0];
    const std::size_t lines = curvy::textLayoutOf(inner(text)).lines.size();
    const std::size_t steps = undo().depth();

    drag(box->x1, 200.0, box->x1 + 200.0, 200.0, kmCtrl);
    EXPECT_NEAR(inner(text).getFloat("width"), 400.0f, 1.0f);
    EXPECT_NEAR(inner(text).getFloat("height"), 200.0f, 1.0f);
    EXPECT_NEAR(inner(text).getFloat("size"), 48.0f, 1e-3f) << "wrapped again, not scaled";
    EXPECT_LT(curvy::textLayoutOf(inner(text)).lines.size(), lines);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Resize Text Box");

    const BLBox now = *select.handleBox();
    press(now.x1, 200.0, kmCtrl);
    moveTo(now.x1 - 100.0, 200.0, mbmLeftButton, kmCtrl);
    key(vkEscape);
    release(now.x1 - 100.0, 200.0, kmCtrl);
    EXPECT_NEAR(inner(text).getFloat("width"), 400.0f, 1.0f) << "Escape puts it back";
    EXPECT_EQ(undo().depth(), steps + 1);
}

// ---- Text on a path (TX-15) ----

namespace {

    // A line from (100, 400) to (500, 400), and the Text tool.
    class TextOnPathTest : public TextToolTest {
    protected:
        void SetUp() override {
            TextToolTest::SetUp();
            layer_ = document().addLayer("L");
            curvy::SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            curve_ = document().itemOf(document().addPath(layer_, {{100.0f, 400.0f}, {500.0f, 400.0f}}, false, false, look, "line"));
        }
        float value(const NodeRef& text, const char* name) { return inner(text).getFloat(name); }
        BLPoint start(const NodeRef& text) { return document().pathTextStart(text).value_or(BLPoint(-1.0, -1.0)); }

        NodeRef layer_, curve_;
    };

}

TEST_F(TextOnPathTest, aClickOnACurveTypesAlongItAsOneStep) {
    const std::size_t steps = undo().depth();
    moveTo(200.0, 401.0, 0);
    EXPECT_EQ(tool().badge(), "text on path");
    click(200.0, 401.0);
    ASSERT_TRUE(editor().active());
    type("Hello");
    key(vkEscape);
    ASSERT_EQ(texts().size(), 1u);
    const NodeRef text = texts()[0];
    EXPECT_EQ(document().textCurveOf(text), curve_);
    EXPECT_NEAR(value(text, "pathOffset"), 25.0f, 0.3f);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Add Text");

    moveTo(450.0, 401.0, 0);
    EXPECT_EQ(tool().badge(), "edit path text") << "the curve has one now";
    moveTo(215.0, 390.0, 0);
    EXPECT_EQ(tool().badge(), "edit path text");
    click(450.0, 401.0);
    ASSERT_TRUE(editor().active());
    EXPECT_EQ(editor().text(), text);
    type("!");
    key(vkEscape);
    EXPECT_EQ(says(text), "Hello!");
    EXPECT_EQ(texts().size(), 1u);
    moveTo(300.0, 600.0, 0);
    EXPECT_EQ(tool().badge(), "click to type");
}

TEST_F(TextOnPathTest, leftEmptyItIsGoneAndADragStillMakesABox) {
    const std::size_t steps = undo().depth();
    click(200.0, 400.0);
    key(vkEscape);
    EXPECT_TRUE(texts().empty());
    EXPECT_EQ(undo().depth(), steps);
    drag(200.0, 400.0, 400.0, 500.0, kmCtrl);
    type("x");
    key(vkEscape);
    ASSERT_EQ(texts().size(), 1u);
    EXPECT_TRUE(document().isAreaText(texts()[0]));
}

TEST_F(TextOnPathTest, theInsideOfAFilledShapeIsNotItsCurve) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.hasStroke = false;
    const NodeRef ring = document().itemOf(document().addShape(layer_, "circle", {{"cx", 300.0f}, {"cy", 200.0f}, {"radius", 80.0f}}, look));
    moveTo(300.0, 200.0, 0);
    EXPECT_EQ(tool().badge(), "click to type");
    moveTo(300.0, 122.0, 0);
    EXPECT_EQ(tool().badge(), "text on path");
    click(300.0, 122.0);
    type("round");
    for (int i = 0; i < 5; ++i) {
        const Rect at = editor().caretScreenBounds(std::size_t(i));
        const Rect canvasAt = canvas().screenBounds();
        const BLPoint middle = canvas().toDocument(Point(at.left() + at.width() * 0.5f - canvasAt.left(), at.top() + at.height() * 0.5f - canvasAt.top()));
        EXPECT_NEAR(std::hypot(middle.x - 300.0, middle.y - 200.0), 95.0, 15.0) << i << ": the caret goes round with the letters";
    }
    key(vkEscape);
    EXPECT_EQ(document().textCurveOf(texts()[0]), ring);
    EXPECT_FALSE(value(texts()[0], "reverse") >= 0.5f && start(texts()[0]).y > 200.0);
}

TEST_F(TextOnPathTest, theSelectToolSlidesTheStartAsOneStep) {
    click(200.0, 400.0);
    type("Hello");
    key(vkEscape);
    const NodeRef text = texts()[0];
    window().runCommand("tool.select");
    ASSERT_EQ(document().textsAmong(selection().items()).size(), 1u);
    EXPECT_FALSE(window().canvasInput().selectTool().handleBox().has_value()) << "it is not scaled or moved off its curve";
    const std::size_t steps = undo().depth();
    const BLPoint from = start(text);
    drag(from.x, from.y, from.x + 120.0, from.y + 60.0);
    EXPECT_NEAR(start(text).x, from.x + 120.0, 0.5);
    EXPECT_NEAR(start(text).y, 400.0, 0.1) << "it stays on the curve";
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Slide Text");

    const BLPoint now = start(text);
    press(now.x, now.y);
    moveTo(now.x - 100.0, now.y);
    EXPECT_NEAR(start(text).x, now.x - 100.0, 0.5);
    key(vkEscape);
    release(now.x - 100.0, now.y);
    EXPECT_NEAR(start(text).x, now.x, 1e-3) << "Escape puts it back";
    click(now.x, now.y);
    EXPECT_EQ(undo().depth(), steps + 1) << "a click changes nothing";
    document().setObjectLocked(layer_, true);
    drag(now.x, now.y, now.x + 50.0, now.y);
    EXPECT_NEAR(start(text).x, now.x, 1e-3) << "nor does a drag of a locked one";
}

TEST_F(TextOnPathTest, toPathAndDetachToggle) {
    click(250.0, 300.0);
    type("Free");
    key(vkEscape);
    const NodeRef text = texts()[0];
    window().runCommand("tool.select");
    const auto* entry = window().commands().find("text.toPath");
    ASSERT_NE(entry, nullptr);
    EXPECT_FALSE(entry->planned);
    EXPECT_EQ(entry->label(), "To path");
    std::size_t steps = undo().depth();
    window().runCommand("text.toPath");
    EXPECT_EQ(document().textCurveOf(text), curve_);
    EXPECT_NEAR(start(text).x, 250.0, 0.6);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(entry->label(), "Detach");
    window().runCommand("text.toPath");
    EXPECT_FALSE(document().isPathText(text));
    EXPECT_NEAR(value(text, "y"), 400.0f, 0.1f);
    EXPECT_EQ(undo().undoDescription(), "Detach Text");

    // Another curve that is selected with it is preferred to a nearer one.
    curvy::SketchDocument::PathLook look;
    look.hasStroke = true;
    const NodeRef other = document().itemOf(document().addPath(layer_, {{100.0f, 700.0f}, {500.0f, 700.0f}}, false, false, look));
    selection().selectNodes({text, other}, curvy::SelectionModel::Combine::Replace);
    window().runCommand("text.toPath");
    EXPECT_EQ(document().textCurveOf(text), other);

    document().removeItems({other});
    document().removeItems({curve_});
    EXPECT_FALSE(document().isPathText(text));
    selection().selectNodes({text}, curvy::SelectionModel::Combine::Replace);
    steps = undo().depth();
    window().runCommand("text.toPath");
    EXPECT_FALSE(document().isPathText(text)) << "there is no curve left";
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(TextOnPathTest, severalTextsGoOnThePathInOneStep) {
    const NodeRef a = typed("One", 200.0, 200.0), b = typed("Two", 200.0, 300.0);
    window().runCommand("tool.select");
    selection().selectNodes({a, b, curve_}, curvy::SelectionModel::Combine::Replace);
    const std::size_t steps = undo().depth();
    window().runCommand("text.toPath");
    EXPECT_EQ(document().textsOn(curve_).size(), 2u);
    EXPECT_EQ(undo().depth(), steps + 1);
    window().runCommand("text.toPath");
    EXPECT_TRUE(document().textsOn(curve_).empty());
    EXPECT_EQ(undo().depth(), steps + 2);
}

TEST_F(TextOnPathTest, theNodePanelShowsThePathAndEditsIt) {
    const NodeRef text = typed("Free", 200.0, 300.0);
    window().runCommand("tool.select");
    curvy::TextSection& section = window().nodePanel().textSection();
    ASSERT_TRUE(section.isVisible());
    EXPECT_EQ(section.pathName(), "none");
    EXPECT_EQ(section.pathButton().text(), "To path");
    const float height = section.desiredSize().height;
    section.pathButton().onClick(section.pathButton());
    EXPECT_EQ(document().textCurveOf(text), curve_);
    EXPECT_EQ(section.pathButton().text(), "Detach");
    EXPECT_EQ(section.pathName(), document().itemLabel(curve_));
    EXPECT_FLOAT_EQ(section.desiredSize().height, height + 3.0f * 28.0f);
    const std::size_t steps = undo().depth();
    section.pathSides().setSelectedIndex(1);
    EXPECT_EQ(value(text, "side"), 1.0f);
    section.pathDirections().setSelectedIndex(1);
    EXPECT_EQ(value(text, "reverse"), 1.0f);
    section.pathStart().setValue(40.0f);
    section.pathStart().setValue(60.0f);
    section.finishAxis();
    EXPECT_NEAR(value(text, "pathOffset"), 60.0f, 1e-3f);
    EXPECT_EQ(undo().depth(), steps + 3);
    EXPECT_EQ(undo().undoDescription(), "Set Path Start");
    window().runCommand("edit.undo");
    EXPECT_NEAR(section.pathStart().value(), 25.0f, 1.0f) << "the slider follows undo";
    section.pathButton().onClick(section.pathButton());
    EXPECT_FALSE(document().isPathText(text));
    EXPECT_FLOAT_EQ(section.desiredSize().height, height);
}

TEST_F(TextOnPathTest, kerningTicksAndGapsAreOnTheCurve) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.hasStroke = false;
    const NodeRef ring = document().itemOf(document().addShape(layer_, "circle", {{"cx", 300.0f}, {"cy", 200.0f}, {"radius", 100.0f}}, look));
    const NodeRef text = document().addText(layer_, "HHHH", 0.0f, 0.0f, "", 40.0f, look, "", std::nullopt, curvy::SketchDocument::TextOnPath{ring, 10.0f, false, false});
    window().runCommand("tool.select");
    selection().selectNodes({text}, curvy::SelectionModel::Combine::Replace);
    settings_.showKerning = true;
    const curvy::TextPlace place = document().textPlace(text);
    const curvy::TextCarets carets(curvy::textLayoutOf(inner(text)));
    const auto& gap = carets.gaps().at(1);
    const BLPoint from = place.apply(gap.x, gap.bottom + 5.0), to = place.apply(gap.x + 8.0, gap.bottom + 5.0);
    const std::size_t steps = undo().depth();
    drag(from.x, from.y, to.x, to.y);
    EXPECT_NEAR(curvy::kerningAt(document().textKerning(text), gap.character), 200.0, 4.0);
    EXPECT_EQ(undo().depth(), steps + 1);
    settings_.showKerning = false;
}
