#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

    using curvy::NodeRef;
    using jitnodes::AnimLayerMode;
    using Part = curvy::SketchDocument::TransformPart;

    // AN-18: animation layers in the document. Layer A holds circle c (at 100, 50) with a local transform whose tx is 10, sx 2, ty 0.
    class AnimLayersTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Layers", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
            circle_ = document_.addCircle(layer_, 100.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            document_.setShapeTransform(circle_, {{"tx", 10.0f}, {"sx", 2.0f}});
            xform_ = document_.itemTransform(circle_);
            document_.onLayerRefused += [this](curvy::GraphDocument&, const std::string& why) {
                refusals_.push_back(why);
                return newui::SyncReturn::Handled;
            };
        }

        jitnodes::Network& net() { return document_.networkOf(xform_.scope); }
        float value(const char* name, double t) { return net().paramValueAt(xform_.id, name, t); }
        float value(const char* name) { return net().paramValue(xform_.id, name); }
        const std::vector<jitnodes::Keyframe>& layerKeys(const char* name, std::uint32_t layer) {
            return document_.node(xform_).layerKeyframes(name, layer);
        }
        void key(std::uint32_t layer, const char* name, std::vector<std::pair<double, float>> keys) {
            std::vector<jitnodes::Keyframe> made;
            for (const auto& [time, v] : keys) {
                made.push_back({time, v, jitnodes::KeyInterp::linear});
            }
            if (layer == 0) {
                document_.node(xform_).setKeyframes(name, made);
            } else {
                document_.node(xform_).setLayerKeyframes(name, layer, made);
            }
            net().markDirty(xform_.id);
        }
        // Adds a layer, makes it active and turns auto-key on, so every write keys it.
        std::uint32_t autoKeyLayer(const std::string& name, AnimLayerMode mode) {
            const std::uint32_t id = document_.addAnimLayer(name, mode);
            document_.setActiveAnimLayer(id);
            document_.setAutoKey(true);
            return id;
        }
        // The circle's points as its transform node draws them at time t.
        std::vector<std::pair<float, float>> points(const NodeRef& item, double t) {
            document_.setTime(t);
            const jitnodes::GeometryHandle geometry = document_.cook(document_.itemTransform(item));
            std::vector<std::pair<float, float>> out;
            for (std::size_t i = 0; i < geometry->pointCount(); i += 7) {
                out.emplace_back(geometry->x()[i], geometry->y()[i]);
            }
            return out;
        }
        void expectSamePoints(const std::vector<std::pair<float, float>>& a, const std::vector<std::pair<float, float>>& b, double t) {
            ASSERT_EQ(a.size(), b.size());
            for (std::size_t i = 0; i < a.size(); ++i) {
                EXPECT_NEAR(a[i].first, b[i].first, 0.02f) << "at " << t;
                EXPECT_NEAR(a[i].second, b[i].second, 0.02f) << "at " << t;
            }
        }
        // The box an item draws on the page at time t (with every group above it).
        std::array<double, 4> box(const NodeRef& item, double t) {
            document_.setTime(t);
            std::array<double, 4> b{};
            EXPECT_TRUE(curvy::SketchDocument::copiedItemsBounds(document_.copyItems({item}), b[0], b[1], b[2], b[3]));
            return b;
        }
        void expectSameBox(const std::array<double, 4>& a, const std::array<double, 4>& b, double t) {
            for (std::size_t i = 0; i < 4; ++i) {
                EXPECT_NEAR(a[i], b[i], 0.02) << "side " << i << " at " << t;
            }
        }
        std::string lastStep() { return document_.undoStack().undoDescription(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_, circle_, xform_;
        std::vector<std::string> refusals_;
    };

    const double kTimes[] = {0.0, 0.25, 0.5, 0.75, 1.0, 1.5};

}

TEST_F(AnimLayersTest, eachTableEditIsOneUndoStep) {
    const std::size_t depth = document_.undoStack().depth();
    const std::uint32_t walk = document_.addAnimLayer("Walk");
    EXPECT_EQ(lastStep(), "Add Animation Layer");
    const std::uint32_t hop = document_.addAnimLayer("Hop", AnimLayerMode::replace);
    document_.renameAnimLayer(walk, "Run");
    EXPECT_EQ(lastStep(), "Rename Layer Walk");
    document_.moveAnimLayer(hop, 0);
    EXPECT_EQ(document_.animLayers()[0].id, hop);
    document_.setActiveAnimLayer(walk);
    EXPECT_EQ(lastStep(), "Set Active Layer Run");
    document_.setAnimLayerMode(walk, AnimLayerMode::multiply);
    document_.setAnimLayerWeight(walk, 0.5f);
    document_.keyAnimLayerWeight(walk, 0.25f);
    EXPECT_EQ(document_.findAnimLayer(walk)->weightKeys.size(), 1u);
    document_.setAnimLayerMuted(walk, true);
    document_.setAnimLayerSolo(hop, true);
    document_.setAnimLayerLocked(hop, true);
    document_.removeAnimLayer(hop);
    EXPECT_EQ(lastStep(), "Delete Layer Hop");
    EXPECT_EQ(document_.undoStack().depth(), depth + 12);

    // Back one step at a time, each undoing exactly its own change.
    document_.undoStack().undo();
    ASSERT_NE(document_.findAnimLayer(hop), nullptr);
    EXPECT_TRUE(document_.findAnimLayer(hop)->locked);
    document_.undoStack().undo();
    EXPECT_FALSE(document_.findAnimLayer(hop)->locked);
    document_.undoStack().undo();
    EXPECT_FALSE(document_.findAnimLayer(hop)->solo);
    document_.undoStack().undo();
    EXPECT_FALSE(document_.findAnimLayer(walk)->muted);
    document_.undoStack().undo();
    EXPECT_TRUE(document_.findAnimLayer(walk)->weightKeys.empty());
    document_.undoStack().undo();
    EXPECT_FLOAT_EQ(document_.findAnimLayer(walk)->weight, 1.0f);
    document_.undoStack().undo();
    EXPECT_EQ(document_.findAnimLayer(walk)->mode, AnimLayerMode::automatic);
    document_.undoStack().undo();
    EXPECT_EQ(document_.activeAnimLayer(), 0u);
    document_.undoStack().undo();
    EXPECT_EQ(document_.animLayers()[0].id, walk);
    document_.undoStack().undo();
    EXPECT_EQ(document_.findAnimLayer(walk)->name, "Walk");
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_TRUE(document_.animLayers().empty());
    EXPECT_EQ(document_.undoStack().depth(), depth);

    for (int i = 0; i < 12; ++i) {
        document_.undoStack().redo();
    }
    EXPECT_EQ(document_.animLayers().size(), 1u);
    EXPECT_EQ(document_.findAnimLayer(walk)->name, "Run");
    EXPECT_EQ(document_.activeAnimLayer(), walk);
}

