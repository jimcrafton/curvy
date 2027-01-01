#include "testsupport.h"

#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/swatches/rampeditorcard.h"

#include <newui/controls.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/undostack.h>

#include <gtest/gtest.h>

namespace {

    class RampEditorTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Ramp", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            remap_ = window().document().addGraphNode("remap", "shape");
            panel().show(remap_);
            row_ = rowOf("ramp");
        }

        curvy::NodePanel& panel() { return window().nodePanel(); }
        std::size_t rowOf(const std::string& caption) {
            for (std::size_t i = 0; i < panel().paramCount(); ++i) {
                if (panel().paramCaption(i) == caption) {
                    return i;
                }
            }
            return ~std::size_t(0);
        }
        std::string stored() { return window().document().node(remap_).getString("ramp"); }

        bool drag(curvy::RampCurveView& curve, const newui::Point& from, const newui::Point& to, std::uint32_t keys = 0) {
            curve.onMouseDown(curve, from, newui::mbmLeftButton, keys);
            const bool down = curve.isDragging();
            curve.onMouseMove(curve, to, newui::mbmLeftButton, keys);
            curve.onMouseUp(curve, to, newui::mbmLeftButton, keys);
            return down;
        }

        curvy::NodeRef remap_;
        std::size_t row_ = 0;
    };

}

TEST_F(RampEditorTest, aRampParameterIsARowWithItsTextAndANumberRowsStayNumbers) {
    ASSERT_NE(~std::size_t(0), row_);
    EXPECT_TRUE(panel().paramIsRamp(row_));
    EXPECT_FALSE(panel().paramIsRamp(rowOf("inMax")));
    EXPECT_NE(std::string::npos, panel().paramValue(row_).find("linear"));
}

TEST_F(RampEditorTest, aRowCanFollowAParentRampAndThenItsCardDoesNotOpen) {
    std::string refused;
    panel().onRefused += [&](curvy::NodePanel&, const std::string& message) {
        refused = message;
        return newui::SyncReturn::Handled;
    };
    panel().setParam(row_, "parent.profile");
    EXPECT_EQ("parent.profile", stored());
    EXPECT_EQ("", refused);
    panel().toggleRampEditor(row_);
    EXPECT_FALSE(panel().rampEditorOpen());
    EXPECT_NE(std::string::npos, refused.find("follows parent.profile"));
}

TEST_F(RampEditorTest, promoteMovesTheCurveToTheSubnetAsOneUndoStep) {
    curvy::SketchDocument& document = window().document();
    EXPECT_FALSE(panel().promoteShown(row_)) << "the node is not in a subnet";
    const curvy::NodeRef box = document.addGraphNode("subnet", "box");
    const curvy::NodeRef inner = document.addGraphNode("remap", "r", document.scopeOfSubnet(box));
    panel().show(inner);
    const std::size_t row = rowOf("ramp");
    ASSERT_TRUE(panel().promoteShown(row));
    const std::string curve = document.node(inner).getString("ramp");
    const std::size_t depth = document.undoStack().depth();

    panel().promoteRamp(row);
    EXPECT_EQ(depth + 1, document.undoStack().depth());
    EXPECT_EQ("parent.ramp", document.node(inner).getString("ramp"));
    ASSERT_TRUE(document.node(box).isSpareRamp("ramp"));
    EXPECT_EQ(curve, document.node(box).getString("ramp"));
    EXPECT_FALSE(panel().promoteShown(rowOf("ramp")));

    document.undoStack().undo();
    EXPECT_EQ(curve, document.node(inner).getString("ramp"));
    EXPECT_FALSE(document.node(box).hasString("ramp"));
    document.undoStack().redo();
    EXPECT_EQ("parent.ramp", document.node(inner).getString("ramp"));

    const curvy::NodeRef second = document.addGraphNode("remap", "s", document.scopeOfSubnet(box));
    EXPECT_EQ("ramp2", document.promoteRamp(second, "ramp"));
}

