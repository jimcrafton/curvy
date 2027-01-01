#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/outlinepanel.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/controls.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>

namespace {

    using Kind = curvy::OutlineRow::Kind;
    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);

    class OutlineTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Outline", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            panel().setCollapsed(false);
            panel().refresh();
        }

        curvy::OutlinePanel& panel() { return window().outlinePanel(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::SketchDocument& document() { return window().document(); }

        const curvy::OutlineRow* rowOf(const curvy::NodeRef& node) {
            for (const curvy::OutlineRow& row : panel().rows()) {
                if (row.node == node && row.kind != Kind::Link) {
                    return &row;
                }
            }
            return nullptr;
        }

        std::size_t indexOf(const curvy::NodeRef& node) {
            const auto& rows = panel().rows();
            const curvy::OutlineRow* row = rowOf(node);
            return row == nullptr ? rows.size() : std::size_t(row - rows.data());
        }

        std::size_t count(Kind kind) {
            const auto& rows = panel().rows();
            return std::size_t(std::count_if(rows.begin(), rows.end(), [kind](const curvy::OutlineRow& row) { return row.kind == kind; }));
        }

        // The node a shape row stands for (what the canvas selects for it).
        curvy::NodeRef shapeOf(const curvy::NodeRef& added) {
            return selection().find(curvy::SelectionModel::Role::Shape, added).valid() ? selection().find(curvy::SelectionModel::Role::Shape, added) : added;
        }
    };

}

TEST_F(OutlineTest, theRowsFollowEditsAndUndo) {
    EXPECT_TRUE(panel().rows().empty());
    EXPECT_EQ("0 layers, 0 shapes", panel().status());

    const curvy::NodeRef layer = document().addLayer("Ink");
    ASSERT_NE(nullptr, rowOf(layer));
    EXPECT_EQ(Kind::Layer, rowOf(layer)->kind);
    EXPECT_EQ("Ink", rowOf(layer)->text);
    EXPECT_TRUE(rowOf(layer)->toggles);

    const curvy::NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const curvy::OutlineRow* shape = rowOf(document().itemOf(circle));
    ASSERT_NE(nullptr, shape) << "the shape object's row";
    EXPECT_EQ(Kind::Shape, shape->kind);
    EXPECT_EQ(1u, shape->depth) << "inside its layer";
    EXPECT_TRUE(shape->chip);
    EXPECT_EQ(0xFF0000u, shape->chipColor);
    EXPECT_FALSE(shape->toggles);
    EXPECT_GE(count(Kind::Node), 2u) << "the shape opens to its chain (the circle and its fill)";
    EXPECT_EQ("1 layer, 1 shape", panel().status());

    const curvy::NodeRef group = document().addGroup(layer, "Details");
    EXPECT_EQ(Kind::Group, rowOf(group)->kind);
    EXPECT_LT(indexOf(group), indexOf(shapeOf(circle))) << "top first: the group was added above the circle";

    document().undoStack().undo();
    EXPECT_EQ(nullptr, rowOf(group));
    document().undoStack().undo();
    EXPECT_EQ(0u, count(Kind::Shape));
    document().undoStack().redo();
    EXPECT_EQ(1u, count(Kind::Shape));
}

TEST_F(OutlineTest, rowsShowLabelsAndARenameSetsTheLabelAndTheNameAsOneUndoStep) {
    const curvy::NodeRef layer = document().addLayer("Ink");
    const curvy::NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const curvy::NodeRef object = document().itemOf(circle);
    document().setObjectLabel(object, "Big dot");
    ASSERT_NE(nullptr, rowOf(object));
    EXPECT_EQ("Big dot", rowOf(object)->text);

    panel().body().setBounds(newui::Rect(0.0f, 0.0f, 260.0f, 400.0f));   // the hidden test window leaves the dock 0 wide; the field needs a row to lie over
    ASSERT_TRUE(panel().beginRename(indexOf(object)));
    ASSERT_TRUE(panel().renaming().has_value());
    EXPECT_EQ(*panel().renaming(), indexOf(object));
    EXPECT_TRUE(panel().renameField()->isVisible());
    EXPECT_EQ(u"Big dot", panel().renameField()->text());
    EXPECT_FALSE(panel().beginRename(indexOf(circle))) << "a node inside a shape is no object to rename";

    const std::size_t steps = document().undoStack().depth();
    EXPECT_TRUE(panel().renameRow(indexOf(layer), "Ink & paint"));
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    EXPECT_FALSE(panel().renameField()->isVisible());
    EXPECT_EQ("Ink & paint", rowOf(layer)->text);
    EXPECT_EQ("Ink_paint", document().node(layer).name());

    EXPECT_FALSE(panel().renameRow(indexOf(object), "  ")) << "refused, and said";
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    document().undoStack().undo();
    EXPECT_EQ("Ink", rowOf(layer)->text);
}