TEST_F(AnimLayersTest, removingTheActiveLayerMakesTheBaseActiveAndAnUnknownIdThrows) {
    const std::uint32_t walk = autoKeyLayer("Walk", AnimLayerMode::add);
    document_.setGraphParam(xform_, "tx", 30.0f);
    document_.removeAnimLayer(walk);
    EXPECT_EQ(document_.activeAnimLayer(), 0u);
    EXPECT_NEAR(value("tx"), 10.0f, 1e-4f) << "its animation went with it";
    EXPECT_THROW(document_.setAnimLayerMuted(walk, true), std::runtime_error);
    EXPECT_THROW(document_.setActiveAnimLayer(99), std::runtime_error);
}

TEST_F(AnimLayersTest, aWriteKeysTheActiveLayerSoTheParameterShowsTheValueInEveryMode) {
    struct Case {
        AnimLayerMode mode;
        const char* param;
        float wanted;
        float layerValue;
    };
    const Case cases[] = {
        {AnimLayerMode::automatic, "tx", 25.0f, 15.0f},   // tx adds
        {AnimLayerMode::automatic, "sx", 3.0f, 1.5f},     // sx multiplies
        {AnimLayerMode::add, "tx", 25.0f, 15.0f},
        {AnimLayerMode::subtract, "tx", 25.0f, -15.0f},
        {AnimLayerMode::multiply, "tx", 25.0f, 2.5f},
        {AnimLayerMode::divide, "tx", 25.0f, 0.4f},
        {AnimLayerMode::replace, "tx", 25.0f, 25.0f},
        {AnimLayerMode::min, "tx", 4.0f, 4.0f},
        {AnimLayerMode::max, "tx", 25.0f, 25.0f},
    };
    for (const Case& c : cases) {
        const std::uint32_t layer = autoKeyLayer("L", c.mode);
        document_.setGraphParam(xform_, c.param, c.wanted);
        EXPECT_NEAR(value(c.param), c.wanted, 1e-4f) << jitnodes::animLayerModeName(c.mode) << " " << c.param;
        ASSERT_EQ(layerKeys(c.param, layer).size(), 1u) << "a write on a layer is always a key";
        EXPECT_NEAR(layerKeys(c.param, layer)[0].value, c.layerValue, 1e-4f) << jitnodes::animLayerModeName(c.mode);
        EXPECT_NEAR(document_.node(xform_).baseFloat("tx"), 10.0f, 1e-4f) << "the base is left as it was";
        document_.removeAnimLayer(layer);
    }
    EXPECT_TRUE(refusals_.empty());
}

TEST_F(AnimLayersTest, aPlainEditOfAParameterTheActiveLayerDoesNotAnimateChangesTheBase) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    document_.setActiveAnimLayer(walk);
    document_.setGraphParam(xform_, "tx", 25.0f);
    EXPECT_NEAR(value("tx"), 25.0f, 1e-4f);
    EXPECT_NEAR(document_.node(xform_).baseFloat("tx"), 25.0f, 1e-4f) << "the base's plain value, as with no layers";
    EXPECT_TRUE(layerKeys("tx", walk).empty());
    EXPECT_TRUE(document_.node(xform_).keyframes("tx").empty());

    // A keyed base takes a key, by the base's own rule.
    key(0, "ty", {{0.0, 0.0f}, {1.0, 10.0f}});
    document_.setTime(0.5);
    document_.setGraphParam(xform_, "ty", 40.0f);
    EXPECT_EQ(document_.node(xform_).keyframes("ty").size(), 3u);
    EXPECT_NEAR(value("ty"), 40.0f, 1e-4f);
    EXPECT_TRUE(layerKeys("ty", walk).empty());

    // A locked active layer takes no keys, but a plain edit that goes to the base is not its business.
    document_.setAnimLayerLocked(walk, true);
    document_.setGraphParam(xform_, "tx", 30.0f);
    EXPECT_NEAR(document_.node(xform_).baseFloat("tx"), 30.0f, 1e-4f);
    EXPECT_TRUE(refusals_.empty());
}

