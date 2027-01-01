#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

    using Part = curvy::ShapePart;
    using Channel = curvy::ScrubEntry::Channel;
    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color kBlack(0.0f, 0.0f, 0.0f, 1.0f);

    class ScrubTagsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Scrub", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            layer_ = document().addLayer();
        }

        curvy::SketchDocument& document() { return window().document(); }

        // A red circle (centre 100, 100, radius 30) with a black stroke of width 4; returns its fill node.
        curvy::NodeRef strokedCircle() {
            const curvy::NodeRef fill = document().addCircle(layer_, 100.0f, 100.0f, 30.0f, kRed);
            document().setShapesColor({fill}, curvy::SketchDocument::LookKind::Stroke, kBlack);
            document().setGraphParam(node(curvy::SelectionModel::Role::Stroke, fill), "width", 4.0f);
            return fill;
        }

        curvy::NodeRef node(curvy::SelectionModel::Role role, const curvy::NodeRef& from) { return curvy::findInShape(document(), role, from); }

        curvy::NodeRef generatorOf(const curvy::NodeRef& from) { return curvy::shapeChainOf(document(), from).front(); }

        static std::string keys(const std::vector<curvy::ScrubEntry>& entries) {
            std::string text;
            for (const curvy::ScrubEntry& entry : entries) {
                text += entry.key;
            }
            return text;
        }

        static const curvy::ScrubEntry* entryFor(const std::vector<curvy::ScrubEntry>& entries, char key) {
            const auto it = std::find_if(entries.begin(), entries.end(), [key](const curvy::ScrubEntry& e) { return e.key == key; });
            return it == entries.end() ? nullptr : &*it;
        }

        curvy::ShapePart partAt(std::size_t shape, float x, float y, float tolerance = 1.0f) {
            const jitnodes::GeometryHandle artwork = document().artwork();
            return curvy::ShapeGeometry(*artwork).partAt(shape, x, y, tolerance);
        }

        curvy::NodeRef layer_;
    };

}

TEST_F(ScrubTagsTest, aScrubTagIsReadWithItsNameRangeRateAndSnaps) {
    const curvy::NodeRef fill = document().addCircle(layer_, 100.0f, 100.0f, 30.0f, kRed);
    const curvy::NodeRef generator = generatorOf(fill);
    document().setGraphParamTags(generator, "count", {"scrub:k", "scrubName:Sides", "scrubRange:3,", "scrubRate:0.25", "snaps:4,8,16"});
    document().setGraphParamTags(generator, "cx", {"scrub:XY", "scrub:#"});

    const std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(document(), generator);
    EXPECT_EQ("KR", keys(entries)) << "a key is one letter or digit, upper-cased; scrub:XY and scrub:# are not keys; parameters in name order";
    const curvy::ScrubEntry* sides = entryFor(entries, 'K');
    ASSERT_NE(nullptr, sides);
    EXPECT_EQ("Sides", sides->label);
    EXPECT_EQ("count", sides->param);
    EXPECT_EQ(Channel::Value, sides->channel);
    ASSERT_TRUE(sides->minimum.has_value());
    EXPECT_DOUBLE_EQ(3.0, *sides->minimum);
    EXPECT_FALSE(sides->maximum.has_value()) << "an empty side has no limit";
    EXPECT_DOUBLE_EQ(0.25, sides->rate);
    EXPECT_EQ((std::vector<double>{4, 8, 16}), sides->snaps);
    EXPECT_DOUBLE_EQ(3.0, sides->fit(1.0, false));
    EXPECT_DOUBLE_EQ(8.0, sides->fit(9.0, true));
    EXPECT_DOUBLE_EQ(500.0, sides->fit(500.0, false));
    EXPECT_EQ("12.00", sides->format(12.0));

    const curvy::ScrubEntry* radius = entryFor(entries, 'R');
    ASSERT_NE(nullptr, radius) << "the circle declares R on its radius";
    EXPECT_EQ("Radius", radius->label);
    EXPECT_EQ("30.0 pt", radius->format(curvy::scrubValue(document(), *radius)));
}

