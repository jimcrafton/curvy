#include "testsupport.h"

#include <newui/mouse_constants.h>
#include <newui/pen.h>

namespace {

    using Part = curvy::TransformPanel::Part;

    class TransformPanelTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Transform", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = window().document().addLayer();
            look_ = window().document().addCircle(layer_, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::TransformPanel& panel() { return window().transformPanel(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        // What the Object page edits: the object transform Object mode changes (the shape object around a shape).
        curvy::NodeRef object() { return curvy::transformObjectOf(window().document(), selection().primary(), curvy::TransformMode::Object); }
        bool click(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return window().pressed(pen_, newui::Point(float(p.x), float(p.y)), newui::mbmLeftButton, 0);
        }
        // The first point of what the shape cooks to, to see where it ended up.
        float firstX() {
            const jitnodes::GeometryHandle geometry = window().document().artwork();
            return geometry->x()[0];
        }

        newui::PenState pen_;
        curvy::NodeRef layer_, look_;
    };

}

TEST_F(TransformPanelTest, thePanelIsInTheRightDock) {
    EXPECT_EQ(panel().id(), "transform");
    EXPECT_EQ(panel().title(), "Transform");
    EXPECT_EQ(window().rightDock().panel("transform"), &panel());
    EXPECT_NE(window().panelLayout().find("transform"), nullptr);
}

TEST_F(TransformPanelTest, nothingIsShownUntilSomethingIsSelected) {
    EXPECT_FALSE(panel().hasNode(Part::Object));
    EXPECT_FALSE(panel().hasNode(Part::Local));
    EXPECT_EQ(panel().note(Part::Object), "Nothing selected");
    EXPECT_FALSE(panel().addButtonShown());
}

TEST_F(TransformPanelTest, aSelectedShapeShowsItsObjectTransformAndOffersALocalOne) {
    ASSERT_TRUE(click(100.0, 100.0));
    EXPECT_TRUE(panel().hasNode(Part::Object)) << "the shape object's own transform";
    EXPECT_EQ(panel().value(Part::Object, "sx"), "1");
    EXPECT_EQ(panel().value(Part::Object, "tx"), "0");
    EXPECT_FALSE(panel().hasNode(Part::Local));
    EXPECT_EQ(panel().note(Part::Local), "This shape has no local transform");
    EXPECT_TRUE(panel().addButtonShown());
}

TEST_F(TransformPanelTest, lengthsAndAnglesFollowTheDocumentsUnits) {
    ASSERT_TRUE(click(100.0, 100.0));
    window().document().setUnits(curvy::DocumentUnits{curvy::LengthUnit::Millimeters, curvy::AngleUnit::Radians});
    panel().refresh();
    const float before = firstX();
    panel().setValue(Part::Object, "tx", "25.4");
    EXPECT_NEAR(firstX(), before + 72.0f, 1e-2f) << "25.4 mm is one inch";
    EXPECT_EQ(panel().value(Part::Object, "tx"), "25.4");
    panel().setValue(Part::Object, "rot", "1");
    const curvy::NodeRef object = this->object();
    EXPECT_NEAR(window().document().node(object).getFloat("rot"), 57.29578f, 1e-3f) << "stored in degrees";
    EXPECT_EQ(panel().value(Part::Object, "rot"), "1");
    panel().setValue(Part::Object, "sx", "2");
    EXPECT_EQ(window().document().node(object).getFloat("sx"), 2.0f) << "a scale has no unit";
}

TEST_F(TransformPanelTest, theTabsNameWhichTransformTheyEdit) {
    ASSERT_TRUE(click(100.0, 100.0));
    EXPECT_EQ(panel().note(Part::Object), "Object transform: circle") << "the shape object's, not the layer's";
    ASSERT_TRUE(panel().addLocalTransform());
    EXPECT_EQ(panel().note(Part::Local), "Local transform: circle_xform (the Select tool's mode)")
        << "drawing starts in Local mode; the transform is named after its shape";
    selection().setTransformMode(curvy::TransformMode::Object);
    panel().refresh();
    EXPECT_EQ(panel().note(Part::Object), "Object transform: circle (the Select tool's mode)");
    EXPECT_EQ(panel().note(Part::Local), "Local transform: circle_xform");
}

TEST_F(TransformPanelTest, aTypedValueMovesTheObjectAsOneUndoStep) {
    ASSERT_TRUE(click(100.0, 100.0));
    const float before = firstX();
    panel().setValue(Part::Object, "tx", "25");
    EXPECT_EQ(panel().value(Part::Object, "tx"), "25");
    EXPECT_NEAR(firstX(), before + 25.0f, 1e-3f);
    window().document().undoStack().undo();
    panel().refresh();
    EXPECT_EQ(panel().value(Part::Object, "tx"), "0");
    EXPECT_NEAR(firstX(), before, 1e-3f);
}

TEST_F(TransformPanelTest, textThatIsNeitherANumberNorAnExpressionIsRefusedAndChangesNothing) {
    ASSERT_TRUE(click(100.0, 100.0));
    std::string refused;
    panel().onRefused += [&](curvy::TransformPanel&, const std::string& message) {
        refused = message;
        return newui::SyncReturn::Handled;
    };
    panel().setValue(Part::Object, "tx", "2 +");
    EXPECT_EQ(refused.rfind("'2 +' is not a number or an expression", 0), 0u) << refused;
    EXPECT_EQ(panel().value(Part::Object, "tx"), "0");
}

TEST_F(TransformPanelTest, otherTextIsAnExpressionShownInItsOwnColour) {
    ASSERT_TRUE(click(100.0, 100.0));
    panel().setValue(Part::Object, "tx", "frame * 3");
    const curvy::NodeRef xform = object();
    EXPECT_EQ(window().document().node(xform).expression("tx"), "frame * 3");
    EXPECT_EQ(panel().value(Part::Object, "tx"), "frame * 3");
    EXPECT_FALSE(panel().keyDiamond(Part::Object, "tx").isVisible()) << "an expression cannot be keyed";
    panel().setValue(Part::Object, "tx", "12");
    EXPECT_TRUE(window().document().node(xform).expression("tx").empty()) << "a number replaces it";
    EXPECT_EQ(panel().value(Part::Object, "tx"), "12");
}

TEST_F(TransformPanelTest, addingALocalTransformSitsBetweenTheShapeAndItsLookAndIsOneUndoStep) {
    ASSERT_TRUE(click(100.0, 100.0));
    ASSERT_TRUE(panel().addLocalTransform());
    EXPECT_TRUE(panel().hasNode(Part::Local));
    EXPECT_FALSE(panel().addButtonShown());
    EXPECT_FALSE(panel().addLocalTransform()) << "a shape has one";
    EXPECT_EQ(selection().localTransform(), selection().find(curvy::SelectionModel::Role::LocalTransform));

    const float before = firstX();
    panel().setValue(Part::Local, "tx", "40");
    EXPECT_NEAR(firstX(), before + 40.0f, 1e-3f) << "the shape is moved by its own transform, so the fill still follows it";

    window().document().undoStack().undo();   // the move
    window().document().undoStack().undo();   // the add
    panel().refresh();
    EXPECT_FALSE(panel().hasNode(Part::Local));
    EXPECT_TRUE(panel().addButtonShown());
    EXPECT_NEAR(firstX(), before, 1e-3f);
}

TEST_F(TransformPanelTest, thePanelAsksForTheHeightItsRowsNeed) {
    EXPECT_FALSE(panel().userResized());
    EXPECT_GE(panel().bodyHeight(), curvy::Panel::kTabStripHeight + 8 * 24.0f) << "the strip and the eight rows fit without scrolling";
}

TEST_F(TransformPanelTest, eachPageScrollsInsteadOfClippingAndIsLaidOutWhenItsTabIsChosen) {
    window().panels().setDockCollapsed(curvy::DockSide::Right, false);
    frame_.rootView().updateLayout();
    ASSERT_TRUE(click(100.0, 100.0));
    EXPECT_TRUE(panel().scrollHasSize(Part::Object));
    EXPECT_GT(panel().contentHeight(Part::Object), 8 * 20.0f) << "the eight rows are all in the page's content";
    panel().tabs().selectTab(1);
    EXPECT_TRUE(panel().scrollHasSize(Part::Local)) << "a blank page: it was never laid out when it was shown";
}

TEST_F(TransformPanelTest, selectingSomethingElseShowsThatThingsTransforms) {
    ASSERT_TRUE(click(100.0, 100.0));
    panel().setValue(Part::Object, "tx", "7");
    EXPECT_TRUE(click(600.0, 700.0));   // empty canvas clears
    EXPECT_FALSE(panel().hasNode(Part::Object));
    EXPECT_EQ(panel().note(Part::Object), "Nothing selected");
}

TEST_F(TransformPanelTest, eachRowHasAKeyDiamondThatShowsAndTogglesTheKeyAtThePlayhead) {
    using State = curvy::KeyDiamond::State;
    ASSERT_TRUE(click(100.0, 100.0));
    curvy::KeyDiamond& tx = panel().keyDiamond(Part::Object, "tx");
    EXPECT_TRUE(tx.isVisible());
    EXPECT_EQ(tx.state(), State::NotKeyed);
    EXPECT_LT(tx.bounds().right(), panel().findView("objectXform_tx")->bounds().left()) << "at the left of the row, as in the mockups";
    const std::size_t depth = window().document().undoStack().depth();

    window().timeline().setFrame(4);
    tx.onClicked(tx);
    EXPECT_EQ(window().document().undoStack().depth(), depth + 1);
    EXPECT_EQ(tx.state(), State::OnKey);
    EXPECT_EQ(panel().keyDiamond(Part::Object, "ty").state(), State::NotKeyed) << "one parameter only";
    window().timeline().setFrame(9);
    EXPECT_EQ(tx.state(), State::Between) << "the diamond follows the playhead";
    tx.onClicked(tx);
    EXPECT_EQ(tx.state(), State::OnKey);
    window().undo();
    EXPECT_EQ(tx.state(), State::Between);

    window().runCommand("timeline.key");   // a shape is selected: K keys its own transform, made for it
    ASSERT_TRUE(panel().hasNode(Part::Local)) << "the panel shows what K made";
    EXPECT_EQ(panel().keyDiamond(Part::Local, "tx").state(), State::OnKey);
    EXPECT_EQ(panel().keyDiamond(Part::Local, "skew").state(), State::OnKey) << "K keys the whole transform";
    EXPECT_EQ(panel().keyDiamond(Part::Local, "px").state(), State::NotKeyed) << "but not the pivot";
    EXPECT_EQ(tx.state(), State::Between) << "in Local mode K keys the local transform, not the object's";
    window().runCommand("timeline.unkey");
    EXPECT_EQ(panel().keyDiamond(Part::Local, "tx").state(), State::NotKeyed);

    ASSERT_EQ(window().document().setGraphExpression(object(), "rot", "frame"), "");
    panel().refresh();
    EXPECT_FALSE(panel().keyDiamond(Part::Object, "rot").isVisible()) << "an expression drives it: nothing to key";
}

TEST_F(TransformPanelTest, zeroKeepsTheTransformAsAnOffsetThatIsShownAndCanBeExtractedOrReset) {
    ASSERT_TRUE(click(100.0, 100.0));
    EXPECT_EQ(panel().offsetText(Part::Object), "");
    panel().setValue(Part::Object, "tx", "25");
    panel().setValue(Part::Object, "rot", "30");
    const float placed = firstX();

    ASSERT_TRUE(panel().offsetAction(Part::Object, "move"));
    EXPECT_EQ(panel().value(Part::Object, "tx"), "0");
    EXPECT_EQ(panel().value(Part::Object, "rot"), "30");
    EXPECT_NE(panel().offsetText(Part::Object).find("move 25"), std::string::npos) << panel().offsetText(Part::Object);
    EXPECT_NEAR(firstX(), placed, 1e-2f);
    EXPECT_EQ(window().document().undoStack().undoDescription(), "Zero Move");

    ASSERT_TRUE(panel().offsetAction(Part::Object, "extract"));
    EXPECT_EQ(panel().value(Part::Object, "tx"), "25");
    EXPECT_EQ(panel().offsetText(Part::Object), "");
    EXPECT_NEAR(firstX(), placed, 1e-2f);

    ASSERT_TRUE(panel().offsetAction(Part::Object, "all"));
    EXPECT_NE(panel().offsetText(Part::Object).find("rotate 30"), std::string::npos) << panel().offsetText(Part::Object);
    ASSERT_TRUE(panel().offsetAction(Part::Object, "reset"));
    EXPECT_EQ(panel().offsetText(Part::Object), "");
    EXPECT_GT(std::fabs(firstX() - placed), 1.0f) << "without its offset the shape moves";
    EXPECT_FALSE(panel().offsetAction(Part::Local, "all")) << "the shape has no local transform";
}

TEST_F(TransformPanelTest, theZeroCommandsWorkOnTheSelectedShapeAndLogWhatTheyLeave) {
    ASSERT_TRUE(click(100.0, 100.0));
    ASSERT_TRUE(panel().addLocalTransform());
    panel().setValue(Part::Local, "rot", "30");
    window().runCommand("transform.zeroRotate");
    panel().refresh();
    EXPECT_EQ(panel().value(Part::Local, "rot"), "0");
    EXPECT_NE(panel().offsetText(Part::Local), "");
    EXPECT_EQ(panel().offsetText(Part::Object), "") << "a selected shape is zeroed, not its layer";

    panel().setValue(Part::Local, "tx", "time * 10");
    window().document().setTime(0.5);
    curvy::MessageLog& log = window().activity().log();
    const std::size_t logged = log.messages().size();
    window().runCommand("transform.zeroMove");
    ASSERT_EQ(log.messages().size(), logged + 1);
    EXPECT_NE(log.messages().back().text.find("expression"), std::string::npos) << log.messages().back().text;
}
