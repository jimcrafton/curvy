#include "testowner.h"

#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/scrubset.h"

#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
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
    EXPECT_EQ("OHWGAU", keys(set_, "curvyStroke"));
    EXPECT_EQ("OHBGAU", keys(set_, "curvyFill"));
    EXPECT_EQ("R", keys(set_, "circle"));
    const curvy::ScrubTemplate& radius = set_.entries("circle")->front();
    EXPECT_TRUE(radius.hasRange);
    EXPECT_EQ(0.5, radius.low.value_or(-1.0));
    EXPECT_FALSE(radius.high.has_value()) << "null is an open end";
    EXPECT_EQ("R", keys(set_, "rect"));
    EXPECT_EQ("SR", keys(set_, "polygon"));
    EXPECT_EQ("PIR", keys(set_, "star"));
    const curvy::ScrubTemplate& points = set_.entries("star")->front();
    EXPECT_EQ(3.0, points.low.value_or(-1.0));
    EXPECT_EQ(64.0, points.high.value_or(-1.0));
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

namespace {

    const char* const kDefaults = R"({ version: 1, types: {
        curvyStroke: [ { key: "O", param: "opacity", name: "Opacity", rate: 0.004 }, { key: "H", group: "color", channel: "hue" },
                       { key: "W", param: "width", name: "Width", range: [0.5, 40], rate: 0.08 } ],
        circle: [ { key: "R", param: "radius", low: 0.5 } ] } })";

    curvy::ScrubTemplate withKey(char key) {
        curvy::ScrubTemplate t;
        t.key = key;
        return t;
    }

}

TEST_F(ScrubSetTest, setEntryChangesOnlyTheGivenFieldsAndSavesOnlyThem) {
    set_.fromText(kDefaults);
    curvy::ScrubTemplate fields = withKey('T');
    fields.name = "Thickness";
    EXPECT_EQ("", set_.setEntry("curvyStroke", "width", fields, {"key", "name"}));
    const curvy::ScrubTemplate& width = (*set_.entries("curvyStroke"))[2];
    EXPECT_EQ('T', width.key);
    EXPECT_EQ("Thickness", width.name.value_or(""));
    EXPECT_EQ(0.08, width.rate.value_or(0.0)) << "a field not given stays as shipped";
    EXPECT_TRUE(set_.isOverridden("curvyStroke", "width"));
    EXPECT_FALSE(set_.isOverridden("curvyStroke", "opacity"));
    EXPECT_FALSE(set_.isOverridden("circle"));
    const std::string saved = set_.overridesToText();
    EXPECT_NE(std::string::npos, saved.find(R"("width": { key: "T", name: "Thickness" })")) << saved;
    EXPECT_EQ(std::string::npos, saved.find("rate")) << saved;
}

TEST_F(ScrubSetTest, aChangedDefaultShowsThroughForWhatTheUserDidNotTouch) {
    set_.fromText(kDefaults);
    EXPECT_EQ("", set_.setEntry("curvyStroke", "width", withKey('T'), {"key"}));
    const std::string saved = set_.overridesToText();

    curvy::ScrubSet later(jitnodes::NodeRegistry::instance());
    later.fromText(R"({ version: 1, types: {
        curvyStroke: [ { key: "O", param: "opacity", name: "Alpha", rate: 0.004 }, { key: "W", param: "width", name: "Width", range: [0.5, 80], rate: 0.1 } ],
        circle: [ { key: "R", param: "radius", low: 0.5 } ] } })");
    later.overridesFromText(saved);
    EXPECT_TRUE(later.problems().empty()) << problemsText(later);
    ASSERT_EQ("OT", keys(later, "curvyStroke")) << "the shipped list lost H; the user's key stays on width";
    EXPECT_EQ("Alpha", (*later.entries("curvyStroke"))[0].name.value_or("")) << "an entry the user did not touch is the new default";
    const curvy::ScrubTemplate& width = (*later.entries("curvyStroke"))[1];
    EXPECT_EQ(80.0, width.high.value_or(0.0)) << "a field the user did not touch is the new default";
    EXPECT_EQ(0.1, width.rate.value_or(0.0));
}