TEST_F(AnimLayersTest, aPlainEditOfAParameterTheActiveLayerAnimatesKeysThatLayer) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    document_.setActiveAnimLayer(walk);
    key(walk, "tx", {{0.0, 0.0f}});
    document_.setTime(0.5);
    document_.setGraphParam(xform_, "tx", 25.0f);
    ASSERT_EQ(layerKeys("tx", walk).size(), 2u);
    EXPECT_NEAR(layerKeys("tx", walk)[1].value, 15.0f, 1e-4f);
    EXPECT_NEAR(document_.node(xform_).baseFloat("tx"), 10.0f, 1e-4f) << "the base stays";

    // An expression on the layer counts as animation there too: the write replaces it with a key.
    document_.node(xform_).setLayerExpression("ty", walk, "2");
    document_.setGraphParam(xform_, "ty", 7.0f);
    EXPECT_TRUE(document_.node(xform_).layerExpression("ty", walk).empty());
    ASSERT_EQ(layerKeys("ty", walk).size(), 1u);
    EXPECT_NEAR(value("ty"), 7.0f, 1e-4f);

    // Refusals apply where the write goes to the layer, and nothing is written.
    document_.setAnimLayerWeight(walk, 0.0f);
    refusals_.clear();
    EXPECT_THROW(document_.setGraphParam(xform_, "tx", 40.0f), curvy::LayerRefusal);
    ASSERT_EQ(refusals_.size(), 1u);
    EXPECT_NE(refusals_[0].find("on layer 'Walk'"), std::string::npos) << refusals_[0];
    document_.setAnimLayerWeight(walk, 1.0f);
    document_.setAnimLayerLocked(walk, true);
    EXPECT_THROW(document_.setGraphParam(xform_, "tx", 40.0f), curvy::LayerRefusal);
    EXPECT_EQ(layerKeys("tx", walk).size(), 2u);
    EXPECT_NEAR(value("tx"), 25.0f, 1e-4f);
}

TEST_F(AnimLayersTest, autoKeyAndExplicitKeysAlwaysKeyTheActiveLayer) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    document_.setActiveAnimLayer(walk);
    document_.setGraphKey(xform_, "tx", 25.0f);
    ASSERT_EQ(layerKeys("tx", walk).size(), 1u) << "an explicit key goes to the layer though it did not animate tx";
    EXPECT_NEAR(layerKeys("tx", walk)[0].value, 15.0f, 1e-4f);

    document_.keyGraphParams({{xform_, "ty"}}, "Key");
    EXPECT_EQ(layerKeys("ty", walk).size(), 1u) << "the Key button and key commands too";
    EXPECT_EQ(document_.keyTransforms({circle_}), 1u);
    EXPECT_FALSE(layerKeys("rot", walk).empty());
    EXPECT_TRUE(document_.node(xform_).keyframes("rot").empty());

    document_.setAutoKey(true);
    document_.setGraphParam(xform_, "skew", 5.0f);
    ASSERT_EQ(layerKeys("skew", walk).size(), 1u) << "with auto-key on a plain edit keys the layer";
    EXPECT_NEAR(document_.node(xform_).baseFloat("skew"), 0.0f, 1e-4f);
    EXPECT_TRUE(document_.node(xform_).keyframes("skew").empty());

    // A key on a layer that cannot take it is refused.
    document_.setAnimLayerMuted(walk, true);
    refusals_.clear();
    const std::vector<jitnodes::Keyframe> before = layerKeys("sy", walk);
    document_.setTime(0.5);
    EXPECT_THROW(document_.setGraphKey(xform_, "sy", 3.0f), curvy::LayerRefusal);
    EXPECT_EQ(refusals_.size(), 1u);
    EXPECT_EQ(layerKeys("sy", walk).size(), before.size());
}

TEST_F(AnimLayersTest, aMultiValueEditDecidesWhereEachParameterGoes) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    document_.setActiveAnimLayer(walk);
    key(walk, "tx", {{0.0, 0.0f}});
    document_.transformItems({circle_}, jitnodes::Matrix2D::translation(5.0, 8.0), "Move");
    EXPECT_NEAR(value("tx"), 15.0f, 1e-3f);
    EXPECT_NEAR(value("ty"), 8.0f, 1e-3f);
    ASSERT_EQ(layerKeys("tx", walk).size(), 1u);
    EXPECT_NEAR(layerKeys("tx", walk)[0].value, 5.0f, 1e-3f) << "tx is animated on Walk: keyed there";
    EXPECT_TRUE(layerKeys("ty", walk).empty());
    EXPECT_NEAR(document_.node(xform_).baseFloat("ty"), 8.0f, 1e-3f) << "ty is not: the base's value";

    // A refusal of the layered one stops the whole edit before any write.
    document_.setAnimLayerLocked(walk, true);
    refusals_.clear();
    EXPECT_THROW(document_.setGraphFloats(xform_, {{"tx", 1.0f}, {"ty", 2.0f}}, "Set"), curvy::LayerRefusal);
    EXPECT_EQ(refusals_.size(), 1u);
    EXPECT_NEAR(value("tx"), 15.0f, 1e-3f);
    EXPECT_NEAR(value("ty"), 8.0f, 1e-3f);
}

