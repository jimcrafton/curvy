#include "curvy/document/itemtransformsession.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using jitnodes::Matrix2D;

    constexpr double kPi = 3.14159265358979323846;

    Matrix2D about(const Matrix2D& m, double x, double y) {
        return Matrix2D::translation(-x, -y).then(m).then(Matrix2D::translation(x, y));
    }

    // ED-06: transformItems and its live session. Layer A holds circle a1 (at 10, 50) and group G with circles g1 (100, 50) and g2 (140, 50),
    // all of radius 10.
    class TransformItemsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Transform", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
            a1_ = circle(layer_, 10.0f);
            group_ = document_.addGroup(layer_, "G");
            g1_ = circle(group_, 100.0f);
            g2_ = circle(group_, 140.0f);
        }

        NodeRef circle(const NodeRef& parent, float x) {
            return document_.addCircle(parent, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        std::array<double, 4> box(const NodeRef& item) {
            std::array<double, 4> b{};
            EXPECT_TRUE(document_.itemsBox({item}, b[0], b[1], b[2], b[3]));
            return b;
        }
        void expectBox(const std::array<double, 4>& got, const std::array<double, 4>& wanted, double tolerance = 0.02) {
            for (std::size_t i = 0; i < 4; ++i) {
                EXPECT_NEAR(got[i], wanted[i], tolerance) << "side " << i;
            }
        }
        std::array<double, 4> moved(const std::array<double, 4>& b, double dx, double dy) { return {b[0] + dx, b[1] + dy, b[2] + dx, b[3] + dy}; }
        std::string lastStep() { return document_.undoStack().undoDescription(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_, a1_, group_, g1_, g2_;
    };

}

TEST_F(TransformItemsTest, aMoveOfAShapeIsOneUndoStepAndGivesItALocalTransform) {
    EXPECT_FALSE(document_.itemTransform(a1_).valid());
    const auto before = box(a1_);
    const std::size_t steps = document_.undoStack().depth();

    const auto result = document_.transformItems({a1_}, Matrix2D::translation(15.0, 5.0), "Move");
    EXPECT_EQ(result.changed, 1u);
    EXPECT_EQ(result.skipped, 0u);
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(lastStep(), "Move");
    EXPECT_TRUE(document_.itemTransform(a1_).valid());
    expectBox(box(a1_), moved(before, 15.0, 5.0));

    document_.undoStack().undo();
    expectBox(box(a1_), before);
    EXPECT_FALSE(document_.itemTransform(a1_).valid()) << "undo takes the new local transform away too";
}

TEST_F(TransformItemsTest, scaleAndRotateAGroupAboutItsCentre) {
    expectBox(box(group_), {90.0, 40.0, 150.0, 60.0});
    document_.transformItems({group_}, about(Matrix2D::scaling(2.0, 1.0), 120.0, 50.0), "Scale");
    EXPECT_EQ(lastStep(), "Scale");
    expectBox(box(group_), {60.0, 40.0, 180.0, 60.0});

    document_.transformItems({group_}, about(Matrix2D::rotation(kPi / 2.0), 120.0, 50.0), "Rotate");
    EXPECT_EQ(lastStep(), "Rotate");
    expectBox(box(group_), {110.0, -10.0, 130.0, 110.0});
}

TEST_F(TransformItemsTest, severalItemsAreNamedWithTheCount) {
    document_.transformItems({a1_, g1_, g2_}, Matrix2D::translation(1.0, 0.0), "Move");
    EXPECT_EQ(lastStep(), "Move 3 shapes");
    document_.transformItems({a1_, group_}, Matrix2D::translation(1.0, 0.0), "Move");
    EXPECT_EQ(lastStep(), "Move 2 items");
}

TEST_F(TransformItemsTest, aShapeInsideARotatedAndScaledGroupMovesInDocumentSpace) {
    document_.setObjectTransform(group_, {{"tx", 20.0f}, {"rot", 30.0f}, {"sx", 2.0f}, {"sy", 0.5f}});
    const auto before = box(g1_);
    document_.transformItems({g1_}, Matrix2D::translation(10.0, -4.0), "Move");
    expectBox(box(g1_), moved(before, 10.0, -4.0));

    const double cx = (before[0] + before[2]) / 2.0 + 10.0, cy = (before[1] + before[3]) / 2.0 - 4.0;
    document_.transformItems({g1_}, about(Matrix2D::scaling(2.0), cx, cy), "Scale");
    const auto scaled = box(g1_);
    EXPECT_NEAR(scaled[2] - scaled[0], 2.0 * (before[2] - before[0]), 0.05);
    EXPECT_NEAR(scaled[3] - scaled[1], 2.0 * (before[3] - before[1]), 0.05);
    EXPECT_NEAR((scaled[0] + scaled[2]) / 2.0, cx, 0.05);
}

TEST_F(TransformItemsTest, anItemWithAnOffsetKeepsItsOffset) {
    const NodeRef xform = document_.addLocalTransform(a1_);
    const Matrix2D offset = about(Matrix2D::rotation(kPi / 4.0), 10.0, 50.0).then(Matrix2D::translation(30.0, 0.0));
    document_.node(xform).setTransformOffset(offset);
    document_.graphReplaced();
    const auto before = box(a1_);

    document_.transformItems({a1_}, Matrix2D::translation(0.0, 12.0), "Move");
    expectBox(box(a1_), moved(before, 0.0, 12.0));
    EXPECT_TRUE(document_.transformOffset(a1_) == document_.node(xform).transformOffset());
    const Matrix2D kept = document_.transformOffset(a1_);
    EXPECT_NEAR(kept.e, float(offset.e), 1e-3);
    EXPECT_NEAR(kept.a, float(offset.a), 1e-6);
}

TEST_F(TransformItemsTest, aKeyedValueHasItsKeyChangedAndAutoKeyAddsOne) {
    const NodeRef xform = document_.addLocalTransform(a1_);
    jitnodes::Keyframe first;
    first.time = 0.0;
    first.value = 0.0f;
    jitnodes::Keyframe last;
    last.time = 1.0;
    last.value = 40.0f;
    document_.node(xform).setKeyframes("tx", {first, last});
    document_.setTime(0.0);

    document_.transformItems({a1_}, Matrix2D::translation(7.0, 0.0), "Move");
    const std::vector<jitnodes::Keyframe> keys = document_.node(xform).keyframes("tx");
    ASSERT_EQ(keys.size(), 2u) << "the key at the current time changes; no key is added";
    EXPECT_NEAR(keys[0].value, 7.0, 1e-4);
    EXPECT_NEAR(keys[1].value, 40.0, 1e-4);
    EXPECT_TRUE(document_.node(xform).keyframes("ty").empty()) << "a value that does not change is not written";

    document_.setAutoKey(true);
    document_.transformItems({g1_}, Matrix2D::translation(0.0, 3.0), "Move");
    const NodeRef local = document_.itemTransform(g1_);
    ASSERT_TRUE(local.valid());
    EXPECT_EQ(document_.node(local).keyframes("ty").size(), 1u);
    EXPECT_TRUE(document_.node(local).keyframes("tx").empty());
    document_.setAutoKey(false);
}

TEST_F(TransformItemsTest, aValueDrivenByAnExpressionIsRefusedAndNothingChanges) {
    const NodeRef xform = document_.addLocalTransform(a1_);
    document_.setGraphExpression(xform, "tx", "5");
    const std::string graph = document_.graphToText();
    const std::size_t steps = document_.undoStack().depth();
    try {
        document_.transformItems({a1_, g1_}, Matrix2D::translation(10.0, 0.0), "Move");
        FAIL() << "the move should be refused";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("expression"), std::string::npos) << error.what();
    }
    EXPECT_EQ(document_.undoStack().depth(), steps);
    EXPECT_EQ(document_.graphToText(), graph);

    document_.transformItems({a1_}, Matrix2D::translation(0.0, 10.0), "Move");   // ty is free
    EXPECT_EQ(lastStep(), "Move");
}

TEST_F(TransformItemsTest, aMatrixScaledToNothingIsRefused) {
    EXPECT_THROW(document_.transformItems({a1_}, Matrix2D::scaling(0.0, 1.0), "Scale"), std::runtime_error);
    EXPECT_FALSE(document_.itemTransform(a1_).valid());
}

TEST_F(TransformItemsTest, lockedItemsAreSkippedAndCounted) {
    document_.setObjectLocked(group_, true);
    const auto before = box(g1_);
    const auto result = document_.transformItems({a1_, g1_}, Matrix2D::translation(5.0, 0.0), "Move");
    EXPECT_EQ(result.changed, 1u);
    EXPECT_EQ(result.skipped, 1u);
    expectBox(box(g1_), before);

    const std::size_t steps = document_.undoStack().depth();
    const auto none = document_.transformItems({g1_}, Matrix2D::translation(5.0, 0.0), "Move");
    EXPECT_EQ(none.changed, 0u);
    EXPECT_EQ(none.skipped, 1u);
    EXPECT_EQ(document_.undoStack().depth(), steps);
}

TEST_F(TransformItemsTest, theSessionPreviewsLiveAndCancelRestoresExactly) {
    const std::string graph = document_.graphToText();
    const std::size_t steps = document_.undoStack().depth();
    const auto before = box(a1_);
    curvy::ItemTransformSession session(document_);
    ASSERT_TRUE(session.begin({a1_, group_}));
    ASSERT_TRUE(session.preview(Matrix2D::translation(20.0, 0.0)));
    expectBox(box(a1_), moved(before, 20.0, 0.0));
    ASSERT_TRUE(session.preview(Matrix2D::translation(0.0, 8.0)));
    expectBox(box(a1_), moved(before, 0.0, 8.0));
    EXPECT_EQ(document_.undoStack().depth(), steps) << "previews make no undo step";

    session.cancel();
    EXPECT_FALSE(session.active());
    EXPECT_EQ(document_.graphToText(), graph);
    EXPECT_EQ(document_.undoStack().depth(), steps);
}

TEST_F(TransformItemsTest, theSessionCommitsOneStepAndNothingWhenUnchanged) {
    const std::size_t steps = document_.undoStack().depth();
    curvy::ItemTransformSession session(document_);
    ASSERT_TRUE(session.begin({a1_}));
    ASSERT_TRUE(session.preview(Matrix2D::translation(20.0, 0.0)));
    ASSERT_TRUE(session.preview(Matrix2D::translation(0.0, 0.0)));
    EXPECT_FALSE(session.commit("Move")) << "back where it started: no step";
    EXPECT_EQ(document_.undoStack().depth(), steps);

    ASSERT_TRUE(session.begin({a1_}));
    ASSERT_TRUE(session.preview(Matrix2D::translation(3.0, 4.0)));
    EXPECT_TRUE(session.commit("Move"));
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
}

TEST_F(TransformItemsTest, aGroupsTransformIsItsOwn) {
    const NodeRef xform = group_;
    ASSERT_TRUE(document_.hasNode(xform));
    EXPECT_EQ(document_.transformItemOf(group_), group_);
    expectBox(box(xform), {90.0, 40.0, 150.0, 60.0});

    const std::array<double, 4> before = box(g1_);
    const auto result = document_.transformItems({xform}, Matrix2D::translation(5.0, 7.0), "Move");
    EXPECT_EQ(result.changed, 1u);
    expectBox(box(g1_), moved(before, 5.0, 7.0));
    expectBox(box(a1_), {0.0, 40.0, 20.0, 60.0});
    EXPECT_NEAR(document_.node(xform).getFloat("tx"), 5.0, 1e-4) << "the group's transform, not its members'";
    EXPECT_FALSE(document_.itemLocked(xform));
    document_.setObjectLocked(group_, true);
    EXPECT_TRUE(document_.itemLocked(xform));
}

namespace {

    // TC-16, "Scaling a live shape changes its size": a scale of a rect, ellipse, polygon or star writes its generator's size where the shape
    // keeps its kind, and its transform where it cannot.
    class ScaleShapeSizeTest : public TransformItemsTest {
    protected:
        NodeRef shape(const std::string& type, const std::map<std::string, float>& params) {
            return document_.addShape(layer_, type, params, curvy::SketchDocument::PathLook());
        }
        float param(const NodeRef& shape, const char* name) { return document_.node(document_.shapeGenerator(shape)).getFloat(name); }
        float xform(const NodeRef& shape, const char* name) {
            const NodeRef local = document_.itemTransform(shape);
            return local.valid() ? document_.node(local).getFloat(name) : (std::string(name) == "sx" || std::string(name) == "sy" ? 1.0f : 0.0f);
        }
        bool scale(const NodeRef& shape, double sx, double sy, double x, double y, bool bySize) {
            curvy::ItemTransformSession session(document_);
            session.setScaleShapeSize(bySize);
            if (!session.begin({shape})) {
                return false;
            }
            if (!session.preview(about(Matrix2D::scaling(sx, sy), x, y))) {
                session.cancel();
                return false;
            }
            return session.commit("Scale");
        }
    };

}

TEST_F(ScaleShapeSizeTest, offAScaleWritesTheTransformAndLeavesTheSize) {
    const NodeRef rect = shape("rect", {{"x", 10.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 50.0f}, {"radius", 8.0f}});
    ASSERT_TRUE(scale(rect, 2.0, 3.0, 10.0, 20.0, false));
    EXPECT_FLOAT_EQ(param(rect, "width"), 100.0f);
    EXPECT_NEAR(xform(rect, "sx"), 2.0, 1e-4);
    EXPECT_NEAR(xform(rect, "sy"), 3.0, 1e-4);
}

TEST_F(ScaleShapeSizeTest, onARectGetsItsSizeAndPlaceAsOneUndoStepAndKeepsItsCorners) {
    const NodeRef rect = shape("rect", {{"x", 10.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 50.0f}, {"radius", 8.0f}});
    const auto before = box(rect);
    const std::size_t steps = document_.undoStack().depth();
    ASSERT_TRUE(scale(rect, 2.0, 3.0, 60.0, 45.0, true));
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_NEAR(param(rect, "width"), 200.0, 1e-3);
    EXPECT_NEAR(param(rect, "height"), 150.0, 1e-3);
    EXPECT_NEAR(param(rect, "x"), -40.0, 1e-3);
    EXPECT_NEAR(param(rect, "y"), -30.0, 1e-3);
    EXPECT_FLOAT_EQ(param(rect, "radius"), 8.0f) << "the corners stay round";
    EXPECT_NEAR(xform(rect, "sx"), 1.0, 1e-6);
    EXPECT_NEAR(xform(rect, "sy"), 1.0, 1e-6);

    document_.undoStack().undo();
    EXPECT_FLOAT_EQ(param(rect, "width"), 100.0f);
    expectBox(box(rect), before);
}

TEST_F(ScaleShapeSizeTest, aMirrorKeepsAPositiveSizeAndAMoveStillWritesTheTransform) {
    const NodeRef rect = shape("rect", {{"x", 10.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 50.0f}});
    ASSERT_TRUE(scale(rect, -1.0, 1.0, 10.0, 20.0, true));
    EXPECT_NEAR(param(rect, "x"), -90.0, 1e-3);
    EXPECT_NEAR(param(rect, "width"), 100.0, 1e-3);

    curvy::ItemTransformSession session(document_);
    session.setScaleShapeSize(true);
    ASSERT_TRUE(session.begin({rect}));
    ASSERT_TRUE(session.preview(Matrix2D::translation(5.0, 0.0)));
    ASSERT_TRUE(session.commit("Move"));
    EXPECT_NEAR(param(rect, "x"), -90.0, 1e-3);
    EXPECT_NEAR(xform(rect, "tx"), 5.0, 1e-4);
}

TEST_F(ScaleShapeSizeTest, anEllipseScalesItsRadiiEachWay) {
    const NodeRef ellipse = shape("ellipse", {{"cx", 50.0f}, {"cy", 50.0f}, {"rx", 40.0f}, {"ry", 20.0f}});
    ASSERT_TRUE(scale(ellipse, 0.5, 2.0, 10.0, 30.0, true));
    EXPECT_NEAR(param(ellipse, "rx"), 20.0, 1e-3);
    EXPECT_NEAR(param(ellipse, "ry"), 40.0, 1e-3);
    EXPECT_NEAR(param(ellipse, "cx"), 30.0, 1e-3);
    EXPECT_NEAR(param(ellipse, "cy"), 70.0, 1e-3);
}

TEST_F(ScaleShapeSizeTest, aPolygonOrStarTakesAnEvenScaleAndAnUnevenOneGoesToTheTransform) {
    const NodeRef star = shape("star", {{"cx", 50.0f}, {"cy", 50.0f}, {"outer", 40.0f}, {"inner", 20.0f}});
    ASSERT_TRUE(scale(star, 1.5, 1.5, 50.0, 50.0, true));
    EXPECT_NEAR(param(star, "outer"), 60.0, 1e-3);
    EXPECT_NEAR(param(star, "inner"), 30.0, 1e-3);
    EXPECT_NEAR(xform(star, "sx"), 1.0, 1e-6);

    ASSERT_TRUE(scale(star, 2.0, 1.0, 50.0, 50.0, true));
    EXPECT_NEAR(param(star, "outer"), 60.0, 1e-3) << "a star scaled one way is no star of its generator";
    EXPECT_NEAR(xform(star, "sx"), 2.0, 1e-4);

    const NodeRef polygon = shape("polygon", {{"cx", 0.0f}, {"cy", 0.0f}, {"radius", 30.0f}});
    ASSERT_TRUE(scale(polygon, 0.5, 0.5, 0.0, 0.0, true));
    EXPECT_NEAR(param(polygon, "radius"), 15.0, 1e-3);
}

TEST_F(ScaleShapeSizeTest, aTurnedRectOrADrivenSizeGoesToTheTransform) {
    const NodeRef turned = shape("rect", {{"x", 0.0f}, {"y", 0.0f}, {"width", 100.0f}, {"height", 50.0f}, {"rotation", 30.0f}});
    ASSERT_TRUE(scale(turned, 2.0, 2.0, 0.0, 0.0, true));
    EXPECT_FLOAT_EQ(param(turned, "width"), 100.0f);
    EXPECT_NEAR(xform(turned, "sx"), 2.0, 1e-4);

    const NodeRef driven = shape("rect", {{"x", 0.0f}, {"y", 0.0f}, {"width", 100.0f}, {"height", 50.0f}});
    ASSERT_TRUE(document_.setGraphExpression(document_.shapeGenerator(driven), "width", "100").empty());
    ASSERT_TRUE(scale(driven, 2.0, 2.0, 0.0, 0.0, true));
    EXPECT_FALSE(document_.node(document_.shapeGenerator(driven)).expression("width").empty()) << "the expression stays";
    EXPECT_NEAR(xform(driven, "sx"), 2.0, 1e-4);
}

TEST_F(ScaleShapeSizeTest, aKeyedSizeIsKeyedAtTheCurrentTime) {
    const NodeRef rect = shape("rect", {{"x", 0.0f}, {"y", 0.0f}, {"width", 100.0f}, {"height", 50.0f}});
    const NodeRef generator = document_.shapeGenerator(rect);
    document_.setGraphKey(generator, "width", 100.0f);
    document_.setTime(1.0);
    ASSERT_TRUE(scale(rect, 2.0, 2.0, 0.0, 0.0, true));
    EXPECT_TRUE(document_.hasKeyAtTime(generator, "width"));
    EXPECT_EQ(document_.node(generator).keyframes("width").size(), 2u);
    EXPECT_FALSE(document_.hasKeyAtTime(generator, "height")) << "an unkeyed size is set plainly";
    EXPECT_NEAR(param(rect, "height"), 100.0, 1e-3);
}