TEST_F(ScrubSetTest, setEntryAddsAnEntryTheTypeLacksAndOneEndOfTheRangeStaysOneEnd) {
    set_.fromText(kDefaults);
    curvy::ScrubTemplate fields = withKey('X');
    fields.hasRange = true;
    fields.low = -100.0;
    EXPECT_EQ("", set_.setEntry("circle", "cx", fields, {"key", "low"}));
    EXPECT_EQ("RX", keys(set_, "circle"));
    curvy::ScrubTemplate high;
    high.hasRange = true;
    high.high = 100.0;
    EXPECT_EQ("", set_.setEntry("circle", "cx", high, {"high"}));
    const std::string saved = set_.overridesToText();
    EXPECT_NE(std::string::npos, saved.find("range: [-100, 100]")) << saved;

    curvy::ScrubSet again(jitnodes::NodeRegistry::instance());
    again.fromText(kDefaults);
    again.overridesFromText(saved);
    EXPECT_TRUE(again.problems().empty()) << problemsText(again) << saved;
    EXPECT_EQ(saved, again.overridesToText());
}

TEST_F(ScrubSetTest, setEntryRefusesWhatWouldBeAnErrorAndChangesNothing) {
    set_.fromText(kDefaults);
    const std::string before = set_.overridesToText();
    EXPECT_NE("", set_.setEntry("noSuchNode", "x", withKey('Q'), {"key"}));
    EXPECT_NE("", set_.setEntry("circle", "girth", withKey('G'), {"key"}));
    EXPECT_NE("", set_.setEntry("curvyStroke", "width", withKey('w'), {"key"})) << "a key is a capital letter or digit";
    const std::string twin = set_.setEntry("curvyStroke", "width", withKey('O'), {"key"});
    EXPECT_NE(std::string::npos, twin.find("the key O")) << twin;
    curvy::ScrubTemplate rate;
    rate.rate = 0.0;
    EXPECT_NE("", set_.setEntry("curvyStroke", "width", rate, {"rate"}));
    curvy::ScrubTemplate range;
    range.hasRange = true;
    range.low = 50.0;
    EXPECT_NE("", set_.setEntry("curvyStroke", "width", range, {"low"})) << "low 50 above the shipped high 40";
    EXPECT_EQ(before, set_.overridesToText());
    EXPECT_FALSE(set_.hasOverrides());
    EXPECT_EQ("OHW", keys(set_, "curvyStroke"));
}

TEST_F(ScrubSetTest, removeAndResetPutEntriesBack) {
    set_.fromText(kDefaults);
    EXPECT_EQ("", set_.removeEntry("curvyStroke", "color_hue"));
    EXPECT_EQ("OW", keys(set_, "curvyStroke"));
    EXPECT_NE("", set_.removeEntry("curvyStroke", "color_hue")) << "gone already";
    EXPECT_EQ("", set_.setEntry("curvyStroke", "miter", withKey('M'), {"key"}));
    EXPECT_EQ("", set_.setEntry("curvyStroke", "width", withKey('T'), {"key"}));
    EXPECT_EQ("OTM", keys(set_, "curvyStroke"));

    set_.resetEntry("curvyStroke", "width");
    EXPECT_EQ("OWM", keys(set_, "curvyStroke"));
    set_.resetEntry("curvyStroke", "miter");
    EXPECT_EQ("OW", keys(set_, "curvyStroke")) << "an entry the user added goes away";
    set_.resetEntry("curvyStroke", "color_hue");
    EXPECT_EQ("OHW", keys(set_, "curvyStroke")) << "back in its shipped place";
    EXPECT_FALSE(set_.hasOverrides());

    EXPECT_EQ("", set_.removeEntry("circle", "radius"));
    EXPECT_EQ("", set_.setEntry("curvyStroke", "width", withKey('T'), {"key"}));
    set_.resetType("circle");
    EXPECT_EQ("R", keys(set_, "circle"));
    EXPECT_TRUE(set_.isOverridden("curvyStroke"));
    set_.resetAll();
    EXPECT_FALSE(set_.hasOverrides());
    EXPECT_EQ("OHW", keys(set_, "curvyStroke"));
}

