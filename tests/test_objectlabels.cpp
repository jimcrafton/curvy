#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    // TC-16: display labels. Layer A holds the rect shape object Rectangle1 and Box, a circle whose ty follows Rectangle1's.
    class ObjectLabelsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Labels", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
            rect_ = document_.addShape(layer_, "rect", {{"x", 10.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 50.0f}}, curvy::SketchDocument::PathLook(),
                                       "Rectangle1");
            box_ = document_.addCircle(layer_, 200.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            ASSERT_TRUE(document_.setGraphExpression(item(box_), "ty", "Rectangle1.ty + 5").empty());
        }

        NodeRef item(const NodeRef& node) { return document_.itemOf(node); }
        const jitnodes::Node& node(const NodeRef& ref) { return document_.node(ref); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_, rect_, box_;
    };

}

TEST(ObjectLabels, anIdentifierKeepsLettersDigitsAndUnderscoresAndJoinsTheRest) {
    EXPECT_EQ(curvy::identifierOf("Rectangle 1"), "Rectangle_1");
    EXPECT_EQ(curvy::identifierOf("  big -- red star!"), "big_red_star");
    EXPECT_EQ(curvy::identifierOf("3 circles"), "_3_circles");
    EXPECT_EQ(curvy::identifierOf("x_y"), "x_y");
    EXPECT_EQ(curvy::identifierOf("***"), "object");
    EXPECT_EQ(curvy::identifierOf(""), "object");
}

TEST_F(ObjectLabelsTest, anObjectWithoutALabelShowsItsName) {
    EXPECT_EQ(curvy::objectLabel(node(item(rect_))), "Rectangle1");
    EXPECT_EQ(document_.itemLabel(rect_), "Rectangle1") << "a node of the chain stands for its object";
    EXPECT_EQ(document_.itemLabel(layer_), "A");
    EXPECT_EQ(document_.itemLabel(NodeRef()), "");
}

TEST_F(ObjectLabelsTest, setObjectLabelKeepsTheNameAndIsOneUndoStep) {
    const std::size_t steps = document_.undoStack().depth();
    document_.setObjectLabel(rect_, "Rectangle 1");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Rename");
    EXPECT_EQ(node(item(rect_)).name(), "Rectangle1");
    EXPECT_EQ(curvy::objectLabel(node(item(rect_))), "Rectangle 1");
    EXPECT_EQ(node(item(rect_)).tagValue(curvy::labelTagKey), "Rectangle 1");

    document_.setObjectLabel(rect_, "Rectangle 1");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1) << "the same label again changes nothing";

    document_.undoStack().undo();
    EXPECT_EQ(curvy::objectLabel(node(item(rect_))), "Rectangle1");
    EXPECT_FALSE(node(item(rect_)).hasTag(std::string(curvy::labelTagKey) + ":Rectangle 1"));
}

TEST_F(ObjectLabelsTest, renameObjectMakesTheNameAnIdentifierAndExpressionsFollow) {
    const std::size_t steps = document_.undoStack().depth();
    const NodeRef renamed = document_.renameObject(rect_, "Front door");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(node(renamed).name(), "Front_door");
    EXPECT_EQ(curvy::objectLabel(node(renamed)), "Front door");
    EXPECT_EQ(node(document_.shapeGenerator(rect_)).name(), "Front_door_geo") << "the generator follows its object";
    EXPECT_EQ(node(item(box_)).expression("ty"), "Front_door.ty + 5");

    document_.renameObject(rect_, "Front_door");
    EXPECT_EQ(curvy::objectLabel(node(item(rect_))), "Front_door");
    EXPECT_FALSE(node(item(rect_)).tagValue(curvy::labelTagKey).has_value()) << "a label that is the name is not kept";

    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_EQ(node(item(rect_)).name(), "Rectangle1");
    EXPECT_EQ(node(item(box_)).expression("ty"), "Rectangle1.ty + 5");
}

TEST_F(ObjectLabelsTest, renameObjectKeepsNamesUniqueAndRefusesAnEmptyLabelOrANodeOfNoObject) {
    const std::string boxName = node(item(box_)).name();
    const NodeRef renamed = document_.renameObject(rect_, boxName);
    EXPECT_NE(node(renamed).name(), boxName) << "a sibling has the name";
    EXPECT_EQ(curvy::objectLabel(node(renamed)), boxName) << "the label is still what was typed";

    const std::size_t steps = document_.undoStack().depth();
    EXPECT_THROW(document_.renameObject(rect_, "   "), std::runtime_error);
    EXPECT_THROW(document_.renameObject(NodeRef(), "x"), std::runtime_error);
    EXPECT_EQ(document_.undoStack().depth(), steps);
}

TEST_F(ObjectLabelsTest, layersAndGroupsAreRenamedTheSameWay) {
    const NodeRef group = document_.addGroup(layer_, "G");
    document_.renameObject(group, "Trees & bushes");
    document_.renameObject(layer_, "Background");
    EXPECT_EQ(node(group).name(), "Trees_bushes");
    EXPECT_EQ(curvy::objectLabel(node(group)), "Trees & bushes");
    EXPECT_EQ(node(layer_).name(), "Background");
    EXPECT_EQ(curvy::objectLabel(node(layer_)), "Background");
}

TEST_F(ObjectLabelsTest, aLabelIsSavedOnlyWhenItDiffersAndComesBack) {
    document_.setObjectLabel(rect_, "Rectangle 1");
    const std::filesystem::path path = curvytest::tempFile("curvy_test_objectlabels.curvy");
    std::filesystem::remove(path);
    ASSERT_TRUE(document_.save(path.u8string()));

    auto& loaded = *owner_.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
    bool found = false;
    bool boxLabelled = false;
    const std::string boxName = node(item(box_)).name();
    const std::vector<NodeRef> layers = loaded.childrenOf();
    ASSERT_EQ(layers.size(), 1u);
    for (const NodeRef& shape : loaded.itemsOf(layers[0])) {
        const jitnodes::Node& object = loaded.node(loaded.itemOf(shape));
        if (object.name() == "Rectangle1") {
            found = true;
            EXPECT_EQ(curvy::objectLabel(object), "Rectangle 1");
        } else if (object.name() == boxName) {
            boxLabelled = object.tagValue(curvy::labelTagKey).has_value();
        }
    }
    EXPECT_TRUE(found);
    EXPECT_FALSE(boxLabelled);
    std::filesystem::remove(path);
}
