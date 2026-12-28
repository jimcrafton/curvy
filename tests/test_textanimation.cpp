// Reveal, the cursor, text animators and their presets (docs/text-plan.md, TX-17).
#include "curvy/document/artworkpainter.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textanimator.h"
#include "curvy/document/textnode.h"
#include "curvy/document/timelinerows.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/textsection.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::RangeShape;
using curvy::SketchDocument;
namespace textattribs = curvy::textattribs;

namespace {

    constexpr double kFrame = 1.0 / 24.0;

    class TextAnimationTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Text", 600.0f, 400.0f);
            layer_ = document_.addLayer("A");
            look_.hasFill = true;
            look_.fill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
            look_.hasStroke = false;
        }

        NodeRef add(const std::string& text) { return document_.addText(layer_, text, 50.0f, 150.0f, "", 40.0f, look_); }

        void set(const NodeRef& node, const std::map<std::string, float>& values) { document_.setGraphFloats(node, values, "Edit"); }
        void reveal(const NodeRef& text, float by, float amount) { set(document_.textNodeOf(text), {{"revealBy", by}, {"reveal", amount}}); }
        NodeRef animator(const NodeRef& text, const std::map<std::string, float>& values) {
            const NodeRef made = document_.animateTexts({text}, "").front();
            set(made, values);
            return made;
        }

        // The points that reach the Glyphs node, and the shapes it makes.
        jitnodes::GeometryHandle points(const NodeRef& text) {
            const NodeRef glyphs = document_.outlineNodeOf(document_.textNodeOf(text));
            return document_.cook(NodeRef(glyphs.scope, document_.networkOf(glyphs.scope).inputOf(glyphs.id, 0)));
        }
        jitnodes::GeometryHandle outlines(const NodeRef& text) { return document_.cook(document_.outlineNodeOf(document_.textNodeOf(text))); }
        static std::vector<float> column(const jitnodes::Geometry& geometry, const char* name) {
            std::vector<float> values;
            const jitnodes::AttribArray* found = geometry.findAttrib(jitnodes::AttribClass::point, name);
            for (std::size_t i = 0; found != nullptr && i < geometry.pointCount(); ++i) {
                values.push_back(found->at(i));
            }
            return values;
        }
        std::vector<float> column(const NodeRef& text, const char* name) { return column(*points(text), name); }
        void expectColumn(const NodeRef& text, const char* name, const std::vector<float>& expected) {
            const std::vector<float> values = column(text, name);
            ASSERT_EQ(values.size(), expected.size()) << name;
            for (std::size_t i = 0; i < values.size(); ++i) {
                EXPECT_NEAR(values[i], expected[i], 2e-3f) << name << " of glyph " << i;
            }
        }
        // The box of the shape with this key ending; empty when there is none.
        static BLBox boxOf(const jitnodes::Geometry& geometry, const std::string& ending) {
            BLBox box(1e9, 1e9, -1e9, -1e9);
            for (const jitnodes::ShapeRange& shape : geometry.shapes()) {
                if (shape.key.size() < ending.size() || shape.key.compare(shape.key.size() - ending.size(), ending.size(), ending) != 0) {
                    continue;
                }
                for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                    const jitnodes::Primitive& prim = geometry.primitives()[p];
                    for (std::uint32_t i = prim.start; i < prim.start + prim.count; ++i) {
                        box.x0 = std::min(box.x0, double(geometry.x()[i]));
                        box.y0 = std::min(box.y0, double(geometry.y()[i]));
                        box.x1 = std::max(box.x1, double(geometry.x()[i]));
                        box.y1 = std::max(box.y1, double(geometry.y()[i]));
                    }
                }
            }
            return box;
        }
        static bool has(const BLBox& box) { return box.x1 > box.x0; }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        SketchDocument::PathLook look_;
        NodeRef layer_;
    };

    class TextAnimationWorkspaceTest : public curvytest::WorkspaceTest {};

}

// ---- The range ----

