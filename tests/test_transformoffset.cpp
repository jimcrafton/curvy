#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {

    using curvy::NodeRef;
    using jitnodes::Matrix2D;
    using Part = curvy::SketchDocument::TransformPart;

    // AN-16: the transform offset. Layer A holds circle c (at 100, 50) and group G with circle g.
    class TransformOffsetTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Offset", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
            circle_ = document_.addCircle(layer_, 100.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            group_ = document_.addGroup(layer_, "G");
            document_.addCircle(group_, 200.0f, 80.0f, 10.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
        }

        NodeRef xform() { return document_.itemTransform(circle_); }
        jitnodes::Node& xformNode() { return document_.node(xform()); }
        float value(const char* name) { return document_.networkOf(xform().scope).paramValue(xform().id, name); }
        // The circle's points as its transform node draws them at time t.
        std::vector<std::pair<float, float>> points(double t) {
            document_.setTime(t);
            const jitnodes::GeometryHandle geometry = document_.cook(xform());
            std::vector<std::pair<float, float>> out;
            for (std::size_t i = 0; i < geometry->pointCount(); i += 7) {
                out.emplace_back(geometry->x()[i], geometry->y()[i]);
            }
            return out;
        }
        void expectSamePoints(const std::vector<std::pair<float, float>>& a, const std::vector<std::pair<float, float>>& b) {
            ASSERT_EQ(a.size(), b.size());
            for (std::size_t i = 0; i < a.size(); ++i) {
                EXPECT_NEAR(a[i].first, b[i].first, 0.01f);
                EXPECT_NEAR(a[i].second, b[i].second, 0.01f);
            }
        }
        void key(const char* name, std::vector<std::pair<double, float>> keys, jitnodes::KeyInterp interp = jitnodes::KeyInterp::linear) {
            std::vector<jitnodes::Keyframe> made;
            for (const auto& [time, v] : keys) {
                jitnodes::Keyframe k;
                k.time = time;
                k.value = v;
                k.interp = interp;
                made.push_back(k);
            }
            xformNode().setKeyframes(name, made);
        }
        std::string lastStep() { return document_.undoStack().undoDescription(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_, circle_, group_;
    };

}

TEST_F(TransformOffsetTest, zeroAllMovesTheValuesIntoTheOffsetAndKeepsTheShapeInPlace) {
    document_.setShapeTransform(circle_, {{"tx", 20.0f}, {"ty", 5.0f}, {"rot", 30.0f}, {"sx", 1.5f}, {"skew", 10.0f}});
    EXPECT_TRUE(document_.transformOffset(circle_) == Matrix2D());
    const auto before = points(0.0);

    const auto result = document_.zeroTransforms({circle_}, Part::All);
    EXPECT_EQ(result.changed, 1u);
    EXPECT_TRUE(result.refused.empty());
    EXPECT_EQ(lastStep(), "Zero Transform");
    EXPECT_NEAR(value("tx"), 0.0f, 1e-3f);
    EXPECT_NEAR(value("ty"), 0.0f, 1e-3f);
    EXPECT_NEAR(value("rot"), 0.0f, 1e-3f);
    EXPECT_NEAR(value("sx"), 1.0f, 1e-4f);
    EXPECT_NEAR(value("sy"), 1.0f, 1e-4f);
    EXPECT_NEAR(value("skew"), 0.0f, 1e-3f);
    EXPECT_FALSE(document_.transformOffset(circle_) == Matrix2D());
    expectSamePoints(points(0.0), before);

    document_.undoStack().undo();
    EXPECT_FLOAT_EQ(value("tx"), 20.0f);
    EXPECT_TRUE(document_.transformOffset(circle_) == Matrix2D());
}

TEST_F(TransformOffsetTest, eachPartZeroesOnlyItsOwnValues) {
    document_.setShapeTransform(circle_, {{"tx", 20.0f}, {"ty", 5.0f}, {"rot", 30.0f}, {"sx", 1.5f}, {"sy", 0.5f}});
    const auto before = points(0.0);

    EXPECT_EQ(document_.zeroTransforms({circle_}, Part::Rotate).changed, 1u);
    EXPECT_EQ(lastStep(), "Zero Rotation");
    EXPECT_NEAR(value("rot"), 0.0f, 1e-3f);
    EXPECT_NEAR(value("tx"), 20.0f, 1e-3f);
    EXPECT_NEAR(value("sx"), 1.5f, 1e-4f);
    expectSamePoints(points(0.0), before);

    EXPECT_EQ(document_.zeroTransforms({circle_}, Part::Scale).changed, 1u);
    EXPECT_NEAR(value("sx"), 1.0f, 1e-4f);
    EXPECT_NEAR(value("sy"), 1.0f, 1e-4f);
    EXPECT_NEAR(value("tx"), 20.0f, 1e-3f);
    expectSamePoints(points(0.0), before);

    EXPECT_EQ(document_.zeroTransforms({circle_}, Part::Move).changed, 1u);
    EXPECT_NEAR(value("tx"), 0.0f, 1e-3f);
    EXPECT_NEAR(value("ty"), 0.0f, 1e-3f);
    expectSamePoints(points(0.0), before);

    const auto again = document_.zeroTransforms({circle_}, Part::All);
    EXPECT_EQ(again.changed, 0u);   // nothing left to zero
    EXPECT_TRUE(again.refused.empty());
}

TEST_F(TransformOffsetTest, extractPutsTheOffsetBackAndResetDropsIt) {
    document_.setShapeTransform(circle_, {{"tx", 20.0f}, {"rot", 30.0f}, {"sx", 1.5f}});
    const auto before = points(0.0);
    document_.zeroTransforms({circle_}, Part::All);

    EXPECT_EQ(document_.extractOffsets({circle_}).changed, 1u);
    EXPECT_EQ(lastStep(), "Extract Offset");
    EXPECT_TRUE(document_.transformOffset(circle_) == Matrix2D());
    EXPECT_NEAR(value("tx"), 20.0f, 1e-3f);
    EXPECT_NEAR(value("rot"), 30.0f, 1e-3f);
    EXPECT_NEAR(value("sx"), 1.5f, 1e-4f);
    expectSamePoints(points(0.0), before);

    document_.zeroTransforms({circle_}, Part::All);
    EXPECT_EQ(document_.resetOffsets({circle_}).changed, 1u);
    EXPECT_EQ(lastStep(), "Reset Offset");
    EXPECT_TRUE(document_.transformOffset(circle_) == Matrix2D());
    EXPECT_NEAR(value("tx"), 0.0f, 1e-3f);
    EXPECT_GT(std::fabs(points(0.0)[0].first - before[0].first), 1.0f);   // without its offset the circle moves
    EXPECT_EQ(document_.resetOffsets({circle_}).changed, 0u);
}

TEST_F(TransformOffsetTest, aKeyedMoveIsZeroedByShiftingItsKeys) {
    document_.addLocalTransform(circle_);
    key("tx", {{0.0, 0.0f}, {1.0, 100.0f}}, jitnodes::KeyInterp::smooth);
    document_.setTime(0.5);
    const float now = value("tx");
    std::vector<std::vector<std::pair<float, float>>> before;
    for (const double t : {0.0, 0.25, 0.5, 1.0, 1.5}) {
        before.push_back(points(t));
    }
    document_.setTime(0.5);

    const auto result = document_.zeroTransforms({circle_}, Part::Move);
    ASSERT_EQ(result.changed, 1u) << (result.refused.empty() ? "" : result.refused[0]);
    ASSERT_EQ(xformNode().keyframes("tx").size(), 2u);
    EXPECT_NEAR(xformNode().keyframes("tx")[0].value, -now, 1e-3f);
    EXPECT_EQ(xformNode().keyframes("tx")[0].interp, jitnodes::KeyInterp::smooth);
    EXPECT_NEAR(value("tx"), 0.0f, 1e-3f);
    std::size_t i = 0;
    for (const double t : {0.0, 0.25, 0.5, 1.0, 1.5}) {
        expectSamePoints(points(t), before[i++]);
    }
}

TEST_F(TransformOffsetTest, aKeyedTurnWithAScaleIsKeptWithAKeyOnEveryFrame) {
    document_.setShapeTransform(circle_, {{"sx", 2.0f}});
    key("rot", {{0.0, 0.0f}, {1.0, 90.0f}});
    std::vector<std::vector<std::pair<float, float>>> before;
    for (int frame = 0; frame <= 48; frame += 6) {
        before.push_back(points(frame / document_.frameRate()));
    }
    document_.setTime(0.5);

    const auto result = document_.zeroTransforms({circle_}, Part::Scale);
    ASSERT_EQ(result.changed, 1u) << (result.refused.empty() ? "" : result.refused[0]);
    EXPECT_GT(xformNode().keyframes("sx").size(), 2u);   // the scale now varies as the turn does
    std::size_t i = 0;
    for (int frame = 0; frame <= 48; frame += 6) {
        expectSamePoints(points(frame / document_.frameRate()), before[i++]);
    }
}

TEST_F(TransformOffsetTest, aValueDrivenByAnExpressionIsNotRewritten) {
    document_.setShapeTransform(circle_, {{"rot", 30.0f}, {"sx", 2.0f}});
    xformNode().setExpression("tx", "time * 10");
    document_.setTime(0.5);
    const std::size_t steps = document_.undoStack().depth();

    const auto refused = document_.zeroTransforms({circle_}, Part::Move);
    EXPECT_EQ(refused.changed, 0u);
    ASSERT_EQ(refused.refused.size(), 1u);
    EXPECT_NE(refused.refused[0].find("expression"), std::string::npos);
    EXPECT_EQ(xformNode().expression("tx"), "time * 10");
    EXPECT_TRUE(document_.transformOffset(circle_) == Matrix2D());
    EXPECT_EQ(document_.undoStack().depth(), steps);

    xformNode().setExpression("tx", "");
    xformNode().setExpression("rot", "time * 90");
    document_.setShapeTransform(circle_, {{"tx", 20.0f}});
    const auto before = points(0.25);
    document_.setTime(0.5);
    const auto kept = document_.zeroTransforms({circle_}, Part::Move);
    EXPECT_EQ(kept.changed, 1u);   // the turn's expression does not change
    EXPECT_EQ(xformNode().expression("rot"), "time * 90");
    expectSamePoints(points(0.25), before);
}

TEST_F(TransformOffsetTest, pasteMovesAnItemWithAnOffsetOnThePage) {
    document_.setShapeTransform(circle_, {{"rot", 90.0f}, {"sx", 2.0f}});
    document_.zeroTransforms({circle_}, Part::All);
    const std::string text = document_.copyItems({circle_});
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(text, x0, y0, x1, y1));

    const std::vector<NodeRef> pasted = document_.pasteItems(text, layer_, 15.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_FALSE(document_.transformOffset(pasted[0]) == Matrix2D());
    double p0 = 0, q0 = 0, p1 = 0, q1 = 0;
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(document_.copyItems(pasted), p0, q0, p1, q1));
    EXPECT_NEAR(p0, x0 + 15.0, 0.01);
    EXPECT_NEAR(q0, y0, 0.01);
}

TEST_F(TransformOffsetTest, ungroupCarriesAGroupsOffsetIntoItsItems) {
    document_.setObjectTransform(group_, {{"tx", 10.0f}});
    document_.zeroTransforms({group_}, Part::Move);
    EXPECT_FALSE(document_.transformOffset(group_) == Matrix2D());
    const std::vector<NodeRef> released = document_.ungroup(group_);
    ASSERT_EQ(released.size(), 1u);
    EXPECT_NEAR(document_.node(document_.ownTransformOf(released.front())).transformOffset().e, 10.0, 1e-4);
}

TEST(TransformPartNames, readTheFourParts) {
    EXPECT_EQ(curvy::SketchDocument::transformPartFromName("all"), Part::All);
    EXPECT_EQ(curvy::SketchDocument::transformPartFromName("move"), Part::Move);
    EXPECT_EQ(curvy::SketchDocument::transformPartFromName("rotate"), Part::Rotate);
    EXPECT_EQ(curvy::SketchDocument::transformPartFromName("scale"), Part::Scale);
    EXPECT_FALSE(curvy::SketchDocument::transformPartFromName("skew").has_value());
}