TEST_F(RampEditorTest, aTypedRampIsOneUndoStepAndABadOneIsRefusedWithTheParsersMessage) {
    std::string refused;
    panel().onRefused += [&](curvy::NodePanel&, const std::string& message) {
        refused = message;
        return newui::SyncReturn::Handled;
    };
    const std::size_t depth = window().document().undoStack().depth();
    panel().setParam(row_, "0 0 smooth, 0.5 0.9 monotone, 1 1");
    EXPECT_EQ("0 0 smooth, 0.5 0.9 monotone, 1 1", stored()) << "kept as typed";
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());
    EXPECT_EQ("", refused);

    const std::string before = stored();
    panel().setParam(row_, "0 0, 0.5 oops");
    EXPECT_NE("", refused);
    EXPECT_EQ(before, stored());
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());
    window().document().undoStack().undo();
    EXPECT_EQ("0 0 linear, 1 1 linear", stored());
}

TEST_F(RampEditorTest, theCardOpensOnTheRowsRampAndEditsTheParameterOneUndoStepPerChange) {
    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    curvy::RampEditorCard& card = *panel().rampEditor();
    EXPECT_EQ(stored(), card.text());
    EXPECT_EQ("Point 1 of 2", card.pointLabel());

    const std::size_t depth = window().document().undoStack().depth();
    card.addPoint();
    EXPECT_EQ(3u, card.model().size());
    EXPECT_EQ(card.text(), stored()) << "the node follows the card";
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());

    EXPECT_TRUE(card.setValueText("0.8"));
    EXPECT_FLOAT_EQ(0.8f, card.model().points()[card.model().selected()].value);
    EXPECT_EQ(card.text(), stored());
    EXPECT_EQ(depth + 2, window().document().undoStack().depth());
    EXPECT_FALSE(card.setValueText("abc"));

    card.chooseInterpolation(4);
    EXPECT_NE(std::string::npos, stored().find("monotone"));
    EXPECT_TRUE(card.choosePreset("Step"));
    EXPECT_EQ(3u, card.model().size());
    EXPECT_FLOAT_EQ(1.0f, card.model().eval(0.8f));

    card.reset();
    EXPECT_EQ("0 0 linear, 1 1 linear", stored());
    card.deleteSelected();
    EXPECT_EQ(2u, card.model().size()) << "the last two points stay";

    EXPECT_FALSE(card.setRampText("1 2 nonsense"));
    EXPECT_NE("", card.errorText());
    EXPECT_TRUE(card.setRampText("0 0, 0.25 0.75, 1 1"));
    EXPECT_EQ(3u, card.model().size());

    panel().toggleRampEditor(row_);
    EXPECT_FALSE(panel().rampEditorOpen());
}

TEST_F(RampEditorTest, theCardFollowsItsModelWithoutAnnouncingAChange) {
    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    curvy::RampEditorCard& card = *panel().rampEditor();
    int announced = 0;
    card.onChanged += [&announced](curvy::RampEditorCard&, const std::string&) {
        ++announced;
        return newui::SyncReturn::Handled;
    };
    const std::string before = stored();
    card.model().addPoint(0.5f);
    EXPECT_EQ("Point 2 of 3", card.pointLabel());
    card.model().select(0);
    EXPECT_EQ("Point 1 of 3", card.pointLabel());
    EXPECT_EQ("0", card.positionText());
    card.model().setValue(0, 0.25f);
    EXPECT_EQ("0.25", card.valueText());
    EXPECT_EQ(0, announced) << "only the card's own controls announce";
    EXPECT_EQ(before, stored());
}

TEST_F(RampEditorTest, draggingAPointOnTheCurveMovesItAndIsOneUndoStep) {
    panel().toggleRampEditor(row_);
    curvy::RampEditorCard& card = *panel().rampEditor();
    ASSERT_NE(nullptr, card.curve());
    curvy::RampCurveView& curve = *card.curve();
    card.setRampText("0 0, 0.5 0.5, 1 1");
    const std::size_t depth = window().document().undoStack().depth();

    const newui::Point from = curve.pointPosition(1);
    EXPECT_EQ(1u, curve.pointAt(from).value());
    const newui::Point to(from.x, from.y - 30.0f);
    ASSERT_TRUE(drag(curve, from, to));
    EXPECT_GT(card.model().points()[1].value, 0.6f);
    EXPECT_EQ(card.text(), stored());
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());

    const newui::Point beyond(curve.pointPosition(2).x + 40.0f, curve.pointPosition(1).y);
    drag(curve, curve.pointPosition(1), beyond);
    EXPECT_LT(card.model().points()[1].pos, card.model().points()[2].pos) << "a point cannot pass its neighbour";
    const std::size_t shift = depth + 2;
    const newui::Point again = curve.pointPosition(1);
    drag(curve, again, newui::Point(curve.pointPosition(2).x + 40.0f, again.y), newui::kmShift);
    EXPECT_FLOAT_EQ(card.model().points()[1].pos, card.model().points()[2].pos) << "Shift lets it sit on the next one";
    EXPECT_EQ(shift + 1, window().document().undoStack().depth());
}