TEST_F(AnimLayersTest, aLayerAtHalfWeightStoresWhatGivesTheValueThroughTheWeight) {
    const std::uint32_t layer = autoKeyLayer("Half", AnimLayerMode::add);
    document_.setAnimLayerWeight(layer, 0.5f);
    document_.setGraphParam(xform_, "tx", 20.0f);
    EXPECT_NEAR(value("tx"), 20.0f, 1e-4f);
    EXPECT_NEAR(layerKeys("tx", layer)[0].value, 20.0f, 1e-4f) << "10 + 0.5 x 20";
}

TEST_F(AnimLayersTest, refusalsWriteNothingAndAreReported) {
    const std::size_t depth = document_.undoStack().depth();
    const auto expectRefused = [&](const std::string& reason) {
        refusals_.clear();
        EXPECT_THROW(document_.setGraphParam(xform_, "tx", 25.0f), curvy::LayerRefusal);
        ASSERT_EQ(refusals_.size(), 1u);
        EXPECT_NE(refusals_[0].find(reason), std::string::npos) << refusals_[0];
        EXPECT_NEAR(value("tx"), 10.0f, 1e-4f);
        EXPECT_FALSE(document_.setGraphFloatLive(xform_, "tx", 25.0f)) << "a live write does not throw";
        EXPECT_NEAR(value("tx"), 10.0f, 1e-4f);
    };
    const std::uint32_t walk = autoKeyLayer("Walk", AnimLayerMode::add);
    const std::size_t steps = document_.undoStack().depth();

    document_.setAnimLayerLocked(walk, true);
    expectRefused("layer 'Walk': the layer is locked");
    document_.setAnimLayerLocked(walk, false);

    document_.setAnimLayerMuted(walk, true);
    expectRefused("the layer is muted");
    document_.setAnimLayerMuted(walk, false);

    document_.setAnimLayerWeight(walk, 0.0f);
    expectRefused("weight is 0");
    document_.setAnimLayerWeight(walk, 1.0f);

    const std::uint32_t other = document_.addAnimLayer("Other");
    document_.setAnimLayerSolo(other, true);
    expectRefused("another layer is soloed");
    document_.setAnimLayerSolo(other, false);

    document_.setAnimLayerMode(walk, AnimLayerMode::min);
    expectRefused("");   // Min cannot go above what is below
    document_.setAnimLayerMode(walk, AnimLayerMode::multiply);
    refusals_.clear();
    EXPECT_THROW(document_.setGraphParam(xform_, "ty", 5.0f), curvy::LayerRefusal) << "Multiply over 0";
    EXPECT_EQ(refusals_.size(), 1u);
    EXPECT_TRUE(layerKeys("tx", walk).empty());
    EXPECT_TRUE(layerKeys("ty", walk).empty());

    // A layer above that animates the parameter: the base cannot show what is written.
    document_.setAnimLayerMode(walk, AnimLayerMode::add);
    key(other, "tx", {{0.0, 0.0f}});
    document_.setActiveAnimLayer(0);
    expectRefused("layer 'Other' above it animates this parameter too");
    EXPECT_EQ(document_.undoStack().depth() - steps, 13u) << "only the table edits made steps, not the refused writes";
    EXPECT_GT(document_.undoStack().depth(), depth);
}

TEST_F(AnimLayersTest, theItemTransformSessionChecksEveryValueBeforeItWritesAny) {
    const std::uint32_t walk = autoKeyLayer("Walk", AnimLayerMode::add);
    document_.transformItems({circle_}, jitnodes::Matrix2D::translation(5.0, 0.0), "Move");
    EXPECT_NEAR(value("tx"), 15.0f, 1e-3f);
    ASSERT_EQ(layerKeys("tx", walk).size(), 1u) << "the drag keyed the active layer";
    EXPECT_NEAR(layerKeys("tx", walk)[0].value, 5.0f, 1e-3f);
    EXPECT_NEAR(document_.node(xform_).baseFloat("tx"), 10.0f, 1e-4f);

    document_.setAnimLayerMuted(walk, true);
    refusals_.clear();
    EXPECT_THROW(document_.transformItems({circle_}, jitnodes::Matrix2D::translation(5.0, 5.0), "Move"), std::runtime_error);
    EXPECT_FALSE(refusals_.empty());
    EXPECT_NEAR(value("ty"), 0.0f, 1e-4f);
    EXPECT_TRUE(layerKeys("ty", walk).empty());
}