TEST_F(ScrubTagsTest, aZeroToOneParameterIsShownAsAPercentage) {
    const curvy::NodeRef fill = strokedCircle();
    const std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(document(), fill);
    const curvy::ScrubEntry* opacity = entryFor(entries, 'O');
    ASSERT_NE(nullptr, opacity);
    EXPECT_EQ("opacity", opacity->param);
    EXPECT_DOUBLE_EQ(100.0, opacity->scale);
    EXPECT_DOUBLE_EQ(0.4, opacity->rate) << "v1's 0.4% a pixel";
    EXPECT_EQ((std::vector<double>{0, 25, 50, 75, 100}), opacity->snaps);
    EXPECT_DOUBLE_EQ(100.0, *opacity->maximum);
    EXPECT_EQ("100%", opacity->format(curvy::scrubValue(document(), *opacity)));
}

TEST_F(ScrubTagsTest, theOutlineScrubsTheStrokeAndTheShapeTheFillScrubsTheFillAndTheShape) {
    const curvy::NodeRef fill = strokedCircle();
    const curvy::NodeRef stroke = node(curvy::SelectionModel::Role::Stroke, fill);
    const curvy::NodeRef generator = generatorOf(fill);

    const std::vector<curvy::ScrubEntry> outline = curvy::scrubEntries(document(), fill, Part::Outline);
    EXPECT_EQ("ROHW", keys(outline));
    EXPECT_EQ(generator, entryFor(outline, 'R')->node);
    EXPECT_EQ(stroke, entryFor(outline, 'H')->node);
    EXPECT_EQ(stroke, entryFor(outline, 'W')->node);
    EXPECT_DOUBLE_EQ(0.08, entryFor(outline, 'W')->rate);
    EXPECT_DOUBLE_EQ(0.5, *entryFor(outline, 'W')->minimum);
    EXPECT_DOUBLE_EQ(40.0, *entryFor(outline, 'W')->maximum);
    EXPECT_EQ((std::vector<double>{1, 2, 4, 8, 16, 32}), entryFor(outline, 'W')->snaps);

    const std::vector<curvy::ScrubEntry> filled = curvy::scrubEntries(document(), stroke, Part::Fill);
    EXPECT_EQ("ROHB", keys(filled)) << "any node of the shape finds the same list";
    EXPECT_EQ(fill, entryFor(filled, 'O')->node);
    EXPECT_TRUE(curvy::scrubEntries(document(), fill, Part::None).empty());
    EXPECT_TRUE(curvy::scrubEntries(document(), layer_, Part::Fill).empty()) << "a layer is not a shape";
}

TEST_F(ScrubTagsTest, ofTwoEntriesWithOneKeyTheOneLaterInTheChainWins) {
    const curvy::NodeRef fill = strokedCircle();
    const curvy::NodeRef generator = generatorOf(fill);
    document().setGraphParamTags(generator, "count", {"scrub:O"});
    document().setGraphParamTags(fill, "evenOdd", {"scrub:R"});

    const std::vector<curvy::ScrubEntry> filled = curvy::scrubEntries(document(), fill, Part::Fill);
    EXPECT_EQ("ROHB", keys(filled));
    EXPECT_EQ("opacity", entryFor(filled, 'O')->param) << "the fill comes after the circle";
    EXPECT_EQ("evenOdd", entryFor(filled, 'R')->param);

    const std::vector<curvy::ScrubEntry> outline = curvy::scrubEntries(document(), fill, Part::Outline);
    EXPECT_EQ("radius", entryFor(outline, 'R')->param) << "the fill's tags do not reach the outline";
    EXPECT_EQ("opacity", entryFor(outline, 'O')->param) << "nor do the circle's beat the stroke's";
}