TEST_F(OutlineTest, aFillWithNothingFeedingItIsListedWithoutAChipAndUndoStillWorks) {
    const curvy::NodeRef layer = document().addLayer();
    const curvy::NodeRef fill = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    ASSERT_NO_THROW(document().disconnectGraphNode(fill, 0)) << "the graph view's wire drag: the fill's chain no longer starts at a shape";
    const curvy::OutlineRow* row = rowOf(fill);
    ASSERT_NE(nullptr, row) << "still listed in its layer";
    EXPECT_FALSE(row->chip);
    ASSERT_NO_THROW(document().undoStack().undo());
    EXPECT_EQ(1u, count(Kind::Shape));
    const curvy::OutlineRow* again = rowOf(document().itemOf(fill));
    EXPECT_TRUE(again != nullptr && again->kind == Kind::Shape && again->chip) << "the circle is a shape again, with its colour";
}

TEST_F(OutlineTest, aShapeObjectsRowSelectsTheObjectAndTheRowsUnderItTheNodesInside) {
    const curvy::NodeRef layer = document().addLayer();
    const curvy::NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const curvy::NodeRef object = document().itemOf(circle);
    ASSERT_TRUE(document().node(object).hasTag(curvy::shapeTag));
    ASSERT_NE(object, shapeOf(circle));

    selection().set(shapeOf(circle));
    ASSERT_EQ(1u, panel().tree().selectedPaths().size()) << "a canvas pick shows on the source's row only, not on the object's";
    EXPECT_EQ(*panel().pathOfNode(shapeOf(circle)), *panel().tree().selectedPaths().begin());
    EXPECT_EQ(Kind::Shape, rowOf(object)->kind);
    EXPECT_LT(indexOf(object), indexOf(shapeOf(circle))) << "the object's row is above its chain";
    EXPECT_EQ("icons/node-object.svg", rowOf(object)->icon);
    EXPECT_EQ("icons/node-shape.svg", rowOf(shapeOf(circle))->icon) << "the object and its shape node have different icons";

    const std::optional<std::vector<std::size_t>> objectPath = panel().pathOfNode(object);
    ASSERT_TRUE(objectPath.has_value());
    panel().tree().setSelectedPath(*objectPath);
    EXPECT_EQ(std::vector<curvy::NodeRef>{object}, selection().items()) << "a click on the object's row selects the shape object";
    EXPECT_EQ(1u, panel().tree().selectedPaths().size());

    selection().set(shapeOf(circle));
    EXPECT_TRUE(panel().deleteSelected());
    EXPECT_FALSE(document().hasNode(object)) << "Delete on the source's row removes the whole shape object";
}

TEST_F(OutlineTest, theEyeHidesALayerByBypassingItAsOneUndoStep) {
    const curvy::NodeRef layer = document().addLayer();
    document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const std::size_t depth = document().undoStack().depth();

    EXPECT_TRUE(panel().toggleVisible(indexOf(layer)));
    EXPECT_FALSE(document().objectVisible(layer));
    EXPECT_TRUE(document().node(layer).bypassed()) << "hidden is bypassed";
    EXPECT_TRUE(rowOf(layer)->hidden);
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_EQ("Hide Layer", document().undoStack().undoDescription());

    document().undoStack().undo();
    EXPECT_TRUE(document().objectVisible(layer));
    EXPECT_FALSE(rowOf(layer)->hidden);

    const curvy::NodeRef group = document().addGroup(layer);
    document().setObjectVisible(group, false);
    EXPECT_EQ("Hide Group", document().undoStack().undoDescription());
    const curvy::NodeRef circle = document().addCircle(layer, 300.0f, 100.0f, 30.0f, kRed);
    EXPECT_THROW(document().setObjectVisible(circle, false), std::runtime_error) << "only layers and groups have an eye";
}