TEST(TextRange, eachShapeHasItsAmountsAtTheStartMiddleAndEnd) {
    const std::map<RangeShape, std::vector<double>> expected = {
        {RangeShape::Square, {1.0, 1.0, 1.0}},   {RangeShape::RampUp, {0.0, 0.5, 1.0}}, {RangeShape::RampDown, {1.0, 0.5, 0.0}},
        {RangeShape::Triangle, {0.0, 1.0, 0.0}}, {RangeShape::Round, {0.0, 1.0, 0.0}},  {RangeShape::Smooth, {0.0, 1.0, 0.0}}};
    for (const auto& [shape, amounts] : expected) {
        const double at[] = {0.0, 50.0, 100.0};
        for (int i = 0; i < 3; ++i) {
            EXPECT_NEAR(curvy::rangeAmount(shape, 0.0, 100.0, at[i], at[i]), amounts[std::size_t(i)], 1e-9) << int(shape) << " at " << at[i];
            EXPECT_NEAR(curvy::rangeAmount(shape, 100.0, 0.0, at[i], at[i]), amounts[std::size_t(i)], 1e-9) << "with its ends swapped";
        }
    }
    EXPECT_NEAR(curvy::rangeAmount(RangeShape::Triangle, 0.0, 100.0, 25.0, 25.0), 0.5, 1e-9);
    EXPECT_NEAR(curvy::rangeAmount(RangeShape::Round, 0.0, 100.0, 25.0, 25.0), std::sqrt(0.75), 1e-9);
    EXPECT_NEAR(curvy::rangeAmount(RangeShape::Smooth, 0.0, 100.0, 25.0, 25.0), 0.5, 1e-9);
    EXPECT_NEAR(curvy::rangeAmount(RangeShape::Square, 0.25, 1.0, 0.0, 1.0), 0.75, 1e-9) << "the share of the unit in the range";
    for (const RangeShape shape : {RangeShape::Square, RangeShape::Triangle, RangeShape::Round, RangeShape::Smooth}) {
        EXPECT_EQ(curvy::rangeAmount(shape, 10.0, 20.0, 5.0, 5.0), 0.0);
        EXPECT_EQ(curvy::rangeAmount(shape, 10.0, 20.0, 25.0, 25.0), 0.0);
    }
    EXPECT_EQ(curvy::rangeAmount(RangeShape::RampUp, 10.0, 20.0, 25.0, 25.0), 1.0);
    EXPECT_EQ(curvy::rangeAmount(RangeShape::RampDown, 10.0, 20.0, 5.0, 5.0), 1.0);
}

TEST(TextRange, easingBendsWhatIsBetweenAndKeepsTheEnds) {
    EXPECT_EQ(curvy::easedAmount(0.3, 0.0, 0.0), 0.3);
    for (const double high : {-100.0, 0.0, 100.0}) {
        for (const double low : {-100.0, 0.0, 100.0}) {
            EXPECT_EQ(curvy::easedAmount(0.0, high, low), 0.0);
            EXPECT_EQ(curvy::easedAmount(1.0, high, low), 1.0);
        }
    }
    EXPECT_GT(curvy::easedAmount(0.9, 100.0, 0.0), 0.95);
    EXPECT_LT(curvy::easedAmount(0.1, 0.0, 100.0), 0.05);
    EXPECT_LT(curvy::easedAmount(0.9, -100.0, 0.0), 0.85);
    EXPECT_GT(curvy::easedAmount(0.1, 0.0, -100.0), 0.15);
    EXPECT_NEAR(curvy::easedAmount(0.5, 100.0, 100.0), 0.5, 1e-4);
}

// ---- Reveal and the cursor ----

TEST_F(TextAnimationTest, revealShowsCharactersWordsAndLinesAndKeepsThePlaces) {
    const NodeRef text = add("ab cd\nef");
    const std::vector<float> places = column(text, "x");
    const auto whole = outlines(text);
    ASSERT_EQ(places.size(), 7u);
    reveal(text, curvy::kRevealCharacters, 2.0f);
    expectColumn(text, textattribs::opacity, {1, 1, 0, 0, 0, 0, 0});
    reveal(text, curvy::kRevealCharacters, 3.5f);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 0.5f, 0, 0, 0});
    EXPECT_EQ(column(text, "x"), places) << "nothing moves";
    EXPECT_EQ(outlines(text)->pointCount(), whole->pointCount());
    reveal(text, curvy::kRevealWords, 1.0f);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 0, 0, 0, 0});
    reveal(text, curvy::kRevealWords, 1.5f);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 0.5f, 0.5f, 0, 0});
    reveal(text, curvy::kRevealLines, 1.0f);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 1, 1, 0, 0});
    reveal(text, curvy::kRevealLines, 1.5f);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 1, 1, 0.5f, 0.5f});
    reveal(text, curvy::kRevealAll, 0.0f);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 1, 1, 1, 1});
    const jitnodes::Node& node = document_.node(document_.textNodeOf(text));
    EXPECT_EQ(curvy::revealCount(node, curvy::kRevealCharacters), 7u);
    EXPECT_EQ(curvy::revealCount(node, curvy::kRevealWords), 3u);
    EXPECT_EQ(curvy::revealCount(node, curvy::kRevealLines), 2u);
}