TEST_F(ScrubTagsTest, aColourGroupScrubsHueSaturationAndBrightnessTogetherAndAlphaOnItsOwn) {
    const curvy::NodeRef fill = strokedCircle();
    document().setGraphParamTags(fill, "g", {"scrub:S"});
    document().setGraphParamTags(fill, "alpha", {"scrub:A"});
    const std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(document(), fill);
    EXPECT_EQ("ASOHBGU", keys(entries)) << "what the type offers, whatever the paint is";
    const curvy::ScrubEntry& hue = *entryFor(entries, 'H');
    const curvy::ScrubEntry& saturation = *entryFor(entries, 'S');
    const curvy::ScrubEntry& brightness = *entryFor(entries, 'B');
    EXPECT_EQ(Channel::Hue, hue.channel);
    EXPECT_EQ("color", hue.param);
    EXPECT_EQ(Channel::Saturation, saturation.channel);
    EXPECT_EQ(Channel::Brightness, brightness.channel);
    EXPECT_EQ(Channel::Value, entryFor(entries, 'A')->channel);
    EXPECT_EQ("100%", entryFor(entries, 'A')->format(curvy::scrubValue(document(), *entryFor(entries, 'A'))));
    EXPECT_DOUBLE_EQ(0.0, curvy::scrubValue(document(), hue));
    EXPECT_DOUBLE_EQ(100.0, curvy::scrubValue(document(), saturation));
    EXPECT_DOUBLE_EQ(100.0, curvy::scrubValue(document(), brightness));

    const newui::HSVColor start = curvy::scrubColor(document(), hue).toHSV();
    curvy::writeScrubValue(document(), hue, 120.0, start);
    const newui::Color green = curvy::scrubColor(document(), hue);
    EXPECT_NEAR(0.0, green.r, 1e-4);
    EXPECT_NEAR(1.0, green.g, 1e-4);
    EXPECT_NEAR(0.0, green.b, 1e-4);
    curvy::writeScrubValue(document(), brightness, 50.0, start);
    const newui::Color dark = curvy::scrubColor(document(), hue);
    EXPECT_NEAR(0.5, dark.r, 1e-4) << "brightness starts from the colour the scrub began with, so the hue goes back to red";
    EXPECT_NEAR(0.0, dark.g, 1e-4);

    const newui::Color grey(0.5f, 0.5f, 0.5f, 1.0f);
    newui::HSVColor greyStart = grey.toHSV();
    greyStart.h = 200.0f;
    curvy::writeScrubValue(document(), saturation, 100.0, greyStart);
    const newui::Color blueish = curvy::scrubColor(document(), hue);
    EXPECT_GT(blueish.b, blueish.r) << "the hue kept from the start is used even when the colour had none to show";
}

TEST_F(ScrubTagsTest, aScrubWriteKeysAKeyedParameterAndUntiesALinkedSwatch) {
    const curvy::NodeRef fill = strokedCircle();
    const curvy::NodeRef stroke = node(curvy::SelectionModel::Role::Stroke, fill);
    const curvy::ScrubEntry width = *entryFor(curvy::scrubEntriesOf(document(), stroke), 'W');
    document().setGraphKey(stroke, "width", 4.0f);
    document().setTime(1.0);
    curvy::writeScrubValue(document(), width, 10.0, newui::HSVColor());
    EXPECT_TRUE(document().hasKeyAtTime(stroke, "width"));
    EXPECT_EQ(2u, document().node(stroke).keyframes("width").size());
    EXPECT_DOUBLE_EQ(10.0, curvy::scrubValue(document(), width));
    document().setTime(0.0);
    EXPECT_DOUBLE_EQ(4.0, curvy::scrubValue(document(), width)) << "the first key is untouched";

    document().setAutoKey(true);
    const curvy::ScrubEntry opacity = *entryFor(curvy::scrubEntriesOf(document(), fill), 'O');
    document().setTime(0.5);
    curvy::writeScrubValue(document(), opacity, 50.0, newui::HSVColor());
    EXPECT_TRUE(document().hasKeyAtTime(fill, "opacity")) << "auto-key keys an unkeyed parameter";
    document().setAutoKey(false);

    document().setSwatchLinked(0, 5, true);
    document().node(fill).addTag(curvy::swatchlinks::tag(document().palettes()[0].swatches[5].link, "color"));
    const curvy::ScrubEntry hue = *entryFor(curvy::scrubEntriesOf(document(), fill), 'H');
    curvy::writeScrubValue(document(), hue, 240.0, curvy::scrubColor(document(), hue).toHSV());
    const std::vector<std::string>& tags = document().node(fill).tags();
    EXPECT_TRUE(std::none_of(tags.begin(), tags.end(), [](const std::string& tag) { return tag.rfind("swatch:", 0) == 0; }));
}

TEST_F(ScrubTagsTest, anExpressionDrivenParameterIsMarked) {
    const curvy::NodeRef fill = strokedCircle();
    document().node(fill).setExpression("opacity", "0.5");
    document().node(fill).setExpression("b", "0");
    const std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(document(), fill);
    EXPECT_TRUE(entryFor(entries, 'O')->expression);
    EXPECT_TRUE(entryFor(entries, 'H')->expression) << "one channel of the colour is enough";
}