TEST_F(ScrubSetTest, setTypeEntriesStoresTheShippedListAsNoOverride) {
    set_.fromText(kDefaults);
    const std::vector<curvy::ScrubTemplate> shipped = *set_.entries("curvyStroke");
    EXPECT_EQ("", set_.setTypeEntries("curvyStroke", shipped));
    EXPECT_FALSE(set_.hasOverrides());
}

TEST_F(ScrubSetTest, setTypeEntriesStoresChangesInOrderByIdSoDefaultsShowThrough) {
    set_.fromText(kDefaults);
    std::vector<curvy::ScrubTemplate> entries = *set_.entries("curvyStroke");
    entries[2].key = 'T';
    entries.erase(entries.begin() + 1);
    curvy::ScrubTemplate miter;
    miter.key = 'M';
    miter.param = "miter";
    entries.push_back(miter);
    EXPECT_EQ("", set_.setTypeEntries("curvyStroke", entries));
    EXPECT_EQ("OTM", keys(set_, "curvyStroke"));
    const std::string text = set_.overridesToText();
    EXPECT_EQ(std::string::npos, text.find("\"curvyStroke\": [")) << text;
    EXPECT_NE(std::string::npos, text.find("width")) << text;
    EXPECT_EQ(std::string::npos, text.find("0.08")) << "only the key of width is stored: " << text;

    set_.fromText(R"({ version: 1, types: {
        curvyStroke: [ { key: "O", param: "opacity", name: "Opacity", rate: 0.004 }, { key: "H", group: "color", channel: "hue" },
                       { key: "W", param: "width", name: "Width", range: [0.5, 40], rate: 0.5 } ] } })");
    EXPECT_EQ(0.5, (*set_.entries("curvyStroke"))[1].rate.value_or(0.0)) << "a changed default shows through";
}

TEST_F(ScrubSetTest, setTypeEntriesStoresAReorderOrAClearedFieldAsAList) {
    set_.fromText(kDefaults);
    std::vector<curvy::ScrubTemplate> entries = *set_.entries("curvyStroke");
    std::swap(entries[0], entries[2]);
    EXPECT_EQ("", set_.setTypeEntries("curvyStroke", entries));
    EXPECT_EQ("WHO", keys(set_, "curvyStroke"));
    EXPECT_NE(std::string::npos, set_.overridesToText().find("\"curvyStroke\": [")) << set_.overridesToText();

    set_.resetAll();
    entries = *set_.entries("curvyStroke");
    entries[0].name.reset();
    EXPECT_EQ("", set_.setTypeEntries("curvyStroke", entries));
    EXPECT_FALSE((*set_.entries("curvyStroke"))[0].name.has_value()) << "the name falls back to the parameter's";
}

TEST_F(ScrubSetTest, differencesSayPerChangedTypeWhatChanged) {
    set_.fromText(kDefaults);
    EXPECT_TRUE(set_.differences().empty());
    curvy::ScrubTemplate fields;
    fields.key = 'K';
    ASSERT_EQ("", set_.setEntry("curvyStroke", "width", fields, {"key"}));
    ASSERT_EQ(1u, set_.differences().size());
    EXPECT_EQ("curvyStroke", set_.differences()[0].type);
    EXPECT_EQ("1 entry changed", set_.differences()[0].summary);
    EXPECT_EQ("curvyStroke: width key W becomes K", set_.differences()[0].detail);
    fields.name = std::string("Thickness");
    ASSERT_EQ("", set_.setEntry("curvyStroke", "width", fields, {"key", "name"}));
    EXPECT_EQ("curvyStroke: width key W becomes K, and more", set_.differences()[0].detail);

    set_.resetAll();
    ASSERT_EQ("", set_.removeEntry("curvyStroke", "opacity"));
    fields = curvy::ScrubTemplate();
    fields.key = 'M';
    ASSERT_EQ("", set_.setEntry("curvyStroke", "miter", fields, {"key"}));
    EXPECT_EQ("1 entry added, 1 entry removed", set_.differences()[0].summary);
    EXPECT_EQ("curvyStroke: opacity removed; added miter (M)", set_.differences()[0].detail);

    set_.resetAll();
    std::vector<curvy::ScrubTemplate> entries = *set_.entries("curvyStroke");
    std::swap(entries[0], entries[2]);
    ASSERT_EQ("", set_.setTypeEntries("curvyStroke", entries));
    EXPECT_EQ("reordered", set_.differences()[0].summary);
    EXPECT_EQ("curvyStroke: order changed", set_.differences()[0].detail);

    set_.overridesFromText(file("curvyStroke: { width: { key: \"W\" } }"));
    ASSERT_EQ(1u, set_.differences().size());
    EXPECT_EQ("as shipped", set_.differences()[0].summary) << "an override that changes nothing is still listed, so it can be reset";
}