TEST_F(TextAnimationTest, aHiddenLetterIsNotFilled) {
    const NodeRef text = add("HH");
    reveal(text, curvy::kRevealCharacters, 1.0f);
    const auto filled = document_.cook(curvy::shapeChainOf(document_, text).back());
    const jitnodes::AttribArray* alpha = filled->findAttrib(jitnodes::AttribClass::primitive, "fill.a");
    EXPECT_FLOAT_EQ(alpha->at(filled->shapes()[0].first), 1.0f);
    EXPECT_FLOAT_EQ(alpha->at(filled->shapes()[1].first), 0.0f);
}

TEST_F(TextAnimationTest, theCursorStandsAfterTheLastLetterThatShows) {
    const NodeRef text = add("HHH");
    const NodeRef inner = document_.textNodeOf(text);
    const std::vector<float> places = column(text, "x");
    EXPECT_FALSE(has(boxOf(*outlines(text), "#cursor")));
    set(inner, {{"cursor", 1.0f}, {"cursorBlink", 0.0f}});
    EXPECT_GT(boxOf(*outlines(text), "#cursor").x0, places[2]) << "a text that shows whole has it at its end";
    for (const float amount : {1.0f, 2.0f}) {
        reveal(text, curvy::kRevealCharacters, amount);
        const BLBox bar = boxOf(*outlines(text), "#cursor");
        EXPECT_NEAR(bar.x0, places[std::size_t(amount)], 0.01) << amount;
        EXPECT_NEAR(bar.x1 - bar.x0, 40.0 * 0.06, 0.01);
        EXPECT_LT(bar.y0, 150.0 - 20.0);
        EXPECT_GT(bar.y1, 150.0);
    }
    reveal(text, curvy::kRevealCharacters, 0.0f);
    EXPECT_NEAR(boxOf(*outlines(text), "#cursor").x1, places[0], 0.01) << "before the first when none does";
}

TEST_F(TextAnimationTest, theCursorBlinksByFrames) {
    const NodeRef text = add("HH");
    const NodeRef inner = document_.textNodeOf(text);
    const auto shows = [&](int frame) {
        document_.setTime(frame * kFrame);
        return has(boxOf(*outlines(text), "#cursor"));
    };
    EXPECT_FALSE(shows(0));
    set(inner, {{"cursor", 1.0f}, {"cursorBlink", 3.0f}});
    for (int frame = 0; frame < 12; ++frame) {
        EXPECT_EQ(shows(frame), frame % 6 < 3) << frame;
    }
    document_.undoStack().undo();
    EXPECT_FALSE(shows(1));
    document_.undoStack().redo();
    EXPECT_TRUE(shows(2));
    EXPECT_FALSE(shows(3)) << "and it blinks on after a redo";
}

// ---- The animator ----

TEST_F(TextAnimationTest, eachPropertyIsAppliedToTheGlyphsInRangeOnly) {
    const NodeRef text = add("abcd");
    const std::vector<float> x = column(text, "x"), y = column(text, "y");
    animator(text, {{"start", 25.0f}, {"end", 75.0f}, {"x", 5.0f}, {"y", -8.0f}, {"rotate", 30.0f}, {"scale", 2.0f}, {"opacity", 0.25f},
                    {"baseline", 3.0f}, {"tracking", 100.0f}});
    expectColumn(text, "x", {x[0], x[1] + 5, x[2] + 5, x[3]});
    expectColumn(text, "y", {y[0], y[1] - 8, y[2] - 8, y[3]});
    expectColumn(text, textattribs::rotate, {0, 30, 30, 0});
    expectColumn(text, textattribs::scale, {1, 2, 2, 1});
    expectColumn(text, textattribs::opacity, {1, 0.25f, 0.25f, 1});
    expectColumn(text, textattribs::shift, {0, 3, 3, 0});
    expectColumn(text, textattribs::kern, {0, 100, 100, 0});
    EXPECT_FALSE(points(text)->hasPointAttrib(textattribs::tint)) << "no colour was asked for";
}

