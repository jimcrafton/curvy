#include "curvy/document/objectnode.h"
#include "curvy/document/itemtransformsession.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"
#include "curvy/document/textpath.h"

#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>
#include <newui/undostack.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

namespace {

    using curvy::MeasuredCurve;
    using curvy::NodeRef;
    using curvy::SketchDocument;
    using curvy::TextPlace;
    using jitnodes::Matrix2D;

    constexpr double kPi = 3.14159265358979323846;

    // A straight line from (100, 200) to (500, 200), and a circle about (300, 600) of radius 100.
    class TextPathTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Paths", 1000.0f, 1000.0f);
            layer_ = document_.addLayer("L");
            look_.hasFill = false;
            look_.hasStroke = true;
            const NodeRef stroke = document_.addPath(layer_, {{100.0f, 200.0f}, {500.0f, 200.0f}}, false, false, look_, "line");
            line_ = document_.itemOf(stroke);
            linePoints_ = document_.pathNodeOf(stroke);
            circle_ = document_.itemOf(document_.addShape(layer_, "circle", {{"cx", 300.0f}, {"cy", 600.0f}, {"radius", 100.0f}}, look_, "ring"));
        }

        NodeRef on(const NodeRef& curve, float offset = 0.0f, const std::string& text = "HHH", bool below = false, bool reverse = false) {
            SketchDocument::PathLook fill;
            fill.hasFill = true;
            return document_.addText(layer_, text, 0.0f, 0.0f, std::string(), 40.0f, fill, std::string(), std::nullopt,
                                     SketchDocument::TextOnPath{curve, offset, below, reverse});
        }
        jitnodes::Node& inner(const NodeRef& text) { return document_.node(document_.textNodeOf(text)); }

        // The boxes of the letters as they are drawn, in order; read from the artwork, so nothing but an ordinary cook updates them.
        std::vector<BLBox> letters(const NodeRef& text) {
            const jitnodes::GeometryHandle art = document_.artwork();
            const NodeRef glyphs = document_.outlineNodeOf(document_.textNodeOf(text));
            const std::string key = document_.node(glyphs).uidText() + "#g";
            std::vector<BLBox> boxes;
            std::string last;
            for (std::uint32_t p = 0; p < art->primitiveCount(); ++p) {
                const std::string shape = art->shapeKey(p);
                if (shape.find("/" + key) == std::string::npos) {
                    continue;
                }
                if (shape != last) {
                    boxes.push_back(BLBox(HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL));
                    last = shape;
                }
                const jitnodes::Primitive& prim = art->primitives()[p];
                for (std::uint32_t i = prim.start; i < prim.start + prim.count; ++i) {
                    BLBox& box = boxes.back();
                    box.x0 = std::min(box.x0, double(art->x()[i]));
                    box.y0 = std::min(box.y0, double(art->y()[i]));
                    box.x1 = std::max(box.x1, double(art->x()[i]));
                    box.y1 = std::max(box.y1, double(art->y()[i]));
                }
            }
            return boxes;
        }
        static BLPoint middle(const BLBox& box) { return BLPoint((box.x0 + box.x1) * 0.5, (box.y0 + box.y1) * 0.5); }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_, line_, linePoints_, circle_;
        SketchDocument::PathLook look_;
    };

    TEST(MeasuredCurveTest, placesAreByLengthAndGoOnPastTheEnds) {
        jitnodes::Geometry geometry;
        geometry.resizePoints(3);
        const float x[] = {0.0f, 30.0f, 30.0f}, y[] = {0.0f, 0.0f, 40.0f};
        std::copy(x, x + 3, geometry.x());
        std::copy(y, y + 3, geometry.y());
        geometry.addPrimitive({0, 3, false, jitnodes::PrimKind::polyline});
        const std::optional<MeasuredCurve> curve = MeasuredCurve::of(geometry, Matrix2D::scaling(2.0));
        ASSERT_TRUE(curve.has_value());
        EXPECT_NEAR(curve->length(), 140.0, 1e-9);
        EXPECT_NEAR(curve->at(30.0).at.x, 30.0, 1e-9);
        EXPECT_NEAR(curve->at(100.0).at.y, 40.0, 1e-9);
        EXPECT_NEAR(curve->at(100.0).along.y, 1.0, 1e-9);
        EXPECT_NEAR(curve->at(-10.0).at.x, -10.0, 1e-9);
        EXPECT_NEAR(curve->at(150.0).at.y, 90.0, 1e-9);
        EXPECT_NEAR(curve->nearest(BLPoint(20.0, -7.0)), 20.0, 1e-9);
        EXPECT_NEAR(curve->nearest(BLPoint(-20.0, 3.0)), -20.0, 1e-9);
        EXPECT_NEAR(curve->nearest(BLPoint(-20.0, 3.0), true), 0.0, 1e-9);
        const MeasuredCurve back = curve->reversed();
        EXPECT_NEAR(back.at(0.0).at.y, 80.0, 1e-9);
        EXPECT_NEAR(back.at(10.0).along.y, -1.0, 1e-9);
        EXPECT_FALSE(MeasuredCurve::of(geometry, Matrix2D::scaling(0.0)).has_value());
    }

    TEST_F(TextPathTest, aLineIsLikePointText) {
        const NodeRef path = on(line_, 25.0f);
        SketchDocument::PathLook fill;
        fill.hasFill = true;
        const NodeRef plain = document_.addText(layer_, "HHH", 200.0f, 200.0f, std::string(), 40.0f, fill);
        const auto a = letters(path), b = letters(plain);
        ASSERT_EQ(a.size(), 3u);
        ASSERT_EQ(b.size(), 3u);
        for (std::size_t i = 0; i < 3; ++i) {
            EXPECT_NEAR(a[i].x0, b[i].x0, 1e-2);
            EXPECT_NEAR(a[i].y1, b[i].y1, 1e-2);
        }
        EXPECT_EQ(document_.textCurveOf(path), line_);
        EXPECT_EQ(document_.textsOn(line_), std::vector<NodeRef>{path});
        EXPECT_FALSE(document_.textCurveOf(plain).valid());
    }

    TEST_F(TextPathTest, lettersStandOnACircleAboveOrHangBelow) {
        for (const bool below : {false, true}) {
            const NodeRef text = on(circle_, 0.0f, "HHHHHHHH", below);
            const std::optional<MeasuredCurve> curve = document_.curveOf(circle_);
            ASSERT_TRUE(curve.has_value());
            EXPECT_NEAR(curve->length(), 2.0 * kPi * 100.0, 1.5);
            const double outward = (curve->at(0.0).at.x - 300.0) * curve->at(0.0).along.y - (curve->at(0.0).at.y - 600.0) * curve->at(0.0).along.x;
            const auto boxes = letters(text);
            ASSERT_EQ(boxes.size(), 8u);
            for (const BLBox& box : boxes) {
                const double away = std::hypot(middle(box).x - 300.0, middle(box).y - 600.0);
                EXPECT_EQ(away > 100.0, (outward > 0.0) != below) << away;
                EXPECT_NEAR(std::fabs(away - 100.0), below ? 30.0 : 14.0, 9.0);
            }
        }
    }

    TEST_F(TextPathTest, reverseReadsFromTheOtherEnd) {
        const auto boxes = letters(on(line_, 0.0f, "HHH", false, true));
        ASSERT_EQ(boxes.size(), 3u);
        EXPECT_NEAR(boxes[0].x1, 500.0, 6.0);
        EXPECT_LT(boxes[2].x0, boxes[0].x0);
        EXPECT_GT(boxes[0].y1, 210.0) << "it stands on the line the other way up";
    }

    TEST_F(TextPathTest, alignmentIsAboutTheStartAndPastTheEndItGoesOnStraight) {
        const NodeRef text = on(line_, 100.0f);
        EXPECT_GT(letters(text)[0].x0, 499.0);
        EXPECT_NEAR(letters(text)[2].y1, 200.0, 0.1);
        document_.setTextFloats({text}, {{"align", 2.0f}}, "Align");
        EXPECT_LT(letters(text)[2].x1, 501.0);
        document_.setTextFloats({text}, {{"align", 1.0f}}, "Align");
        const auto boxes = letters(text);
        EXPECT_NEAR(middle(boxes[1]).x, 500.0, 1.0);
    }

    TEST_F(TextPathTest, handKerningRunsAlongTheCurveAndANodeBetweenCanAddMore) {
        const NodeRef text = on(circle_);
        const auto before = letters(text);
        document_.setTextKerning(text, {{1, 500.0}});   // 20 points
        const auto kerned = letters(text);
        EXPECT_NEAR(middle(kerned[0]).x, middle(before[0]).x, 1e-2);
        const auto radius = [](const BLBox& box) { return std::hypot(middle(box).x - 300.0, middle(box).y - 600.0); };
        for (const std::size_t i : {std::size_t(1), std::size_t(2)}) {
            EXPECT_NEAR(std::hypot(middle(kerned[i]).x - middle(before[i]).x, middle(kerned[i]).y - middle(before[i]).y), 20.0, 5.0);
            EXPECT_NEAR(radius(kerned[i]), radius(before[i]), 4.0);
        }
    }

    TEST_F(TextPathTest, itFollowsEditsMovesAndAnimation) {
        const NodeRef text = on(line_);
        const double x = letters(text)[0].x0;
        document_.setPathPoints(linePoints_, {{100.0f, 300.0f}, {500.0f, 300.0f}});
        EXPECT_NEAR(letters(text)[0].y1, 300.0, 0.1) << "an edit of the points";
        document_.transformItems({line_}, Matrix2D::translation(50.0, 0.0), "Move", curvy::TransformMode::Local);
        EXPECT_NEAR(letters(text)[0].x0, x + 50.0, 0.1) << "a move of its own transform";
        document_.setObjectTransform(line_, {{"ty", 40.0f}});
        EXPECT_NEAR(letters(text)[0].y1, 340.0, 0.1) << "and of its object's";
        document_.node(line_).setKeyframes("ty", {{0.0, 0.0f, jitnodes::KeyInterp::linear}, {2.0, 100.0f, jitnodes::KeyInterp::linear}});
        document_.setTime(0.0);
        EXPECT_NEAR(letters(text)[0].y1, 300.0, 0.1);
        document_.setTime(1.0);
        EXPECT_NEAR(letters(text)[0].y1, 350.0, 0.1);
        document_.setTime(2.0);
        EXPECT_NEAR(letters(text)[0].y1, 400.0, 0.1);
    }

    TEST_F(TextPathTest, itsOwnPlaceAndItsGroupsDoNotTakeItOffTheCurve) {
        const NodeRef text = on(circle_);
        const auto before = letters(text);
        const auto same = [&](const NodeRef& now) {
            const auto boxes = letters(now);
            ASSERT_EQ(boxes.size(), before.size());
            for (std::size_t i = 0; i < boxes.size(); ++i) {
                EXPECT_NEAR(middle(boxes[i]).x, middle(before[i]).x, 0.1);
                EXPECT_NEAR(middle(boxes[i]).y, middle(before[i]).y, 0.1);
            }
        };
        document_.setObjectTransform(text, {{"tx", 70.0f}, {"rot", 30.0f}});
        same(text);
        const NodeRef group = document_.groupItems({text});
        document_.setObjectTransform(group, {{"tx", -20.0f}, {"rot", 45.0f}});
        const NodeRef grouped = document_.texts().front();
        EXPECT_EQ(document_.textCurveOf(grouped), circle_);
        same(grouped);
        document_.ungroup(group);
        const NodeRef released = document_.texts().front();
        EXPECT_EQ(document_.textCurveOf(released), circle_);
        same(released);
    }

    TEST_F(TextPathTest, theCurveMayBeGroupedRenamedAndUngrouped) {
        const NodeRef text = on(circle_);
        const auto before = letters(text);
        const NodeRef group = document_.groupItems({circle_, line_});
        EXPECT_NEAR(middle(letters(text)[0]).x, middle(before[0]).x, 0.1);
        NodeRef curve = document_.textCurveOf(text);
        ASSERT_TRUE(curve.valid());
        EXPECT_EQ(document_.parentOfScope(curve.scope), group);
        document_.renameObject(curve, "Hoop");
        EXPECT_EQ(document_.textCurveOf(text), curve);
        document_.setObjectTransform(group, {{"tx", 25.0f}});
        EXPECT_NEAR(middle(letters(text)[0]).x, middle(before[0]).x + 25.0, 0.1);
        document_.ungroup(group);
        curve = document_.textCurveOf(text);
        ASSERT_TRUE(curve.valid());
        EXPECT_EQ(document_.itemLabel(curve), "Hoop");
        EXPECT_NEAR(middle(letters(text)[0]).x, middle(before[0]).x + 25.0, 0.1);
    }

    TEST_F(TextPathTest, deletingTheCurveDetachesTheTextWhereItStarted) {
        const NodeRef text = on(circle_, 30.0f);
        const auto before = letters(text);
        const std::optional<BLPoint> start = document_.pathTextStart(text);
        ASSERT_TRUE(start.has_value());
        document_.removeItems({circle_});
        EXPECT_FALSE(document_.isPathText(text));
        const auto [x, y] = document_.textToDocument(text).apply(0.0, 0.0);
        EXPECT_NEAR(x, start->x, 0.05);
        EXPECT_NEAR(y, start->y, 0.05);
        EXPECT_NEAR(letters(text)[0].y1, start->y, 0.1) << "straight";
        document_.undoStack().undo();
        EXPECT_TRUE(document_.isPathText(text));
        EXPECT_NEAR(middle(letters(text)[1]).x, middle(before[1]).x, 0.05);

        document_.removeItems({layer_});   // both go: nothing to detach
        document_.undoStack().undo();
        EXPECT_TRUE(document_.isPathText(text));
    }

    TEST_F(TextPathTest, movingTheCurveToAnotherLayerKeepsTheLink) {
        const NodeRef text = on(circle_);
        const auto before = letters(text);
        const NodeRef other = document_.addLayer("Other");
        document_.setObjectTransform(other, {{"tx", 200.0f}, {"sx", 2.0f}, {"sy", 2.0f}});
        document_.moveItemsInto({circle_}, other);
        ASSERT_TRUE(document_.textCurveOf(text).valid());
        EXPECT_EQ(document_.parentOfScope(document_.textCurveOf(text).scope), other);
        EXPECT_NEAR(middle(letters(text)[1]).x, middle(before[1]).x, 0.1);
        EXPECT_NEAR(middle(letters(text)[1]).y, middle(before[1]).y, 0.1);
    }

    TEST_F(TextPathTest, aCopyOfBothFollowsTheCopy) {
        const NodeRef text = on(circle_);
        const std::string copied = document_.copyItems({circle_, text});
        document_.pasteItems(copied, layer_, 0.0f, 0.0f);
        const std::vector<NodeRef> texts = document_.texts();
        ASSERT_EQ(texts.size(), 2u);
        const NodeRef second = texts[0] == text ? texts[1] : texts[0];
        EXPECT_TRUE(document_.textCurveOf(second).valid());
        EXPECT_NE(document_.textCurveOf(second), circle_);
        document_.pasteItems(document_.copyItems({text}), layer_, 0.0f, 0.0f);
        EXPECT_EQ(document_.textsOn(circle_).size(), 2u) << "alone, it follows the same curve";
    }

    TEST_F(TextPathTest, movesPassOverItAndSayWhy) {
        const NodeRef text = on(line_);
        const double x = letters(text)[0].x0;
        curvy::ItemTransformSession session(document_);
        EXPECT_FALSE(session.begin({text}, curvy::TransformMode::Local));
        EXPECT_NE(session.message().find("follows"), std::string::npos) << session.message();
        document_.transformItems({line_, text}, Matrix2D::translation(30.0, 0.0), "Move", curvy::TransformMode::Local);
        EXPECT_NEAR(letters(text)[0].x0, x + 30.0, 0.1) << "once, with the curve";
    }

    TEST_F(TextPathTest, toPathAndDetachKeepTheSize) {
        SketchDocument::PathLook fill;
        fill.hasFill = true;
        const NodeRef text = document_.addText(layer_, "HHH", 50.0f, 50.0f, std::string(), 20.0f, fill);
        document_.transformItems({text}, Matrix2D::scaling(2.0), "Scale", curvy::TransformMode::Local);
        const BLBox big = letters(text)[0];
        const std::size_t steps = document_.undoStack().depth();
        document_.putTextOnPath(text, {line_, 50.0f});
        EXPECT_EQ(document_.undoStack().depth(), steps + 1);
        const BLBox onLine = letters(text)[0];
        EXPECT_NEAR(onLine.y1 - onLine.y0, big.y1 - big.y0, 0.05);
        EXPECT_NEAR(onLine.x0, 300.0 + (big.x0 - 100.0), 0.1);
        EXPECT_EQ(document_.detachTexts({text}), 1u);
        EXPECT_NEAR(letters(text)[0].x0, onLine.x0, 0.05);
        EXPECT_EQ(document_.detachTexts({text}), 0u);
        EXPECT_THROW(document_.putTextOnPath(text, {text}), std::runtime_error);
        EXPECT_THROW(document_.putTextOnPath(text, {layer_}), std::runtime_error);
    }

    TEST_F(TextPathTest, placesGoToTheCurveAndBack) {
        const NodeRef text = on(circle_, 20.0f, "Round", true);
        const TextPlace place = document_.textPlace(text);
        ASSERT_TRUE(place.bend.has_value());
        for (const BLPoint& at : {BLPoint(0.0, 0.0), BLPoint(60.0, -12.0), BLPoint(90.0, 5.0)}) {
            const BLPoint back = place.back(place.apply(at.x, at.y));
            EXPECT_NEAR(back.x, at.x, 0.05);
            EXPECT_NEAR(back.y, at.y, 0.05);
        }
        const auto boxes = letters(text);
        EXPECT_EQ(document_.textAt(middle(boxes[2]), 1.0), text);
        EXPECT_FALSE(document_.textAt(BLPoint(300.0, 600.0), 1.0).valid());
        const curvy::TextCarets carets(curvy::textLayoutOf(inner(text)));
        const BLPoint found = place.back(middle(boxes[3]));
        ASSERT_NE(carets.letterAt(found), nullptr);
        EXPECT_EQ(carets.letterAt(found)->first, 3u);
    }

    TEST_F(TextPathTest, theStartSlidesAndANewTextReadsFromLeftToRight) {
        const NodeRef text = on(line_);
        document_.slidePathTextLive(text, BLPoint(300.0, 260.0));
        EXPECT_NEAR(inner(text).getFloat("pathOffset"), 50.0f, 1e-3);
        EXPECT_NEAR(document_.pathTextStart(text)->x, 300.0, 1e-3);
        document_.slidePathTextLive(text, BLPoint(900.0, 200.0));
        EXPECT_NEAR(inner(text).getFloat("pathOffset"), 100.0f, 1e-3);

        const NodeRef back = document_.itemOf(document_.addPath(layer_, {{500.0f, 400.0f}, {100.0f, 400.0f}}, false, false, look_));
        const SketchDocument::TextOnPath made = document_.textOnPathAt(back, BLPoint(200.0, 398.0));
        EXPECT_TRUE(made.reverse);
        EXPECT_NEAR(made.offset, 25.0f, 1e-3);
    }

    TEST_F(TextPathTest, itIsSavedAndLoadedAndALostCurveLeavesPointText) {
        const NodeRef text = on(circle_, 40.0f);
        const auto before = letters(text);
        const std::string file = curvytest::tempFile("curvy_test_textpath.curvy").u8string();
        ASSERT_TRUE(document_.save(file));
        auto& loaded = *owner_.make<SketchDocument>();
        ASSERT_TRUE(loaded.load(file)) << loaded.lastError();
        std::filesystem::remove(std::filesystem::u8path(file));
        const jitnodes::GeometryHandle a = document_.artwork(), b = loaded.artwork();
        ASSERT_EQ(a->pointCount(), b->pointCount());
        for (std::size_t i = 0; i < a->pointCount(); ++i) {
            ASSERT_NEAR(a->x()[i], b->x()[i], 1e-3);
        }
        document_.setGraphString(document_.textNodeOf(text), "path", "../../nothing");
        EXPECT_NEAR(letters(text)[0].y1, 0.0, 0.1) << "at its own x and y";
        EXPECT_EQ(document_.detachTexts({text}), 1u);
    }

}