TEST_F(AnimLayersTest, theScrubAndTheColourGoThroughTheActiveLayer) {
    using Kind = curvy::SketchDocument::LookKind;
    const std::uint32_t walk = autoKeyLayer("Walk", AnimLayerMode::add);
    document_.setShapesColor({circle_}, Kind::Fill, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    ASSERT_TRUE(document_.shapeColor(circle_, Kind::Fill).has_value());
    EXPECT_NEAR(document_.shapeColor(circle_, Kind::Fill)->g, 1.0f, 1e-4f);
    document_.setAnimLayerLocked(walk, true);
    const std::size_t depth = document_.undoStack().depth();
    EXPECT_THROW(document_.setShapesColor({circle_}, Kind::Fill, newui::Color(1.0f, 0.0f, 0.0f, 1.0f)), curvy::LayerRefusal);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    EXPECT_FALSE(document_.setShapesColorLive({circle_}, Kind::Fill, newui::Color(1.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_NEAR(document_.shapeColor(circle_, Kind::Fill)->r, 0.0f, 1e-4f) << "nothing was written";
    EXPECT_NEAR(document_.shapeColor(circle_, Kind::Fill)->g, 1.0f, 1e-4f);
}

TEST_F(AnimLayersTest, keyAndUnkeyWorkOnTheActiveLayerAndKeepWhatIsShown) {
    key(0, "tx", {{0.0, 10.0f}, {1.0, 30.0f}});
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    document_.setActiveAnimLayer(walk);
    document_.setTime(0.5);
    EXPECT_FALSE(document_.hasKeyAtTime(xform_, "tx"));
    document_.toggleGraphKey(xform_, "tx");
    ASSERT_EQ(layerKeys("tx", walk).size(), 1u);
    EXPECT_NEAR(layerKeys("tx", walk)[0].value, 0.0f, 1e-4f) << "an added key leaves the value as it was";
    EXPECT_TRUE(document_.hasKeyAtTime(xform_, "tx"));
    EXPECT_EQ(document_.node(xform_).keyframes("tx").size(), 2u) << "the base is untouched";
    document_.toggleGraphKey(xform_, "tx");
    EXPECT_TRUE(layerKeys("tx", walk).empty()) << "its last key takes the parameter off the layer";
    EXPECT_EQ(document_.node(xform_).keyframes("tx").size(), 2u);
}

TEST_F(AnimLayersTest, keyEditsNamedByKeyRefWorkOnTheirLayerAndALockedOneRefuses) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    key(walk, "tx", {{0.0, 0.0f}, {1.0, 10.0f}});
    key(0, "tx", {{0.0, 10.0f}});
    const curvy::KeyRef onWalk{xform_, "tx", 1.0, walk};
    const std::vector<curvy::KeyRef> moved = document_.retimeGraphKeys({onWalk}, 1.0, 1.0, 0.0, "Move Keys");
    ASSERT_EQ(moved.size(), 1u);
    EXPECT_DOUBLE_EQ(moved[0].time, 2.0);
    EXPECT_EQ(moved[0].layer, walk);
    EXPECT_DOUBLE_EQ(layerKeys("tx", walk)[1].time, 2.0);
    EXPECT_DOUBLE_EQ(document_.node(xform_).keyframes("tx")[0].time, 0.0) << "the base's key stays";

    const std::vector<curvy::KeyCopy> copied = document_.copyGraphKeys({moved[0]});
    ASSERT_EQ(copied.size(), 1u);
    EXPECT_EQ(copied[0].layer, walk);
    const std::vector<curvy::KeyRef> pasted = document_.pasteGraphKeys(copied, 3.0, "Paste Keys");
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_EQ(pasted[0].layer, walk);
    EXPECT_EQ(layerKeys("tx", walk).size(), 3u);

    document_.setAnimLayerLocked(walk, true);
    const std::size_t depth = document_.undoStack().depth();
    EXPECT_THROW(document_.deleteGraphKeys({moved[0]}, "Delete Keys"), curvy::LayerRefusal);
    EXPECT_THROW(document_.setGraphKeyInterp({moved[0]}, jitnodes::KeyInterp::constant, "Key Interpolation"), curvy::LayerRefusal);
    EXPECT_THROW(document_.setGraphExposure(xform_, "tx", 0, 2, 4.0f, true, "Expose", walk), curvy::LayerRefusal);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    EXPECT_EQ(layerKeys("tx", walk).size(), 3u);

    document_.setAnimLayerLocked(walk, false);
    EXPECT_EQ(document_.deleteGraphKeys({moved[0]}, "Delete Keys"), 1u);
    EXPECT_TRUE(document_.setGraphExposure(xform_, "tx", 0, 2, 4.0f, true, "Expose", walk));
    EXPECT_FLOAT_EQ(layerKeys("tx", walk)[0].value, 4.0f) << "exposure writes the layer's own values";
}

TEST_F(AnimLayersTest, zeroAndExtractBakeLayeredAnimationIntoTheBase) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    key(walk, "tx", {{0.0, 0.0f}, {1.0, 40.0f}});
    std::vector<std::vector<std::pair<float, float>>> before;
    for (const double t : kTimes) {
        before.push_back(points(circle_, t));
    }
    document_.setTime(0.5);

    const auto zeroed = document_.zeroTransforms({circle_}, Part::Move);
    EXPECT_EQ(zeroed.changed, 1u);
    EXPECT_TRUE(zeroed.refused.empty());
    EXPECT_TRUE(layerKeys("tx", walk).empty()) << "the layer's move was baked into the base";
    EXPECT_FALSE(document_.node(xform_).keyframes("tx").empty());
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSamePoints(points(circle_, kTimes[i]), before[i], kTimes[i]);
    }

    EXPECT_EQ(document_.extractOffsets({circle_}).changed, 1u);
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSamePoints(points(circle_, kTimes[i]), before[i], kTimes[i]);
    }
}

TEST_F(AnimLayersTest, zeroRefusesToBakeALockedLayer) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    key(walk, "tx", {{0.0, 0.0f}, {1.0, 40.0f}});
    document_.setAnimLayerLocked(walk, true);
    const auto zeroed = document_.zeroTransforms({circle_}, Part::Move);
    EXPECT_EQ(zeroed.changed, 0u);
    ASSERT_EQ(zeroed.refused.size(), 1u);
    EXPECT_NE(zeroed.refused[0].find("locked layer 'Walk'"), std::string::npos) << zeroed.refused[0];
    EXPECT_EQ(layerKeys("tx", walk).size(), 2u);
}