TEST_F(ScrubSetTest, aScrubFileIsExportedAndImportedAndABrokenOneChangesNothing) {
    set_.fromText(kDefaults);
    curvy::ScrubTemplate fields;
    fields.key = 'K';
    ASSERT_EQ("", set_.setEntry("curvyStroke", "width", fields, {"key"}));
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyTests_scrubSet.json5";
    EXPECT_EQ("", set_.exportOverrides(file.u8string()));
    set_.resetAll();
    EXPECT_EQ("", set_.importOverrides(file.u8string()));
    EXPECT_EQ("OHK", keys(set_, "curvyStroke"));
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "[1, 2]";
    }
    EXPECT_NE(std::string::npos, set_.importOverrides(file.u8string()).find("is not a scrub file"));
    EXPECT_EQ("OHK", keys(set_, "curvyStroke"));
    std::filesystem::remove(file);
    EXPECT_EQ("cannot read " + file.u8string(), set_.importOverrides(file.u8string()));
    EXPECT_EQ("no file named", set_.exportOverrides(""));
}

TEST_F(ScrubSetTest, setTypeEntriesRefusesAnErrorAndChangesNothing) {
    set_.fromText(kDefaults);
    std::vector<curvy::ScrubTemplate> entries = *set_.entries("curvyStroke");
    entries[2].key = 'O';
    EXPECT_NE("", set_.setTypeEntries("curvyStroke", entries));
    EXPECT_EQ("OHW", keys(set_, "curvyStroke"));
    EXPECT_FALSE(set_.hasOverrides());
    EXPECT_NE("", set_.setTypeEntries("noSuchType", entries));
}

TEST_F(ScrubSetTest, availableIdsListWhatTheTypeCouldStillScrub) {
    set_.fromText(kDefaults);
    const std::vector<std::string> ids = set_.availableIds("curvyStroke");
    const auto has = [&ids](const std::string& id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    EXPECT_TRUE(has("miter"));
    EXPECT_TRUE(has("alpha"));
    EXPECT_TRUE(has("color_saturation"));
    EXPECT_FALSE(has("width")) << "in use";
    EXPECT_FALSE(has("color_hue")) << "in use";
    EXPECT_FALSE(has("r")) << "a colour's r is scrubbed through its hue, saturation and brightness";
    EXPECT_TRUE(set_.availableIds("noSuchType").empty());
}

TEST_F(ScrubSetTest, toTextReadsBackAsTheSameEntries) {
    set_.fromText(kDefaults);
    EXPECT_EQ("", set_.setEntry("curvyStroke", "width", withKey('T'), {"key"}));
    curvy::ScrubSet copy(jitnodes::NodeRegistry::instance());
    copy.fromText(set_.toText());
    EXPECT_EQ("OHT", keys(copy, "curvyStroke"));
    EXPECT_EQ("R", keys(copy, "circle"));
    EXPECT_EQ(0.08, (*copy.entries("curvyStroke"))[2].rate.value_or(0.0));
    EXPECT_TRUE(copy.problems().empty()) << problemsText(copy);
}