TEST_F(TextAnimationTest, theFillColourIsTheAnimatorsWhereItReaches) {
    const NodeRef text = add("HHH");
    animator(text, {{"units", 1.0f}, {"start", 1.0f}, {"end", 2.5f}, {"colour", 1.0f}, {"b", 1.0f}});
    const auto filled = document_.cook(curvy::shapeChainOf(document_, text).back());
    const auto colourOf = [&](std::size_t shape, const char* name) {
        return filled->findAttrib(jitnodes::AttribClass::primitive, name)->at(filled->shapes()[shape].first);
    };
    EXPECT_FLOAT_EQ(colourOf(0, "fill.r"), 1.0f);
    EXPECT_FLOAT_EQ(colourOf(0, "fill.b"), 0.0f);
    EXPECT_FLOAT_EQ(colourOf(1, "fill.r"), 0.0f);
    EXPECT_FLOAT_EQ(colourOf(1, "fill.b"), 1.0f);
    EXPECT_FLOAT_EQ(colourOf(2, "fill.r"), 0.5f);
    EXPECT_FLOAT_EQ(colourOf(2, "fill.b"), 0.5f);
}

TEST_F(TextAnimationTest, itCountsByWordsLinesAndLettersInPercentOrByNumber) {
    const NodeRef text = add("ab cd\nef");
    const NodeRef node = animator(text, {{"rotate", 10.0f}, {"units", 1.0f}, {"start", 1.0f}, {"end", 2.0f}});
    expectColumn(text, textattribs::rotate, {0, 10, 0, 0, 0, 0, 0});
    set(node, {{"by", 2.0f}});
    expectColumn(text, textattribs::rotate, {0, 0, 0, 10, 10, 0, 0});
    set(node, {{"by", 3.0f}});
    expectColumn(text, textattribs::rotate, {0, 0, 0, 0, 0, 10, 10});
    set(node, {{"by", 1.0f}, {"start", 2.0f}, {"end", 3.0f}});
    expectColumn(text, textattribs::rotate, {0, 0, 0, 10, 0, 0, 0});
    set(node, {{"units", 0.0f}, {"start", 0.0f}, {"end", 50.0f}});
    expectColumn(text, textattribs::rotate, {10, 10, 0, 10, 0, 0, 0});
}

TEST_F(TextAnimationTest, theOffsetMovesTheRange) {
    const NodeRef text = add("abcd");
    const NodeRef node = animator(text, {{"rotate", 10.0f}, {"end", 25.0f}});
    expectColumn(text, textattribs::rotate, {10, 0, 0, 0});
    set(node, {{"offset", 50.0f}});
    expectColumn(text, textattribs::rotate, {0, 0, 10, 0});
    set(node, {{"offset", 62.5f}});
    expectColumn(text, textattribs::rotate, {0, 0, 5, 5});
    set(node, {{"offset", 100.0f}});
    expectColumn(text, textattribs::rotate, {0, 0, 0, 0});
}

TEST_F(TextAnimationTest, aRandomOrderIsTheSameForTheSameSeed) {
    const NodeRef first = add("abcdefghijklmnop"), second = add("abcdefghijklmnop");
    const std::map<std::string, float> values = {{"rotate", 10.0f}, {"end", 50.0f}, {"randomise", 1.0f}, {"seed", 7.0f}};
    animator(first, values);
    const NodeRef other = animator(second, values);
    const std::vector<float> order = column(first, textattribs::rotate);
    EXPECT_EQ(column(second, textattribs::rotate), order);
    EXPECT_EQ(std::count(order.begin(), order.end(), 10.0f), 8);
    EXPECT_NE(std::vector<float>(order.begin(), order.begin() + 8), std::vector<float>(8, 10.0f));
    set(other, {{"seed", 8.0f}});
    EXPECT_NE(column(second, textattribs::rotate), order);
}