TEST_F(RampEditorTest, aPressOnEmptyCurveAddsAPointAndARightClickRemovesOne) {
    panel().toggleRampEditor(row_);
    curvy::RampEditorCard& card = *panel().rampEditor();
    curvy::RampCurveView& curve = *card.curve();
    const newui::Point a = curve.pointPosition(0), b = curve.pointPosition(1);
    const newui::Point middle((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    EXPECT_FALSE(curve.pointAt(middle).has_value());
    ASSERT_TRUE(drag(curve, middle, middle));
    EXPECT_EQ(3u, card.model().size());
    EXPECT_EQ(1u, card.model().selected());

    const newui::Point away(middle.x, middle.y - 80.0f);
    curve.onMouseDown(curve, away, newui::mbmLeftButton, 0);
    EXPECT_FALSE(curve.isDragging()) << "empty space away from the curve does nothing";
    EXPECT_EQ(3u, card.model().size());

    curve.onMouseDown(curve, curve.pointPosition(1), newui::mbmRightButton, 0);
    EXPECT_EQ(2u, card.model().size());
    EXPECT_EQ(card.text(), stored());
}

TEST_F(RampEditorTest, deleteRemovesThePointThatWasClicked) {
    panel().toggleRampEditor(row_);
    curvy::RampCurveView& curve = *panel().rampEditor()->curve();
    const newui::Point a = curve.pointPosition(0), b = curve.pointPosition(1);
    const newui::Point middle((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    ASSERT_TRUE(drag(curve, middle, middle));
    ASSERT_EQ(3u, curve.model().size());
    ASSERT_TRUE(curve.isFocused()) << "the click gives it the keyboard";
    curve.onKeyDown(curve, 0, 0, 0, newui::vkDelete);
    EXPECT_EQ(2u, curve.model().size());
}

TEST_F(RampEditorTest, everyControlOfTheOpenCardIsInsideIt) {
    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    frame_.rootView().updateLayout();
    const newui::View* card = frame_.rootView().findView("rampCard");
    ASSERT_NE(nullptr, card);
    const float left = card->localToScreen(newui::Point(0.0f, 0.0f)).x;
    const float right = left + card->bounds().width();
    for (const char* name : {"rampAdd", "rampDelete", "rampPos", "rampValue", "rampInterp", "rampPreset", "rampText", "rampReset"}) {
        const newui::View* control = frame_.rootView().findView(name);
        ASSERT_NE(nullptr, control) << name;
        const float from = control->localToScreen(newui::Point(0.0f, 0.0f)).x;
        EXPECT_GE(from, left) << name;
        EXPECT_LE(from + control->bounds().width(), right) << name;
        EXPECT_GE(control->bounds().width(), 60.0f) << name << " is wide enough to use";
    }
}

TEST_F(RampEditorTest, aClickOnTheCloseButtonClosesTheCard) {
    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    frame_.rootView().updateLayout();
    newui::View* close = frame_.rootView().findView("rampClose");
    ASSERT_NE(nullptr, close);
    const newui::Point inRoot = close->mapTo(frame_.rootView(), newui::Point(close->bounds().width() * 0.5f, close->bounds().height() * 0.5f));
    const LPARAM at = MAKELPARAM(int(inRoot.x), int(inRoot.y));
    const HWND target = newui::win32::toHWND(frame_.rootView().windowHandle());
    ::SendMessageW(target, WM_MOUSEMOVE, 0, at);
    ::SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, at);
    ::SendMessageW(target, WM_LBUTTONUP, 0, at);
    EXPECT_FALSE(panel().rampEditorOpen());
    EXPECT_FALSE(panel().rampEditor()->isVisible()) << "the card view (rampEditorCard) hides, not only its loaded content";
}

TEST_F(RampEditorTest, theThumbnailOpensTheCardAndAnotherNodeClosesIt) {
    ASSERT_NE(nullptr, panel().findView("nodeRampThumb" + std::to_string(row_)));
    auto* thumb = dynamic_cast<curvy::RampThumbView*>(panel().findView("nodeRampThumb" + std::to_string(row_)));
    ASSERT_NE(nullptr, thumb);
    thumb->onClicked(*thumb);
    EXPECT_TRUE(panel().rampEditorOpen());
    panel().show(curvy::NodeRef());
    EXPECT_FALSE(panel().rampEditorOpen());
}

TEST_F(RampEditorTest, theDeleteKeyRemovesTheSelectedPointButNeverTheLastTwo) {
    panel().toggleRampEditor(row_);
    curvy::RampEditorCard& card = *panel().rampEditor();
    curvy::RampCurveView& curve = *card.curve();
    const newui::Point a = curve.pointPosition(0), b = curve.pointPosition(1);
    const newui::Point middle((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    ASSERT_TRUE(drag(curve, middle, middle));
    ASSERT_EQ(3u, card.model().size());

    curve.onKeyDown(curve, 0, 0, 0, newui::vkDelete);
    EXPECT_EQ(2u, card.model().size());
    EXPECT_EQ(card.text(), stored());

    curve.onKeyDown(curve, 0, 0, 0, newui::vkDelete);
    EXPECT_EQ(2u, card.model().size());
}

TEST_F(RampEditorTest, theRampRowShowsItsPointCountAndAnEditButtonOpensTheCard) {
    auto* count = dynamic_cast<newui::Label*>(panel().findView("nodeRampCount" + std::to_string(row_)));
    auto* edit = dynamic_cast<newui::Button*>(panel().findView("nodeRampEdit" + std::to_string(row_)));
    ASSERT_NE(nullptr, count);
    ASSERT_NE(nullptr, edit);
    EXPECT_TRUE(edit->isVisible());
    EXPECT_EQ(std::to_string(curvy::RampModel::fromText(stored()).size()) + " pts", count->text());
    edit->onClick(*edit);
    EXPECT_TRUE(panel().rampEditorOpen());
}

TEST_F(RampEditorTest, pressingAndDraggingTheRampRowsCaptionDoesNothingAndDoesNotThrow) {
    auto* caption = dynamic_cast<newui::Label*>(panel().findView("nodeCaption" + std::to_string(row_)));
    ASSERT_NE(nullptr, caption);
    const std::string before = stored();
    EXPECT_NO_THROW({
        caption->onMouseDown(*caption, newui::Point(5.0f, 5.0f), newui::mbmLeftButton, 0);
        caption->onMouseMove(*caption, newui::Point(60.0f, 5.0f), newui::mbmLeftButton, 0);
        caption->onMouseUp(*caption, newui::Point(60.0f, 5.0f), newui::mbmLeftButton, 0);
    });
    EXPECT_EQ(before, stored());
}

TEST_F(RampEditorTest, theCardShowsTheInputValuesOfTheLastStrokeAsGhostMarks) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef source = document.addGraphNode("geometry", "stroke");
    jitnodes::Geometry stroke;
    stroke.resizePoints(3);
    const float pressures[] = {0.2f, 0.6f, 1.0f};
    for (std::uint32_t i = 0; i < 3; ++i) {
        stroke.x()[i] = float(i) * 10.0f;
        stroke.y()[i] = 0.0f;
        stroke.pointAttrib("pressure")[i] = pressures[i];
    }
    jitnodes::Primitive prim;
    prim.start = 0;
    prim.count = 3;
    stroke.addPrimitive(prim);
    document.setGraphGeometry(source, "geometry", std::make_shared<jitnodes::Geometry>(stroke));
    document.connectGraphNodes(source, remap_);
    panel().show(remap_);

    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    const std::vector<double>& ghost = panel().rampEditor()->curve()->ghost();
    ASSERT_EQ(3u, ghost.size());
    EXPECT_NEAR(0.2, ghost[0], 1e-6);
    EXPECT_NEAR(1.0, ghost[2], 1e-6);
}

TEST_F(RampEditorTest, withoutInputDataTheCardHasNoGhostMarks) {
    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    EXPECT_TRUE(panel().rampEditor()->curve()->ghost().empty());
}
