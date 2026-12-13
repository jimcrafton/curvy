#include "testowner.h"

#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/scrubset.h"

#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

    // A document first: making one registers curvy's node types, which the set checks its entries against.
    class ScrubSetTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_ = owner_.make<curvy::SketchDocument>();
            document_->newBlank("Scrubs", 200.0f, 200.0f);
        }

        static std::string file(const std::string& types) { return "{ version: 1, types: { " + types + " } }"; }

        static std::string keys(const curvy::ScrubSet& set, const std::string& type) {
            std::string text;
            if (const std::vector<curvy::ScrubTemplate>* entries = set.entries(type)) {
                for (const curvy::ScrubTemplate& t : *entries) {
                    text += t.key == 0 ? '-' : t.key;
                }
            }
            return text;
        }

        static bool says(const curvy::ScrubSet& set, const std::string& part, bool warning = false) {
            return std::any_of(set.problems().begin(), set.problems().end(), [&](const curvy::ScrubSet::Problem& p) {
                return p.warning == warning && (p.type + " " + p.message).find(part) != std::string::npos;
            });
        }

        static std::string problemsText(const curvy::ScrubSet& set) {
            std::string text;
            for (const curvy::ScrubSet::Problem& p : set.problems()) {
                text += (p.warning ? "warning " : "error ") + p.type + " " + p.message + "\n";
            }
            return text;
        }

        curvy::ScrubSet set_{jitnodes::NodeRegistry::instance()};
        TestOwner owner_;
        curvy::SketchDocument* document_ = nullptr;
    };

}

TEST_F(ScrubSetTest, theShippedFileHasTodaysEntriesAndNoProblems) {
    ASSERT_TRUE(set_.load((curvy::executableDirectory() / "Resources" / "scrubs.json5").u8string()));
    EXPECT_TRUE(set_.problems().empty()) << problemsText(set_);
    EXPECT_EQ("OHW", keys(set_, "curvyStroke"));
    EXPECT_EQ("OHB", keys(set_, "curvyFill"));
    EXPECT_EQ("R", keys(set_, "circle"));
    const curvy::ScrubTemplate& radius = set_.entries("circle")->front();
    EXPECT_TRUE(radius.hasRange);
    EXPECT_EQ(0.5, radius.low.value_or(-1.0));
    EXPECT_FALSE(radius.high.has_value()) << "null is an open end";
}

TEST_F(ScrubSetTest, aMissingFileLeavesNoEntriesAndOneProblem) {
    EXPECT_FALSE(set_.load("C:/no/such/folder/scrubs.json5"));
    EXPECT_TRUE(set_.types().empty());
    ASSERT_EQ(1u, set_.problems().size());
    EXPECT_NE(std::string::npos, set_.problems().front().message.find("cannot read"));
}

TEST_F(ScrubSetTest, aFileOfAnotherVersionIsNotUsed) {
    set_.fromText(R"({ version: 2, types: { circle: [ { key: "R", param: "radius" } ] } })");
    EXPECT_TRUE(set_.types().empty());
    EXPECT_TRUE(says(set_, "is not version 1"));
}

TEST_F(ScrubSetTest, anUnknownNodeTypeIsRefused) {
    set_.fromText(file(R"(noSuchNode: [ { key: "Q", param: "x" } ], circle: [ { key: "R", param: "radius" } ])"));
    EXPECT_TRUE(says(set_, "noSuchNode is not a node type"));
    EXPECT_EQ("", keys(set_, "noSuchNode"));
    EXPECT_EQ("R", keys(set_, "circle")) << "the other types stay";
}

TEST_F(ScrubSetTest, anUnknownParameterIsRefused) {
    set_.fromText(file(R"(circle: [ { key: "Q", param: "girth" }, { key: "R", param: "radius" } ])"));
    EXPECT_TRUE(says(set_, "has no parameter girth"));
    EXPECT_EQ("R", keys(set_, "circle"));
}