TEST_F(TextAnimationTest, twoAnimatorsAddUp) {
    const NodeRef text = add("ab");
    const std::vector<float> y = column(text, "y");
    const NodeRef first = animator(text, {{"end", 50.0f}, {"y", 4.0f}, {"rotate", 10.0f}, {"opacity", 0.5f}, {"scale", 2.0f}});
    const NodeRef second = animator(text, {{"y", 3.0f}, {"rotate", 5.0f}, {"opacity", 0.5f}, {"scale", 3.0f}});
    EXPECT_EQ(document_.textAnimatorsOf(text), (std::vector<NodeRef>{first, second}));
    expectColumn(text, "y", {y[0] + 7, y[1] + 3});
    expectColumn(text, textattribs::rotate, {15, 5});
    expectColumn(text, textattribs::opacity, {0.25f, 0.5f});
    expectColumn(text, textattribs::scale, {6, 3});
}

TEST_F(TextAnimationTest, itAddsToWhatRevealLeaves) {
    const NodeRef text = add("ab");
    reveal(text, curvy::kRevealCharacters, 1.0f);
    animator(text, {{"opacity", 0.5f}});
    expectColumn(text, textattribs::opacity, {0.5f, 0});
}

TEST_F(TextAnimationTest, anAreaTextIsAnimatedToo) {
    const NodeRef text = document_.addText(layer_, "ab cd", 50.0f, 50.0f, "", 40.0f, look_, "", BLSize(60.0, 300.0));
    ASSERT_EQ(column(text, textattribs::line).back(), 1.0f) << "it wraps";
    animator(text, {{"by", 3.0f}, {"start", 50.0f}, {"rotate", 10.0f}});
    expectColumn(text, textattribs::rotate, {0, 0, 0, 10, 10});
}

TEST_F(TextAnimationTest, onAPathAPositionMovesAlongTheCurveAndAcrossIt) {
    const NodeRef curve = document_.addPath(layer_, {{100.0f, 200.0f}, {300.0f, 200.0f}, {300.0f, 400.0f}}, false, false, look_, "corner");
    const NodeRef text = add("H");
    document_.putTextOnPath(text, {document_.itemOf(curve), 25.0f});
    const auto before = points(text);
    const double middle = double(column(*before, textattribs::curveAt).front());
    EXPECT_NEAR(before->x()[0], 200.0, 0.1);
    EXPECT_NEAR(before->y()[0], 200.0, 0.1);
    const NodeRef node = animator(text, {{"x", 50.0f}});
    EXPECT_NEAR(points(text)->x()[0], 250.0, 0.1);
    EXPECT_NEAR(points(text)->y()[0], 200.0, 0.1);
    set(node, {{"x", 200.0f}});
    const auto around = points(text);
    EXPECT_NEAR(around->x()[0], 300.0, 0.1) << "round the corner";
    EXPECT_NEAR(around->y()[0], 200.0 + 100.0, 0.1);
    EXPECT_NEAR(column(*around, textattribs::turn).front(), 90.0, 0.1);
    EXPECT_NEAR(column(*around, textattribs::curveAt).front(), middle + 200.0, 0.1);
    set(node, {{"y", -10.0f}});
    EXPECT_NEAR(points(text)->x()[0], 310.0, 0.1) << "up is to the left of the way it runs";
    set(node, {{"x", 0.0f}});
    EXPECT_NEAR(points(text)->x()[0], 200.0, 0.1);
    EXPECT_NEAR(points(text)->y()[0], 190.0, 0.1);
}

TEST_F(TextAnimationTest, onAPathTrackingMovesTheLettersAlongTheCurve) {
    const NodeRef curve = document_.addPath(layer_, {{100.0f, 200.0f}, {500.0f, 200.0f}}, false, false, look_, "line");
    const NodeRef text = add("HHH");
    document_.putTextOnPath(text, {document_.itemOf(curve), 0.0f});
    const std::vector<float> x = column(text, "x");
    animator(text, {{"tracking", 250.0f}});
    expectColumn(text, "x", {x[0], x[1] + 10, x[2] + 20});
}