TEST_F(AnimLayersTest, groupAndUngroupKeepAnItemWithLayeredAnimation) {
    const std::uint32_t wiggle = document_.addAnimLayer("Wiggle", AnimLayerMode::add);
    const std::uint32_t grow = document_.addAnimLayer("Grow", AnimLayerMode::multiply);
    key(wiggle, "tx", {{0.0, 0.0f}, {0.5, 20.0f}, {1.0, 0.0f}});
    key(grow, "sx", {{0.0, 1.0f}, {1.0, 1.5f}});
    // A group turned and moved, so the item's values must be rewritten as it moves in and out.
    const NodeRef group = document_.addGroup(layer_, "G");
    document_.setObjectTransform(group, {{"rot", 30.0f}, {"tx", 15.0f}, {"sx", 0.5f}});
    std::vector<std::array<double, 4>> before;
    for (const double t : kTimes) {
        before.push_back(box(circle_, t));
    }
    EXPECT_GT(std::fabs(before[2][0] - before[0][0]), 5.0) << "the layers move the circle";
    document_.setTime(0.0);

    const std::vector<NodeRef> moved = document_.moveItemsInto({circle_}, group);
    ASSERT_EQ(moved.size(), 1u);
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSameBox(box(moved[0], kTimes[i]), before[i], kTimes[i]);
    }

    const std::vector<NodeRef> released = document_.ungroup(group);
    ASSERT_EQ(released.size(), 1u);
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSameBox(box(released[0], kTimes[i]), before[i], kTimes[i]);
    }

    // Undo puts the layers' animation back.
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_EQ(layerKeys("tx", wiggle).size(), 3u);
    EXPECT_EQ(layerKeys("sx", grow).size(), 2u);
}

TEST_F(AnimLayersTest, ungroupingAGroupAnimatedOnALayerKeepsItsItems) {
    const NodeRef group = document_.addGroup(layer_, "G");
    const NodeRef inner = document_.addCircle(group, 200.0f, 80.0f, 10.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
    document_.setShapeTransform(inner, {{"tx", 5.0f}});
    document_.setObjectTransform(group, {{"px", 200.0f}, {"py", 80.0f}});
    const NodeRef groupXform = document_.itemTransform(group);
    ASSERT_TRUE(groupXform.valid());
    const std::uint32_t spin = document_.addAnimLayer("Spin", AnimLayerMode::add);
    std::vector<jitnodes::Keyframe> turn{{0.0, 0.0f, jitnodes::KeyInterp::linear}, {1.0, 90.0f, jitnodes::KeyInterp::linear}};
    document_.node(groupXform).setLayerKeyframes("rot", spin, turn);
    document_.networkOf(groupXform.scope).markDirty(groupXform.id);
    std::vector<std::array<double, 4>> before;
    for (const double t : kTimes) {
        before.push_back(box(inner, t));
    }
    EXPECT_GT(std::fabs(before[2][1] - before[0][1]), 1.0) << "the group's turn on the layer moves the circle";
    document_.setTime(0.0);
    const std::vector<NodeRef> released = document_.ungroup(group);
    ASSERT_EQ(released.size(), 1u);
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSameBox(box(released[0], kTimes[i]), before[i], kTimes[i]);
    }
}

TEST_F(AnimLayersTest, mergingEachModeKeepsWhatIsShownAndRemovesTheLayer) {
    key(0, "tx", {{0.0, 10.0f}, {1.0, 20.0f}});
    const AnimLayerMode modes[] = {AnimLayerMode::automatic, AnimLayerMode::add, AnimLayerMode::subtract, AnimLayerMode::multiply,
                                   AnimLayerMode::divide, AnimLayerMode::replace, AnimLayerMode::min, AnimLayerMode::max};
    for (const AnimLayerMode mode : modes) {
        const std::uint32_t layer = document_.addAnimLayer("L", mode);
        key(layer, "tx", {{0.0, 2.0f}, {0.5, 15.0f}, {1.0, 4.0f}});
        document_.setAnimLayerWeight(layer, 0.75f);
        std::vector<float> shown;
        for (const double t : kTimes) {
            shown.push_back(value("tx", t));
        }
        const curvy::SketchDocument::MergeResult merged = document_.mergeAnimLayer(layer);
        EXPECT_EQ(lastStep(), "Merge Layer L");
        EXPECT_EQ(merged.into, 0u);
        EXPECT_EQ(merged.params, 1u);
        const bool additive = mode == AnimLayerMode::automatic || mode == AnimLayerMode::add || mode == AnimLayerMode::subtract;
        EXPECT_EQ(merged.everyFrame, additive ? 0u : 1u) << jitnodes::animLayerModeName(mode);
        EXPECT_EQ(document_.findAnimLayer(layer), nullptr);
        for (std::size_t i = 0; i < shown.size(); ++i) {
            EXPECT_NEAR(value("tx", kTimes[i]), shown[i], 1e-3f) << jitnodes::animLayerModeName(mode) << " at " << kTimes[i];
        }
        document_.undoStack().undo();
        ASSERT_NE(document_.findAnimLayer(layer), nullptr) << "undo brings the layer back";
        EXPECT_EQ(layerKeys("tx", layer).size(), 3u);
        EXPECT_EQ(document_.node(xform_).keyframes("tx").size(), 2u);
        document_.removeAnimLayer(layer);
    }
}