TEST_F(ScrubTagsTest, thePartUnderAPointIsTheOutlineWithinHalfTheWidthPlusTheToleranceElseTheFill) {
    strokedCircle();
    EXPECT_EQ(Part::Fill, partAt(0, 100.0f, 100.0f));
    EXPECT_EQ(Part::Outline, partAt(0, 130.0f, 100.0f));
    EXPECT_EQ(Part::Outline, partAt(0, 132.9f, 100.0f)) << "half of 4 plus 1";
    EXPECT_EQ(Part::Outline, partAt(0, 127.1f, 100.0f));
    EXPECT_EQ(Part::Fill, partAt(0, 126.5f, 100.0f));
    EXPECT_EQ(Part::None, partAt(0, 133.5f, 100.0f));
    EXPECT_EQ(Part::None, partAt(1, 100.0f, 100.0f)) << "no such shape";
}

TEST_F(ScrubTagsTest, anOpenPathHasNoFillPartAndAShapeWithoutAStrokeHasNoOutline) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.fill = kRed;
    look.hasStroke = true;
    look.strokeWidth = 2.0f;
    document().addPath(layer_, {{300.0f, 300.0f}, {400.0f, 300.0f}, {350.0f, 380.0f}}, false, false, look);
    EXPECT_EQ(Part::Outline, partAt(0, 350.0f, 300.5f));
    EXPECT_EQ(Part::None, partAt(0, 350.0f, 320.0f)) << "inside the open path's fill, but it is not closed";

    document().addCircle(layer_, 100.0f, 100.0f, 30.0f, kRed);
    EXPECT_EQ(Part::Fill, partAt(1, 129.5f, 100.0f)) << "no stroke: the edge is fill";
    EXPECT_EQ(Part::None, partAt(1, 130.5f, 100.0f));
}

TEST_F(ScrubTagsTest, anEvenOddFillHasNoFillPartInItsHole) {
    const curvy::NodeRef fill = document().addCircle(layer_, 100.0f, 100.0f, 30.0f, kRed);
    curvy::SketchDocument::PathLook look;
    look.fill = kRed;
    const curvy::NodeRef ring = document().addPath(layer_, {{0.0f, 0.0f}, {200.0f, 0.0f}, {200.0f, 200.0f}, {0.0f, 200.0f},
                                                            {0.0f, 0.0f}, {50.0f, 50.0f}, {150.0f, 50.0f}, {150.0f, 150.0f}, {50.0f, 150.0f}, {50.0f, 50.0f}},
                                                   true, false, look);
    (void)fill;
    document().setGraphParam(node(curvy::SelectionModel::Role::Fill, ring), "evenOdd", 1.0f);
    const jitnodes::GeometryHandle artwork = document().artwork();
    const curvy::ShapeGeometry shapes(*artwork);
    const std::size_t last = artwork->shapes().size() - 1;
    EXPECT_EQ(Part::Fill, shapes.partAt(last, 20.0f, 20.0f, 1.0f));
    EXPECT_EQ(Part::None, shapes.partAt(last, 120.0f, 120.0f, 1.0f)) << "the even-odd rule leaves the middle empty";
}

TEST_F(ScrubTagsTest, theCanvasGivesThePartWithItsToleranceInScreenPixels) {
    strokedCircle();
    curvy::CanvasView& canvas = window().canvas();
    canvas.setZoom(2.0f);
    const auto view = [&](double x, double y) {
        const BLPoint p = canvas.toView(BLPoint(x, y));
        return newui::Point(float(p.x), float(p.y));
    };
    const std::optional<curvy::ShapeHit> hit = canvas.shapeAt(view(100.0, 100.0));
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(Part::Fill, canvas.partAt(*hit, view(100.0, 100.0)));
    EXPECT_EQ(Part::Outline, canvas.partAt(*hit, view(133.9, 100.0))) << "2 points of half width plus 4 pixels, 2 points at zoom 2";
    EXPECT_EQ(Part::Fill, canvas.partAt(*hit, view(125.5, 100.0)));
}

