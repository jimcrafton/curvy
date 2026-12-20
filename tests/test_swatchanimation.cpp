#include "curvy/document/sketchdocument.h"

#include "curvy/document/scrubtags.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/scrubset.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

// AN-23: keys or an expression on a channel of a colour row tied to a swatch untie it (with a hint) in the same undo step, by every path;
// tying an animated row clears its animation only when asked to.
namespace {
    class SwatchAnimationTest : public ::testing::Test {
    protected:
        SwatchAnimationTest() {
            const curvy::NodeRef layer = document.addLayer();
            fill = document.addCircle(layer, 0.0f, 0.0f, 5.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            document.setSwatchLinked(0, kRed, true);
            link = document.palettes()[0].swatches[kRed].link;
            document.tieSwatch(fill, "color", link, false);
            document.onSwatchUntied.add([this](curvy::GraphDocument&, const std::string& message) {
                hints.push_back(message);
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }

        bool tied() {
            const std::vector<std::string>& tags = document.node(fill).tags();
            return std::any_of(tags.begin(), tags.end(), [](const std::string& tag) { return tag.rfind("swatch:", 0) == 0; });
        }

        // The edit was one undo step that untied the row and said so; undo gives the tie back without the animation.
        void expectUntiedInOneStep() {
            EXPECT_FALSE(tied());
            ASSERT_EQ(hints.size(), 1u);
            EXPECT_NE(hints[0].find(document.node(fill).name() + "'s color"), std::string::npos) << hints[0];
            EXPECT_NE(hints[0].find("swatch"), std::string::npos);
            document.undoStack().undo();
            EXPECT_TRUE(tied());
            EXPECT_FALSE(document.node(fill).isAnimated("r"));
            EXPECT_FALSE(document.node(fill).isAnimated("g"));
            document.undoStack().redo();
            EXPECT_FALSE(tied());
        }

        static constexpr std::size_t kRed = 5;
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        curvy::NodeRef fill;
        std::uint32_t link = 0;
        std::vector<std::string> hints;
    };
}

TEST_F(SwatchAnimationTest, tyingSetsTheSwatchsColourAsPlainValuesInOneStepEvenWithAutoKey) {
    EXPECT_TRUE(tied());
    EXPECT_FLOAT_EQ(document.node(fill).getFloat("r"), document.palettes()[0].swatches[kRed].r);
    EXPECT_EQ(document.undoStack().undoDescription(), "Tie Swatch");
    document.undoStack().undo();
    EXPECT_FALSE(tied());
    EXPECT_FLOAT_EQ(document.node(fill).getFloat("r"), 1.0f);

    document.setAutoKey(true);
    document.setTime(1.0);
    document.tieSwatch(fill, "color", link, false);
    EXPECT_TRUE(tied());
    EXPECT_FALSE(document.node(fill).isAnimated("r")) << "a tie is never keys";
    EXPECT_TRUE(hints.empty());
}

TEST_F(SwatchAnimationTest, anExpressionOnAChannelUntiesTheRow) {
    EXPECT_EQ(document.setGraphExpression(fill, "g", "sin(time) * 0.5 + 0.5"), "");
    EXPECT_EQ(document.undoStack().undoDescription(), "Set Expression");
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, aKeyFromTheKeyButtonUntiesTheRow) {
    document.setGraphKey(fill, "b", 0.25f);
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, theKeyDiamondUntiesTheRow) {
    document.toggleGraphKey(fill, "r");
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, keyingSeveralParametersAtOnceUntiesTheRow) {
    EXPECT_EQ(document.keyGraphParams({{fill, "r"}, {fill, "g"}, {fill, "b"}}, "Key"), 3u);
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, anEditWithAutoKeyOnUntiesTheRow) {
    document.setAutoKey(true);
    document.setTime(0.5);
    document.setGraphParam(fill, "r", 0.3f);
    EXPECT_TRUE(document.node(fill).isAnimated("r"));
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, keysOnAnAnimationLayerUntieTheRow) {
    const std::uint32_t walk = document.addAnimLayer("Walk", jitnodes::AnimLayerMode::add);
    document.setActiveAnimLayer(walk);
    hints.clear();
    document.setGraphKey(fill, "g", 0.75f);
    EXPECT_FALSE(document.node(fill).layerKeyframes("g", walk).empty());
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, theScrubChipWithAutoKeyUntiesTheRowAndSaysSo) {
    curvy::ScrubSet scrubs(jitnodes::NodeRegistry::instance());   // what the editor gives its document
    ASSERT_TRUE(scrubs.load((curvy::executableDirectory() / "Resources" / "scrubs.json5").u8string()));
    document.setScrubTypes(scrubs.shared());
    document.setAutoKey(true);
    document.setTime(0.5);
    const std::vector<curvy::ScrubEntry> entries = curvy::scrubEntriesOf(document, fill);
    const auto hue = std::find_if(entries.begin(), entries.end(), [](const curvy::ScrubEntry& e) { return e.key == 'H'; });
    ASSERT_NE(hue, entries.end());
    document.setScrubValue(*hue, 240.0);
    EXPECT_TRUE(document.node(fill).isAnimated("b"));
    expectUntiedInOneStep();
}

TEST_F(SwatchAnimationTest, anEditThatAnimatesNothingLeavesTheTie) {
    document.setGraphParam(fill, "opacity", 0.5f);
    EXPECT_TRUE(tied());
    document.setGraphKey(fill, "opacity", 0.4f);   // another row's animation
    EXPECT_TRUE(tied());
    EXPECT_TRUE(hints.empty());
}

TEST_F(SwatchAnimationTest, tyingAnAnimatedRowIsRefusedUnlessTheAnimationIsCleared) {
    document.setGraphExpression(fill, "g", "0.5");
    document.setGraphKey(fill, "r", 0.2f);
    const std::size_t depth = document.undoStack().depth();
    try {
        document.tieSwatch(fill, "color", link, false);
        FAIL() << "an animated row is not tied without clearing";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("keys or an expression"), std::string::npos) << error.what();
    }
    EXPECT_EQ(document.undoStack().depth(), depth);
    EXPECT_FALSE(tied());

    document.tieSwatch(fill, "color", link, true);
    EXPECT_TRUE(tied());
    EXPECT_FALSE(document.node(fill).isAnimated("r"));
    EXPECT_FALSE(document.node(fill).isAnimated("g"));
    EXPECT_FLOAT_EQ(document.node(fill).getFloat("g"), document.palettes()[0].swatches[kRed].g);
    EXPECT_EQ(document.undoStack().undoDescription(), "Clear Animation and Tie Swatch");
    document.undoStack().undo();
    EXPECT_FALSE(tied());
    EXPECT_TRUE(document.node(fill).isAnimated("r"));
    EXPECT_EQ(document.node(fill).expression("g"), "0.5");
}

TEST_F(SwatchAnimationTest, animationOnALockedLayerIsNotClearedByATie) {
    const std::uint32_t walk = document.addAnimLayer("Walk", jitnodes::AnimLayerMode::add);
    document.setActiveAnimLayer(walk);
    document.setGraphKey(fill, "g", 0.75f);
    document.setAnimLayerLocked(walk, true);
    try {
        document.tieSwatch(fill, "color", link, true);
        FAIL() << "a locked layer's keys stay";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("locked animation layer Walk"), std::string::npos) << error.what();
    }
    EXPECT_FALSE(document.node(fill).layerKeyframes("g", walk).empty());
}

TEST_F(SwatchAnimationTest, aTieNeedsALinkedSwatchAndAColourRow) {
    EXPECT_THROW(document.tieSwatch(fill, "color", 999, false), std::runtime_error);
    EXPECT_THROW(document.tieSwatch(fill, "nothing", link, false), std::runtime_error);
}

TEST_F(SwatchAnimationTest, pythonUntiesByItsKeyAndExpressionCallsAndTiesOnlyWhenAskedToClear) {
    const std::string setup = "f = doc.layers[0].items[0].network.node('" + document.node(fill).name() + "')\n";
    auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(setup + code, &document); };

    curvy::ScriptResult result = run("doc.set_expression(f, 'r', 'fit(time, 0, 1, 0, 1)')");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_FALSE(tied());
    ASSERT_EQ(hints.size(), 1u);

    result = run("try:\n    doc.tie_swatch(f, 'color', 0, 5)\nexcept RuntimeError as e:\n    print('refused:', 'keys or an expression' in str(e))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "refused: True\n");
    EXPECT_FALSE(tied());

    result = run("doc.tie_swatch(f, 'color', 0, 5, clear_animation=True)\nprint(doc.animated_layers(f, 'r'))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[]\n");
    EXPECT_TRUE(tied());

    result = run("doc.set_key(f, 'g', 0.1)");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_FALSE(tied());
    EXPECT_EQ(hints.size(), 2u);

    result = run("try:\n    doc.tie_swatch(f, 'color', 0, 0)\nexcept RuntimeError as e:\n    print(str(e))\n"
                 "try:\n    doc.set_expression(f, 'r', '1 +')\nexcept RuntimeError as e:\n    print('bad expression')");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "the swatch is not linked: only a linked swatch can be tied to\nbad expression\n");
}