TEST_F(AnimLayersTest, mergingIntoALayerBelowKeepsWhatIsShown) {
    const std::uint32_t lower = document_.addAnimLayer("Lower", AnimLayerMode::add);
    const std::uint32_t upper = document_.addAnimLayer("Upper", AnimLayerMode::add);
    key(lower, "tx", {{0.0, 0.0f}, {1.0, 10.0f}});
    key(upper, "tx", {{0.5, 5.0f}});
    document_.setActiveAnimLayer(upper);
    std::vector<float> shown;
    for (const double t : kTimes) {
        shown.push_back(value("tx", t));
    }
    const curvy::SketchDocument::MergeResult merged = document_.mergeAnimLayer(upper);
    EXPECT_EQ(merged.into, lower);
    EXPECT_EQ(merged.everyFrame, 0u);
    EXPECT_EQ(document_.activeAnimLayer(), lower) << "the active layer was merged: the one it went into is active";
    for (std::size_t i = 0; i < shown.size(); ++i) {
        EXPECT_NEAR(value("tx", kTimes[i]), shown[i], 1e-3f) << "at " << kTimes[i];
    }

    // Into a Replace layer at a keyed weight: a key on every frame.
    document_.setAnimLayerMode(lower, AnimLayerMode::replace);
    document_.setAnimLayerWeightKeys(lower, {{0.0, 0.5f, jitnodes::KeyInterp::linear}, {1.0, 1.0f, jitnodes::KeyInterp::linear}});
    const std::uint32_t top = document_.addAnimLayer("Top", AnimLayerMode::multiply);
    key(top, "tx", {{0.0, 1.0f}, {1.0, 2.0f}});
    shown.clear();
    for (const double t : kTimes) {
        shown.push_back(value("tx", t));
    }
    EXPECT_EQ(document_.mergeAnimLayer(top).everyFrame, 1u);
    for (std::size_t i = 0; i < shown.size(); ++i) {
        EXPECT_NEAR(value("tx", kTimes[i]), shown[i], 1e-3f) << "at " << kTimes[i];
    }
}

TEST_F(AnimLayersTest, mergeRefusesLockedMutedAndUnreachable) {
    const std::uint32_t lower = document_.addAnimLayer("Lower", AnimLayerMode::add);
    const std::uint32_t upper = document_.addAnimLayer("Upper", AnimLayerMode::add);
    key(upper, "tx", {{0.0, 5.0f}});
    const std::size_t depth = document_.undoStack().depth();
    document_.setAnimLayerLocked(lower, true);
    EXPECT_THROW(document_.mergeAnimLayer(upper), std::runtime_error);
    document_.setAnimLayerLocked(lower, false);
    document_.setAnimLayerMuted(upper, true);
    EXPECT_THROW(document_.mergeAnimLayer(upper), std::runtime_error);
    document_.setAnimLayerMuted(upper, false);
    document_.setAnimLayerWeight(lower, 0.0f);   // the lower layer cannot take any value
    try {
        document_.mergeAnimLayer(upper);
        ADD_FAILURE() << "a layer below at weight 0 cannot take the merge";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("cannot be merged into layer 'Lower'"), std::string::npos) << error.what();
    }
    EXPECT_EQ(document_.undoStack().depth(), depth + 5) << "only the five table edits made steps";
    EXPECT_EQ(layerKeys("tx", upper).size(), 1u);
}

TEST_F(AnimLayersTest, duplicateMovesTheCopyThroughTheActiveLayer) {
    const std::uint32_t walk = autoKeyLayer("Walk", AnimLayerMode::add);
    const curvy::SketchDocument::DuplicateResult copies = document_.duplicateItems({circle_}, 20.0f, 0.0f);
    ASSERT_EQ(copies.copies.size(), 1u);
    const NodeRef copy = document_.itemTransform(copies.copies[0]);
    ASSERT_TRUE(copy.valid());
    EXPECT_NEAR(document_.networkOf(copy.scope).paramValue(copy.id, "tx"), 30.0f, 1e-3f);
    EXPECT_FALSE(document_.node(copy).layerKeyframes("tx", walk).empty());

    document_.setAnimLayerLocked(walk, true);
    const std::size_t depth = document_.undoStack().depth();
    const std::size_t items = document_.itemsOf(layer_).size();
    EXPECT_THROW(document_.duplicateItems({circle_}, 20.0f, 0.0f), std::runtime_error);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    EXPECT_EQ(document_.itemsOf(layer_).size(), items) << "a refused move leaves no copy behind";
}

TEST_F(AnimLayersTest, layersTakeColoursInOrderAndAChangedColourIsOneStepAndSaved) {
    const std::uint32_t walk = document_.addAnimLayer("Walk");
    const std::uint32_t hop = document_.addAnimLayer("Hop");
    const std::vector<std::uint32_t>& set = curvy::animLayerColourSet();
    ASSERT_GE(set.size(), 2u);
    EXPECT_EQ(document_.animLayerColour(walk), set[0]);
    EXPECT_EQ(document_.animLayerColour(hop), set[1]);
    EXPECT_EQ(document_.animLayerColour(0), curvy::kBaseLayerColour);

    const std::size_t depth = document_.undoStack().depth();
    document_.setAnimLayerColour(walk, set[4]);
    EXPECT_EQ(document_.animLayerColour(walk), set[4]);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    document_.setAnimLayerColour(walk, set[4]);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1) << "the same colour again makes no step";
    document_.undoStack().undo();
    EXPECT_EQ(document_.animLayerColour(walk), set[0]);
    document_.undoStack().redo();

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvy_test_animlayer_colour.curvy";
    std::filesystem::remove(path);
    ASSERT_TRUE(document_.save(path.u8string()));
    curvy::SketchDocument& loaded = *owner_.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
    EXPECT_EQ(loaded.animLayerColour(walk), set[4]);
    EXPECT_EQ(loaded.animLayerColour(hop), set[1]);
    std::filesystem::remove(path);
}