TEST_F(ScrubTagsTest, ownScrubKeysOnANumberAreOneTagOneUndoStepAndKeepTheOtherTags) {
    const curvy::NodeRef generator = generatorOf(strokedCircle());
    document().setGraphParamTags(generator, "count", {"hot", "scrubName:Sides"});
    const std::size_t steps = document().undoStack().depth();

    EXPECT_EQ("", curvy::setOwnScrubKeys(document(), generator, "count", "k"));
    EXPECT_EQ("K", curvy::ownScrubKeys(document().node(generator), "count"));
    EXPECT_EQ((std::vector<std::string>{"hot", "scrubName:Sides", "scrub:K"}), document().node(generator).userParamTags("count"));
    EXPECT_EQ(steps + 1, document().undoStack().depth());
    ASSERT_NE(nullptr, entryFor(curvy::scrubEntriesOf(document(), generator), 'K'));
    EXPECT_EQ("Sides", entryFor(curvy::scrubEntriesOf(document(), generator), 'K')->label);

    EXPECT_EQ("", curvy::setOwnScrubKeys(document(), generator, "count", "J"));
    EXPECT_EQ((std::vector<std::string>{"hot", "scrubName:Sides", "scrub:J"}), document().node(generator).userParamTags("count")) << "the key is replaced";
    EXPECT_EQ("", curvy::setOwnScrubKeys(document(), generator, "count", "J"));
    EXPECT_EQ(steps + 2, document().undoStack().depth()) << "the same key again is no step";
    EXPECT_EQ("", curvy::setOwnScrubKeys(document(), generator, "count", ""));
    EXPECT_EQ("", curvy::ownScrubKeys(document().node(generator), "count"));
    EXPECT_EQ((std::vector<std::string>{"hot", "scrubName:Sides"}), document().node(generator).userParamTags("count"));

    document().undoStack().undo();
    EXPECT_EQ("J", curvy::ownScrubKeys(document().node(generator), "count"));
}

TEST_F(ScrubTagsTest, ownScrubKeysRefuseABadKeyOrOneTheNodeAlreadyHasAndChangeNothing) {
    const curvy::NodeRef generator = generatorOf(strokedCircle());
    ASSERT_EQ("", curvy::setOwnScrubKeys(document(), generator, "count", "K"));
    const std::size_t steps = document().undoStack().depth();
    EXPECT_EQ("a key is one letter or digit", curvy::setOwnScrubKeys(document(), generator, "cx", "KJ"));
    EXPECT_EQ("a key is one letter or digit", curvy::setOwnScrubKeys(document(), generator, "cx", "#"));
    EXPECT_EQ("the node's count already has the key K", curvy::setOwnScrubKeys(document(), generator, "cx", "k"));
    EXPECT_NE("", curvy::setOwnScrubKeys(document(), generator, "nothingLikeIt", "Q"));
    EXPECT_EQ(steps, document().undoStack().depth());
    EXPECT_EQ("", curvy::ownScrubKeys(document().node(generator), "cx"));
}

TEST_F(ScrubTagsTest, aColoursOwnKeysAreAnyOfHueSaturationAndBrightnessOnItsRedChannel) {
    const curvy::NodeRef fill = strokedCircle();
    document().setGraphParamTags(fill, "g", {"scrub:S"});
    EXPECT_EQ("S", curvy::ownScrubKeys(document().node(fill), "color")) << "a key on any of r, g, b counts";

    EXPECT_EQ("", curvy::setOwnScrubKeys(document(), fill, "color", "b h"));
    EXPECT_EQ("HB", curvy::ownScrubKeys(document().node(fill), "color")) << "kept in H, S, B order";
    EXPECT_TRUE(document().node(fill).userParamTags("g").empty()) << "taken off g";
    EXPECT_EQ((std::vector<std::string>{"scrub:H", "scrub:B"}), document().node(fill).userParamTags("r"));
    const std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(document(), fill);
    ASSERT_NE(nullptr, entryFor(entries, 'B'));
    EXPECT_EQ(Channel::Brightness, entryFor(entries, 'B')->channel);

    EXPECT_EQ("a colour takes H (hue), S (saturation) or B (brightness), not 'W'", curvy::setOwnScrubKeys(document(), fill, "color", "HW"));
    EXPECT_EQ("HB", curvy::ownScrubKeys(document().node(fill), "color"));
}

TEST_F(ScrubTagsTest, ownScrubEntriesListWhatTheShapesOwnNodesAdd) {
    const curvy::NodeRef fill = strokedCircle();
    EXPECT_TRUE(curvy::ownScrubEntries(document(), fill).empty());
    ASSERT_EQ("", curvy::setOwnScrubKeys(document(), generatorOf(fill), "count", "K"));
    ASSERT_EQ("", curvy::setOwnScrubKeys(document(), fill, "color", "S"));
    EXPECT_EQ("KS", keys(curvy::ownScrubEntries(document(), fill))) << "the chain's nodes in flow order";
    EXPECT_EQ("KS", keys(curvy::ownScrubEntries(document(), node(curvy::SelectionModel::Role::Stroke, fill)))) << "from any node of the shape";
}