TEST_F(OutlineTest, aLockedLayersShapesAreNotPickedButCanStillBeChosenDirectly) {
    const curvy::NodeRef layer = document().addLayer();
    const curvy::NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const std::string key = document().shapeKeyOf(shapeOf(circle));
    ASSERT_FALSE(key.empty());
    EXPECT_TRUE(selection().pickShapeKey(key).valid());

    EXPECT_TRUE(panel().toggleLocked(indexOf(layer)));
    EXPECT_TRUE(document().objectLocked(layer));
    EXPECT_TRUE(rowOf(layer)->locked);
    EXPECT_EQ("Lock Layer", document().undoStack().undoDescription());
    EXPECT_TRUE(selection().isShapeKeyLocked(key));
    EXPECT_FALSE(selection().pickShapeKey(key).valid()) << "a click passes over it";
    EXPECT_FALSE(selection().selectShapeKey(key, false));
    EXPECT_FALSE(selection().selectShapeKeys({key}, curvy::SelectionModel::Combine::Replace));
    EXPECT_TRUE(selection().items().empty());
    EXPECT_TRUE(selection().set(shapeOf(circle))) << "the Outline and the graph view still choose it";

    document().undoStack().undo();
    EXPECT_FALSE(selection().isShapeKeyLocked(key));
}

TEST_F(OutlineTest, selectionGoesBothWaysAndALayerRowMakesItsLayerActive) {
    const curvy::NodeRef bottom = document().addLayer("Bottom");
    const curvy::NodeRef top = document().addLayer("Top");
    const curvy::NodeRef circle = document().addCircle(bottom, 100.0f, 100.0f, 30.0f, kRed);

    selection().set(shapeOf(circle));
    const std::optional<std::vector<std::size_t>> shapePath = panel().pathOfNode(shapeOf(circle));
    ASSERT_TRUE(shapePath.has_value());
    EXPECT_TRUE(panel().tree().isSelected(*shapePath)) << "the canvas's selection shows in the tree";
    EXPECT_EQ(bottom, selection().activeLayer()) << "selecting a shape makes its layer active";
    EXPECT_TRUE(rowOf(bottom)->active);

    const std::optional<std::vector<std::size_t>> topPath = panel().pathOfNode(top);
    ASSERT_TRUE(topPath.has_value());
    panel().tree().setSelectedPath(*topPath);
    EXPECT_EQ(top, selection().primary()) << "a click on a row selects its node";
    EXPECT_EQ(top, selection().activeLayer());
    EXPECT_TRUE(rowOf(top)->active);
    EXPECT_FALSE(rowOf(bottom)->active);

    EXPECT_FALSE(selection().setActiveLayer(shapeOf(circle))) << "only a layer can be active";
    EXPECT_EQ(top, selection().activeLayer());
}

TEST_F(OutlineTest, aPressOnTheEyeTogglesItWithoutSelectingTheRow) {
    const curvy::NodeRef layer = document().addLayer();
    panel().setBounds(newui::Rect(0.0f, 0.0f, 280.0f, 420.0f));   // the test window does not lay the dock out
    panel().updateLayout();
    const std::optional<std::vector<std::size_t>> path = panel().pathOfNode(layer);
    ASSERT_TRUE(path.has_value());
    const std::optional<newui::Rect> rect = panel().tree().rectForPath(*path);
    ASSERT_TRUE(rect.has_value()) << "the tree has a size";
    float eyeX = -1.0f;
    for (float x = 0.0f; x < rect->width(); x += 1.0f) {
        if (curvy::outlineHitAt(*rowOf(layer), rect->width(), x) == curvy::OutlineHit::Eye) {
            eyeX = x + 2.0f;
            break;
        }
    }
    ASSERT_GE(eyeX, 0.0f);
    panel().tree().onMouseDown(panel().tree(), newui::Point(rect->left() + eyeX, rect->top() + rect->height() * 0.5f), 0, 0);
    EXPECT_FALSE(document().objectVisible(layer));
    EXPECT_TRUE(selection().items().empty()) << "the eye is not a row click";

    panel().tree().onMouseDown(panel().tree(), newui::Point(rect->left() + 40.0f, rect->top() + rect->height() * 0.5f), 0, 0);
    EXPECT_EQ(layer, selection().primary());

    // Two quick clicks on the eye: the second press comes as a double click, after a press on the row's name.
    const newui::Point eye(rect->left() + eyeX, rect->top() + rect->height() * 0.5f);
    panel().tree().onMouseDown(panel().tree(), eye, 0, 0);
    EXPECT_TRUE(document().objectVisible(layer));
    panel().tree().onMouseDblClick(panel().tree(), eye, 0, 0);
    EXPECT_FALSE(document().objectVisible(layer));
    EXPECT_FALSE(panel().renaming().has_value());
    panel().tree().onMouseDblClick(panel().tree(), newui::Point(rect->left() + 40.0f, eye.y), 0, 0);
    EXPECT_TRUE(panel().renaming().has_value()) << "on the name it still renames";
}