TEST_F(AnimLayersTest, aLayerAddedAboveTheActiveOneBecomesActiveInOneStep) {
    const std::uint32_t walk = document_.addAnimLayer("Walk");
    const std::uint32_t hop = document_.addAnimLayer("Hop");
    const std::size_t depth = document_.undoStack().depth();
    const std::uint32_t mid = document_.addAnimLayerAbove(walk, "Layer");
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    ASSERT_EQ(document_.animLayers().size(), 3u);
    EXPECT_EQ(document_.animLayers()[0].id, walk);
    EXPECT_EQ(document_.animLayers()[1].id, mid);
    EXPECT_EQ(document_.animLayers()[2].id, hop);
    EXPECT_EQ(document_.activeAnimLayer(), mid);
    const std::uint32_t bottom = document_.addAnimLayerAbove(0, "Layer");
    EXPECT_EQ(document_.animLayers()[0].id, bottom);
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_EQ(document_.animLayers().size(), 2u);
    EXPECT_EQ(document_.activeAnimLayer(), 0u);
    EXPECT_THROW(document_.addAnimLayerAbove(99, "Layer"), std::runtime_error);
}

TEST_F(AnimLayersTest, duplicatingALayerCopiesItsAnimationAndKeysListOnlyThatLayer) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    key(walk, "tx", {{0.0, 0.0f}, {1.0, 5.0f}});
    key(0, "ty", {{0.0, 1.0f}, {2.0, 3.0f}});
    document_.setAnimLayerColour(walk, curvy::animLayerColourSet()[3]);
    const std::size_t depth = document_.undoStack().depth();
    const std::uint32_t copy = document_.duplicateAnimLayer(walk);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    EXPECT_EQ(lastStep(), "Duplicate Layer Walk");
    EXPECT_EQ(document_.animLayerName(copy), "Walk copy");
    EXPECT_EQ(document_.findAnimLayer(copy)->mode, AnimLayerMode::add);
    EXPECT_NE(document_.animLayerColour(copy), document_.animLayerColour(walk)) << "the copy takes the next colour of the set";
    EXPECT_EQ(layerKeys("tx", copy).size(), 2u);

    const std::vector<curvy::KeyRef> keys = document_.animLayerKeys(walk);
    ASSERT_EQ(keys.size(), 2u);
    for (const curvy::KeyRef& key : keys) {
        EXPECT_EQ(key.layer, walk);
        EXPECT_EQ(key.param, "tx");
        EXPECT_EQ(key.node, xform_);
    }
    EXPECT_TRUE(document_.animLayerKeys(0).empty()) << "the Base lists none";
    document_.undoStack().undo();
    EXPECT_EQ(document_.findAnimLayer(copy), nullptr);
}

TEST_F(AnimLayersTest, bakeFoldsTheLayerAndThoseBelowIntoTheBaseInOneStep) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    const std::uint32_t hop = document_.addAnimLayer("Hop", AnimLayerMode::add);
    key(walk, "tx", {{0.0, 1.0f}, {1.0, 2.0f}});
    key(hop, "tx", {{0.0, 3.0f}, {1.0, 4.0f}});
    const float at0 = value("tx", 0.0), at1 = value("tx", 1.0);
    document_.setActiveAnimLayer(hop);
    const std::size_t depth = document_.undoStack().depth();
    const curvy::SketchDocument::MergeResult result = document_.bakeAnimLayer(hop);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    EXPECT_EQ(lastStep(), "Bake Layer Hop into Base");
    EXPECT_EQ(result.params, 2);
    EXPECT_TRUE(document_.animLayers().empty());
    EXPECT_EQ(document_.activeAnimLayer(), 0u);
    EXPECT_NEAR(value("tx", 0.0), at0, 1e-3f);
    EXPECT_NEAR(value("tx", 1.0), at1, 1e-3f);
    document_.undoStack().undo();
    EXPECT_EQ(document_.animLayers().size(), 2u);
    EXPECT_EQ(document_.activeAnimLayer(), hop);

    document_.setAnimLayerLocked(walk, true);
    EXPECT_THROW(document_.bakeAnimLayer(hop), std::runtime_error);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1) << "a refused step leaves nothing changed";
    EXPECT_EQ(document_.animLayers().size(), 2u);
    EXPECT_EQ(layerKeys("tx", hop).size(), 2u);
}

TEST_F(AnimLayersTest, editLayerOfSaysWhereAnEditGoes) {
    const std::uint32_t walk = document_.addAnimLayer("Walk", AnimLayerMode::add);
    EXPECT_EQ(document_.editLayerOf(xform_, "tx"), 0u) << "the base active";
    document_.setActiveAnimLayer(walk);
    EXPECT_EQ(document_.editLayerOf(xform_, "tx"), 0u) << "walk does not animate tx: a plain edit goes to the base";
    EXPECT_EQ(document_.editLayerOf(xform_, "tx", true), walk) << "a key goes to the active layer";
    key(walk, "tx", {{0.0, 1.0f}});
    EXPECT_EQ(document_.editLayerOf(xform_, "tx"), walk);
    document_.setAutoKey(true);
    EXPECT_EQ(document_.editLayerOf(xform_, "ty"), walk) << "auto-key keys the active layer";
}