TEST_F(ScrubSetTest, aColourChannelOutsideAKindColorGroupIsRefused) {
    set_.fromText(file(R"(curvyStroke: [ { key: "H", group: "width", channel: "hue" }, { key: "S", group: "color", channel: "saturation" } ])"));
    EXPECT_TRUE(says(set_, "width is not a kind:color group"));
    EXPECT_EQ("S", keys(set_, "curvyStroke"));
}

TEST_F(ScrubSetTest, aKeyThatIsNotOneLetterOrDigitIsRefused) {
    set_.fromText(file(R"(curvyStroke: [ { key: "WW", param: "width" }, { key: "*", param: "opacity" }, { key: "w", param: "width" } ])"));
    EXPECT_TRUE(says(set_, "\"WW\" is not one letter or digit"));
    EXPECT_TRUE(says(set_, "\"*\" is not one letter or digit"));
    EXPECT_EQ("W", keys(set_, "curvyStroke")) << "a lower-case letter is the key";
}

TEST_F(ScrubSetTest, twoEntriesOfOneTypeWithOneKeyKeepTheFirst) {
    set_.fromText(file(R"(curvyStroke: [ { key: "W", param: "width" }, { key: "W", param: "opacity" } ])"));
    EXPECT_TRUE(says(set_, "opacity: the key W is width's already"));
    ASSERT_EQ("W", keys(set_, "curvyStroke"));
    EXPECT_EQ("width", set_.entries("curvyStroke")->front().param);
}

TEST_F(ScrubSetTest, aRangeWithItsLowAboveItsHighIsRefused) {
    set_.fromText(file(R"(curvyStroke: [ { key: "W", param: "width", range: [40, 0.5] } ])"));
    EXPECT_TRUE(says(set_, "the range's low 40 is above its high 0.5"));
    EXPECT_EQ("", keys(set_, "curvyStroke"));
}

TEST_F(ScrubSetTest, aRateOfZeroOrLessIsRefused) {
    set_.fromText(file(R"(curvyStroke: [ { key: "W", param: "width", rate: 0 }, { key: "O", param: "opacity", rate: -0.1 } ])"));
    EXPECT_TRUE(says(set_, "width: a rate of 0"));
    EXPECT_TRUE(says(set_, "opacity: a rate of -0.1"));
    EXPECT_EQ("", keys(set_, "curvyStroke"));
}

TEST_F(ScrubSetTest, aSnapOutsideTheRangeIsLeftOut) {
    set_.fromText(file(R"(curvyStroke: [ { key: "W", param: "width", range: [1, 10], snaps: [0.5, 2, 4, 20] } ])"));
    EXPECT_TRUE(says(set_, "the snap 0.5 is outside the range"));
    EXPECT_TRUE(says(set_, "the snap 20 is outside the range"));
    ASSERT_EQ("W", keys(set_, "curvyStroke")) << "the entry stays";
    EXPECT_EQ((std::vector<double>{2, 4}), set_.entries("curvyStroke")->front().snaps.value());
}

TEST_F(ScrubSetTest, aKeyTwoTypesOfOneChainGiveToOnePartIsAWarning) {
    set_.fromText(file(R"(curvyFill: [ { key: "O", param: "opacity" } ], circle: [ { key: "O", param: "radius" } ], curvyStroke: [ { key: "R", param: "width" } ])"));
    EXPECT_TRUE(says(set_, "gives O to the fill as circle does", true)) << problemsText(set_);
    EXPECT_FALSE(says(set_, "gives R", true)) << "the stroke's R is on the outline, the circle has no R";
    EXPECT_EQ("O", keys(set_, "curvyFill")) << "a warning keeps both";
    EXPECT_EQ("O", keys(set_, "circle"));
    set_.fromText(file(R"(curvyFill: [ { key: "O", param: "opacity" } ], curvyStroke: [ { key: "O", param: "opacity" } ])"));
    EXPECT_FALSE(says(set_, "gives O", true)) << "the stroke's O is on the outline and the fill's on the fill";
}