TEST_F(OutlineTest, newLayerNewGroupAndDeleteAreOneUndoStepEach) {
    EXPECT_TRUE(panel().newLayer());
    ASSERT_EQ(1u, document().childrenOf().size());
    const curvy::NodeRef layer = document().childrenOf().front();
    EXPECT_EQ(layer, selection().activeLayer()) << "the new layer is selected, so it is active";

    EXPECT_TRUE(panel().newGroup());
    ASSERT_EQ(1u, document().childrenOf(layer).size()) << "the group goes into the selected layer";
    const curvy::NodeRef group = document().childrenOf(layer).front();
    EXPECT_EQ(group, selection().primary());

    const curvy::NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const std::size_t depth = document().undoStack().depth();
    selection().set(shapeOf(circle));
    EXPECT_TRUE(panel().deleteSelected());
    EXPECT_EQ(0u, count(Kind::Shape)) << "the whole chain goes";
    EXPECT_EQ(1u, document().itemsOf(layer).size()) << "the group stays";
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    document().undoStack().undo();
    EXPECT_EQ(1u, count(Kind::Shape));

    selection().clear();
    EXPECT_FALSE(panel().deleteSelected()) << "nothing selected";
}

TEST_F(OutlineTest, theFilterKeepsMatchesAndTheRowsAboveThem) {
    const curvy::NodeRef layer = document().addLayer("Ink");
    document().addLayer("Paper");
    document().addGroup(layer, "Eyes");
    panel().setFilter("eye");
    ASSERT_EQ(2u, panel().rows().size()) << "Ink (dimmed) and Eyes";
    EXPECT_EQ("Ink", panel().rows()[0].text);
    EXPECT_TRUE(panel().rows()[0].dim);
    EXPECT_EQ("Eyes", panel().rows()[1].text);
    EXPECT_FALSE(panel().rows()[1].dim);
    panel().setFilter("");
    EXPECT_EQ(3u, panel().rows().size());
}

TEST_F(OutlineTest, flowFollowsTheWiringFromTheRenderNodeIntoEachObject) {
    const curvy::NodeRef layer = document().addLayer("Ink");
    const curvy::NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    panel().setMode(curvy::OutlinePanel::Mode::Flow);
    const auto& rows = panel().rows();
    ASSERT_FALSE(rows.empty());
    EXPECT_EQ(0u, rows.front().depth);
    EXPECT_EQ(document().network().displayNode(), rows.front().node.id) << "the render node on top";
    const curvy::OutlineRow* layerRow = rowOf(layer);
    ASSERT_NE(nullptr, layerRow);
    EXPECT_GE(layerRow->depth, 1u);
    EXPECT_TRUE(layerRow->toggles) << "objects keep their eye in Flow";
    const curvy::OutlineRow* circleRow = rowOf(circle);
    ASSERT_NE(nullptr, circleRow);
    EXPECT_GT(circleRow->depth, layerRow->depth) << "inside the layer's own network";
    EXPECT_EQ(std::string::npos, panel().status().find("layer")) << "Flow counts rows";

    panel().setMode(curvy::OutlinePanel::Mode::Document);
    EXPECT_EQ(Kind::Layer, panel().rows().front().kind);
}

TEST_F(OutlineTest, theActiveLayerOutlivesAClearedSelectionButNotItsLayer) {
    const curvy::NodeRef bottom = document().addLayer("Bottom");
    document().addLayer("Top");
    EXPECT_TRUE(selection().setActiveLayer(bottom));
    selection().clear();
    EXPECT_EQ(bottom, selection().activeLayer()) << "clearing the selection keeps the active layer";
    document().undoStack().undo();   // removes Top
    EXPECT_EQ(bottom, selection().activeLayer());
    document().undoStack().undo();   // removes Bottom
    EXPECT_FALSE(selection().activeLayer().valid()) << "a layer that is gone is not active";
}