TEST_F(TextAnimationTest, keysOnTheRangeRunAcrossTheFrames) {
    const NodeRef text = add("abcd");
    const NodeRef node = animator(text, {{"rotate", 10.0f}});
    document_.setGraphKey(node, "start", 0.0f);
    document_.setTime(8 * kFrame);
    document_.setGraphKey(node, "start", 100.0f);
    const std::map<int, std::vector<float>> frames = {{0, {10, 10, 10, 10}}, {2, {0, 10, 10, 10}}, {5, {0, 0, 5, 10}}, {8, {0, 0, 0, 0}}, {2, {0, 10, 10, 10}}};
    for (const auto& [frame, expected] : frames) {
        document_.setTime(frame * kFrame);
        expectColumn(text, textattribs::rotate, expected);
    }
}

TEST_F(TextAnimationTest, aTextWithNothingAnimatedStaysOnePath) {
    const NodeRef text = add("HHH");
    animator(text, {});
    const auto drawn = outlines(text);
    EXPECT_FALSE(drawn->hasAttrib(jitnodes::AttribClass::primitive, textattribs::glyphOpacity));
    EXPECT_FALSE(drawn->hasAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTint));
}

// ---- Presets ----

TEST_F(TextAnimationTest, presetsMakeTheirNodesAsOneStep) {
    const std::map<std::string, std::pair<std::size_t, std::string>> expected = {
        {"fade", {1, "start"}}, {"wave", {1, "offset"}}, {"bounce", {3, "offset"}}, {"scramble", {1, "start"}}};
    for (const auto& [preset, plan] : expected) {
        const NodeRef text = add("Hello");
        const std::size_t steps = document_.undoStack().depth();
        const std::vector<NodeRef> made = document_.animateTexts({text}, preset, 0.0, 1.0);
        EXPECT_EQ(document_.undoStack().depth(), steps + 1) << preset;
        ASSERT_EQ(made.size(), plan.first) << preset;
        EXPECT_EQ(document_.textAnimatorsOf(text), made);
        for (const NodeRef& node : made) {
            const std::vector<jitnodes::Keyframe>& keys = document_.node(node).keyframes(plan.second);
            ASSERT_EQ(keys.size(), 2u) << preset;
            EXPECT_NEAR(keys[0].time, 0.0, 1e-9);
            EXPECT_NEAR(keys[1].time, 1.0, 1e-9);
        }
        document_.setTime(1.0);
        const std::vector<float> y = column(text, "y");
        EXPECT_NEAR(*std::min_element(y.begin(), y.end()), 150.0, 0.01) << preset << " ends with the text at rest";
        const std::vector<float> opacity = column(text, textattribs::opacity);
        EXPECT_EQ(*std::min_element(opacity.begin(), opacity.end()), 1.0f) << preset;
        document_.setTime(0.0);
        document_.undoStack().undo();
        EXPECT_TRUE(document_.textAnimatorsOf(text).empty());
    }
    EXPECT_THROW(document_.animateTexts({add("a")}, "explode"), std::runtime_error);
    EXPECT_THROW(document_.animateTexts({layer_}, "wave"), std::runtime_error);
}

TEST_F(TextAnimationTest, fadeAndBounceStartUnseen) {
    for (const char* preset : {"fade", "bounce"}) {
        const NodeRef text = add("Hello");
        document_.animateTexts({text}, preset, 0.0, 1.0);
        document_.setTime(0.0);
        const std::vector<float> opacity = column(text, textattribs::opacity);
        EXPECT_NEAR(*std::max_element(opacity.begin(), opacity.end()), 0.0f, 1e-6f) << preset;
        document_.setTime(0.5);
        const std::vector<float> half = column(text, textattribs::opacity);
        EXPECT_GT(half.front(), 0.9f) << preset;
        EXPECT_LT(half.back(), 0.1f) << preset;
    }
}

TEST_F(TextAnimationTest, theTypewriterKeysTheRevealWithACursor) {
    const NodeRef text = add("Hello");
    EXPECT_EQ(document_.animateTexts({text}, "typewriter", 0.0, 1.0), std::vector<NodeRef>{document_.textNodeOf(text)});
    EXPECT_TRUE(document_.textAnimatorsOf(text).empty());
    document_.setTime(0.0);
    expectColumn(text, textattribs::opacity, {0, 0, 0, 0, 0});
    EXPECT_TRUE(has(boxOf(*outlines(text), "#cursor")));
    document_.setTime(1.0);
    expectColumn(text, textattribs::opacity, {1, 1, 1, 1, 1});
}