TEST_F(ScrubSetTest, overridesChangeAnEntryRemoveOneTakeAKeyAwayAddOneOrReplaceAList) {
    set_.fromText(file(R"(curvyStroke: [ { key: "O", param: "opacity" }, { key: "H", group: "color", channel: "hue" }, { key: "W", param: "width", rate: 0.08 } ],
                         curvyFill: [ { key: "O", param: "opacity" }, { key: "B", group: "color", channel: "brightness" } ],
                         circle: [ { key: "R", param: "radius" } ])"));
    set_.overridesFromText(R"({ version: 1, types: {
        curvyStroke: { width: { key: "Q", name: "Thickness" }, color_hue: null, opacity: { key: "" }, miter: { key: "M", range: [1, 10] } },
        circle: [ { key: "C", param: "cx" } ],
    } })");
    EXPECT_TRUE(set_.problems().empty()) << problemsText(set_);
    EXPECT_EQ("-QM", keys(set_, "curvyStroke"));
    const curvy::ScrubTemplate& width = (*set_.entries("curvyStroke"))[1];
    EXPECT_EQ("Thickness", width.name.value_or(""));
    EXPECT_EQ(0.08, width.rate.value_or(0.0)) << "a field the override leaves out stays the default's";
    EXPECT_EQ("OB", keys(set_, "curvyFill")) << "a type the overrides leave out is the default's";
    EXPECT_EQ("C", keys(set_, "circle"));

    const std::string saved = set_.overridesToText();
    curvy::ScrubSet again(jitnodes::NodeRegistry::instance());
    again.fromText(file(R"(curvyStroke: [ { key: "O", param: "opacity" }, { key: "H", group: "color", channel: "hue" }, { key: "W", param: "width", rate: 0.08 } ],
                         curvyFill: [ { key: "O", param: "opacity" }, { key: "B", group: "color", channel: "brightness" } ],
                         circle: [ { key: "R", param: "radius" } ])"));
    again.overridesFromText(saved);
    EXPECT_TRUE(again.problems().empty()) << problemsText(again) << saved;
    EXPECT_EQ("-QM", keys(again, "curvyStroke")) << saved;
    EXPECT_EQ("C", keys(again, "circle")) << saved;
    EXPECT_EQ(saved, again.overridesToText());
}

TEST_F(ScrubSetTest, aNodesOwnTagReplacesItsTypesEntryWithTheSameKey) {
    set_.fromText(file(R"(circle: [ { key: "R", param: "radius", name: "Radius" }, { key: "X", param: "cx" } ])"));
    document_->setScrubTypes(set_.shared());
    const curvy::NodeRef layer = document_->addLayer();
    const curvy::NodeRef fill = document_->addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const curvy::NodeRef circle = curvy::shapeChainOf(*document_, fill).front();
    ASSERT_EQ("circle", document_->node(circle).typeName());

    std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(*document_, circle);
    ASSERT_EQ(2u, entries.size());
    EXPECT_EQ("Radius", entries[0].label);

    document_->setGraphParamTags(circle, "radius", {"scrub:R", "scrubName:Size"});
    document_->setGraphParamTags(circle, "cy", {"scrub:Y"});
    entries = curvy::scrubEntriesOf(*document_, circle);
    ASSERT_EQ(3u, entries.size()) << "R once";
    EXPECT_EQ('Y', entries[0].key) << "own tags first, in parameter name order (cy before radius)";
    EXPECT_EQ('R', entries[1].key);
    EXPECT_EQ("Size", entries[1].label) << "the node's own tag";
    EXPECT_EQ('X', entries[2].key) << "then the type's";

    document_->setScrubTypes(nullptr);
    EXPECT_EQ(2u, curvy::scrubEntriesOf(*document_, circle).size()) << "with no set, only the node's own tags";
}