TEST_F(TextAnimationTest, aPresetKeepsToThePlayedFramesUnlessToldOtherwise) {
    const NodeRef text = add("A rather long line of words, to be typed one by one");
    document_.setTime(12 * kFrame);
    document_.animateTexts({text}, "typewriter");
    const std::vector<jitnodes::Keyframe>& keys = document_.node(document_.textNodeOf(text)).keyframes("reveal");
    EXPECT_NEAR(keys.front().time, 12 * kFrame, 1e-9);
    EXPECT_NEAR(keys.back().time, document_.playRange().last * kFrame, 1e-9);
}

TEST_F(TextAnimationTest, scrambleSettlesByItsTimeAndIsTheSameEachTime) {
    const NodeRef text = add("Hello 42");
    const std::vector<float> real = column(text, textattribs::glyph), places = column(text, "x");
    document_.animateTexts({text}, "scramble", 0.0, 1.0);
    std::map<int, std::vector<float>> seen;
    for (const int frame : {0, 1, 2, 12, 24, 30}) {
        document_.setTime(frame * kFrame);
        seen[frame] = column(text, textattribs::glyph);
    }
    EXPECT_NE(seen[0], real);
    EXPECT_EQ(seen[1], seen[0]) << "held for two frames";
    EXPECT_NE(seen[2], seen[0]);
    EXPECT_EQ(seen[12][0], real[0]) << "the first letters settle first";
    EXPECT_EQ(seen[0][5], real[5]) << "a space stays one";
    EXPECT_EQ(seen[24], real);
    EXPECT_EQ(seen[30], real);
    EXPECT_EQ(column(text, "x"), places);
    document_.setTime(2 * kFrame);
    EXPECT_EQ(column(text, textattribs::glyph), seen[2]) << "going back shows the same letters";
}

// ---- Files and the rest ----

TEST_F(TextAnimationTest, savedAndLoadedItMovesTheSame) {
    const NodeRef text = add("Hello");
    reveal(text, curvy::kRevealWords, 0.5f);
    set(document_.textNodeOf(text), {{"cursor", 1.0f}});
    document_.animateTexts({text}, "bounce", 0.0, 1.0);
    document_.animateTexts({text}, "scramble", 0.0, 1.0);
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvyTextAnimation.curvy";
    document_.save(path.u8string());
    SketchDocument& again = *owner_.make<SketchDocument>();
    again.load(path.u8string());
    std::filesystem::remove(path);
    ASSERT_EQ(again.texts().size(), 1u);
    const NodeRef loaded = again.texts().front();
    EXPECT_EQ(again.textAnimatorsOf(loaded).size(), 4u);
    for (const int frame : {0, 7, 15}) {
        document_.setTime(frame * kFrame);
        again.setTime(frame * kFrame);
        const auto a = outlines(text), b = again.cook(again.outlineNodeOf(again.textNodeOf(loaded)));
        ASSERT_EQ(a->pointCount(), b->pointCount()) << frame;
        EXPECT_TRUE(std::equal(a->x(), a->x() + a->pointCount(), b->x())) << frame;
        EXPECT_TRUE(std::equal(a->y(), a->y() + a->pointCount(), b->y())) << frame;
    }
}

TEST_F(TextAnimationTest, theTimelineHasARowForWhatIsKeyed) {
    const NodeRef text = add("Hello");
    const NodeRef wave = document_.animateTexts({text}, "wave", 0.0, 1.0).front();
    curvy::SelectionModel& selection = *owner_.make<curvy::SelectionModel>();
    selection.setDocument(&document_);
    curvy::TimelineRowModel& model = *owner_.make<curvy::TimelineRowModel>(document_, selection);
    model.rebuild();
    const std::vector<curvy::TimelineRow>& rows = model.rows();
    EXPECT_TRUE(std::any_of(rows.begin(), rows.end(), [&](const curvy::TimelineRow& row) { return row.node == wave && row.param == "offset"; }));
}

TEST_F(TextAnimationTest, outlinesKeepWhatShowsNow) {
    const NodeRef text = add("HHH");
    animator(text, {{"y", -20.0f}, {"end", 34.0f}});
    const auto before = outlines(text);
    EXPECT_EQ(document_.convertTextsToOutlines({text}), 1u);
    const std::vector<NodeRef> chain = curvy::shapeChainOf(document_, document_.itemsOf(layer_).front());
    ASSERT_EQ(chain.size(), 2u) << "the text and its animator are gone";
    const auto after = document_.cook(chain.front());
    ASSERT_EQ(after->pointCount(), before->pointCount());
    EXPECT_TRUE(std::equal(before->y(), before->y() + before->pointCount(), after->y()));
}

TEST_F(TextAnimationTest, liveSvgTextIsWrittenAsOutlinesWhereATextCannotShowIt) {
    const auto lives = [&] {
        curvy::SvgFormat svg;
        curvy::FormatOptions options;
        options.set("text", std::string("live"));
        std::string bytes;
        curvy::TaskProgress progress;
        EXPECT_TRUE(svg.write(document_, options, bytes, progress).ok);
        return bytes.find("<text") != std::string::npos;
    };
    const NodeRef text = add("HHH");
    EXPECT_TRUE(lives());
    set(document_.textNodeOf(text), {{"cursor", 1.0f}, {"cursorBlink", 0.0f}});
    EXPECT_FALSE(lives());
    set(document_.textNodeOf(text), {{"cursor", 0.0f}, {"revealBy", 1.0f}, {"reveal", 1.0f}});
    EXPECT_FALSE(lives());
    set(document_.textNodeOf(text), {{"revealBy", 0.0f}});
    animator(text, {{"y", -20.0f}, {"end", 34.0f}});
    EXPECT_FALSE(lives());
}

// ---- In the window ----

TEST_F(TextAnimationWorkspaceTest, theCommandsAnimateTheSelectedTextAndTheRingHasThem) {
    window().newDocument("Text", 612.0f, 792.0f);
    SketchDocument& document = window().document();
    const NodeRef layer = document.addLayer("Ink");
    EXPECT_FALSE(window().menu().commandEnabled("text.animate.wave")) << "no text is selected";
    const NodeRef text = document.addText(layer, "Wave", 50.0f, 150.0f, "", 40.0f, SketchDocument::PathLook());
    window().graph().selectionModel().set(text);
    window().runCommand("ring.text");
    window().runCommand("ring.textAnimate");
    const std::vector<curvy::RadialSlot>& slots = window().menu().ring().slots;
    ASSERT_EQ(slots.size(), curvy::textAnimationPresets().size() + 1);
    for (const curvy::RadialSlot& slot : slots) {
        EXPECT_TRUE(window().menu().commandEnabled(slot.command)) << slot.command;
    }
    window().menu().close();
    window().runCommand("text.animate.wave");
    EXPECT_EQ(document.textAnimatorsOf(text).size(), 1u);
    window().runCommand("text.animate.animator");
    EXPECT_EQ(document.textAnimatorsOf(text).size(), 2u);
    window().runCommand("text.animate.typewriter");
    EXPECT_EQ(document.node(document.textNodeOf(text)).keyframes("reveal").size(), 2u);
}

TEST_F(TextAnimationWorkspaceTest, theNodePanelSaysWhatAnimatesTheText) {
    window().newDocument("Text", 612.0f, 792.0f);
    SketchDocument& document = window().document();
    const NodeRef text = document.addText(document.addLayer("Ink"), "Wave", 50.0f, 150.0f, "", 40.0f, SketchDocument::PathLook());
    window().graph().selectionModel().set(text);
    curvy::TextSection& section = window().nodePanel().textSection();
    EXPECT_EQ(section.animationText(), "none");
    window().runCommand("text.animate.bounce");
    EXPECT_EQ(section.animationText(), "3 animators");
    window().runCommand("text.animate.typewriter");
    EXPECT_EQ(section.animationText(), "3 animators, reveal");
    window().runCommand("edit.undo");
    window().runCommand("edit.undo");
    EXPECT_EQ(section.animationText(), "none");
}
