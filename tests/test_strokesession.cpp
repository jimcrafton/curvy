#include "curvy/document/cookthrottle.h"
#include "curvy/ui/tools/freehandtool.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/swatches/rampeditorcard.h"
#include "curvy/document/userassetlibrary.h"
#include "curvy/document/inputattributes.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/document/strokesession.h"

#include "testsupport.h"

#include <newui/mouse_constants.h>
#include <newui/pen.h>

#include <jitnodes/graph/assetDefinition.h>

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

    std::filesystem::path shippedFolder() {
        return curvy::executableDirectory() / "Resources" / "inputassets";
    }

    // Installs the shipped input assets once (they register into the process-wide library).
    void installShipped() {
        static const bool done = [] {
            std::size_t installed = 0;
            const std::string problem = curvy::UserAssetLibrary::load(shippedFolder(), &installed);
            EXPECT_EQ("", problem);
            EXPECT_EQ(4u, installed);
            return true;
        }();
        (void)done;
    }

    curvy::ToolEvent eventAt(double x, double y, double time, float pressure = 1.0f) {
        curvy::ToolEvent event;
        event.document = BLPoint(x, y);
        event.view = newui::Point(float(x), float(y));
        event.time = time;
        event.pen = true;
        event.hasPressure = true;
        event.pressure = pressure;
        return event;
    }

    bool emptyArtwork(curvy::SketchDocument& document) {
        return document.artwork() == nullptr || document.artwork()->primitiveCount() == 0u;
    }

}

TEST(CookThrottle, spacesCooksByTheMinimumIntervalAndStretchesWhenSlow) {
    curvy::CookThrottle throttle;
    throttle.setMinInterval(0.05);
    EXPECT_TRUE(throttle.ready(1.0));
    throttle.started(1.0);
    EXPECT_FALSE(throttle.ready(1.02));
    EXPECT_TRUE(throttle.ready(1.06));
    throttle.finished(0.2);
    EXPECT_DOUBLE_EQ(0.4, throttle.interval());
    EXPECT_FALSE(throttle.ready(1.3));
    EXPECT_TRUE(throttle.ready(1.5));
    throttle.reset();
    EXPECT_TRUE(throttle.ready(1.0));
}

TEST(UserAssetLibrary, theShippedAssetsInstallAsInputAssets) {
    installShipped();
    const auto assets = curvy::UserAssetLibrary::list();
    ASSERT_GE(assets.size(), 4u);
    for (const char* name : {"inputPressureCurve", "inputSpeedToWidth", "inputCleanStroke", "inputWobbleWidth"}) {
        bool found = false;
        for (const auto& entry : assets) {
            found = found || entry.name == name;
        }
        EXPECT_TRUE(found) << name;
    }
}

TEST(UserAssetLibrary, seedingCopiesMissingFilesAndNeverOverwritesAndRestoreDoes) {
    installShipped();
    const std::filesystem::path user = std::filesystem::temp_directory_path() / "curvyInputAssetSeed";
    std::filesystem::remove_all(user);
    EXPECT_EQ(4u, curvy::UserAssetLibrary::seedDefaults(shippedFolder(), user));
    const std::filesystem::path file = user / "inputPressureCurve.asset.json";
    ASSERT_TRUE(std::filesystem::exists(file));
    {
        std::ofstream edited(file);
        edited << "edited by the user";
    }
    EXPECT_EQ(0u, curvy::UserAssetLibrary::seedDefaults(shippedFolder(), user));
    {
        std::ifstream kept(file);
        const std::string text((std::istreambuf_iterator<char>(kept)), std::istreambuf_iterator<char>());
        EXPECT_EQ("edited by the user", text);
    }
    EXPECT_TRUE(curvy::UserAssetLibrary::restoreDefault(shippedFolder(), user, "inputPressureCurve"));
    {
        std::ifstream restored(file);
        const std::string back((std::istreambuf_iterator<char>(restored)), std::istreambuf_iterator<char>());
        EXPECT_NE("edited by the user", back);
    }
    EXPECT_FALSE(curvy::UserAssetLibrary::restoreDefault(shippedFolder(), user, "noSuchAsset"));
    std::filesystem::remove_all(user);
}

TEST(InputAssets, eachShippedAssetCooksARecordedStroke) {
    installShipped();
    curvy::StrokeRecorder recorder;
    recorder.begin(eventAt(0.0, 0.0, 1.0, 0.1f));
    for (int i = 1; i <= 40; ++i) {
        recorder.add(eventAt(i * 5.0, 10.0 * std::sin(i * 0.3), 1.0 + i * 0.01, 0.1f + 0.02f * float(i)));
    }
    const auto raw = curvy::InputAttributePipeline::standard().build(recorder.data());
    for (const char* name : {"inputPressureCurve", "inputSpeedToWidth", "inputCleanStroke", "inputWobbleWidth"}) {
        jitnodes::Network net(1);
        const jitnodes::NodeId source = net.addNode("geometry");
        net.node(source).setGeometryParam("geometry", raw);
        const jitnodes::NodeId asset = net.addNode(name);
        net.connect(source, asset);
        jitnodes::GeometryHandle out;
        ASSERT_NO_THROW(out = net.cook(asset)) << name;
        ASSERT_TRUE(out) << name;
        EXPECT_GE(out->pointCount(), 2u) << name;
    }
    jitnodes::Network net(1);
    const jitnodes::NodeId source = net.addNode("geometry");
    net.node(source).setGeometryParam("geometry", raw);
    const jitnodes::NodeId curve = net.addNode("inputPressureCurve");
    net.connect(source, curve);
    const auto shaped = net.cook(curve);
    EXPECT_LT((*shaped->findPointAttrib("w"))[0], (*raw->findPointAttrib("w"))[0]) << "the default curve lets light pressure draw a thinner line";

    const jitnodes::NodeId clean = net.addNode("inputCleanStroke");
    net.connect(source, clean);
    const auto slim = net.cook(clean);
    EXPECT_LT(slim->pointCount(), raw->pointCount());
    EXPECT_FALSE(slim->hasPointAttrib("tiltX"));
}

namespace {

    class StrokeSessionTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            installShipped();
            window().newDocument("Session", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            window().canvas().zoomToFit(1.0f);
        }
    };

}

TEST_F(StrokeSessionTest, aSessionPreviewsWhileDrawingAndAddsOneUndoableStroke) {
    curvy::SketchDocument& document = window().document();
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.hasStroke = false;
    look.calligraphy = true;
    look.nibWidth = 6.0f;
    look.nibRoundness = 100.0f;
    look.inputAsset = "inputPressureCurve";
    curvy::StrokeSession session(document, look);
    session.throttle().setMinInterval(0.0);
    session.begin(eventAt(100.0, 100.0, 5.0, 0.2f));
    for (int i = 1; i <= 20; ++i) {
        session.update(eventAt(100.0 + i * 8.0, 100.0 + i * 3.0, 5.0 + i * 0.02, 0.2f + 0.04f * float(i)), 5.0 + i * 0.02);
    }
    EXPECT_EQ("", session.previewError());
    ASSERT_TRUE(session.preview());
    EXPECT_EQ(1u, session.preview()->primitiveCount()) << "one closed outline for the stroke";
    EXPECT_TRUE(emptyArtwork(document)) << "the document is untouched until the stroke ends";

    const curvy::NodeRef layer = document.addLayer();
    const curvy::NodeRef added = session.finish(eventAt(270.0, 160.0, 5.5, 1.0f), layer);
    EXPECT_TRUE(added.valid());
    ASSERT_TRUE(document.artwork());
    EXPECT_EQ(1u, document.artwork()->primitiveCount()) ;
    document.undoStack().undo();
    EXPECT_TRUE(emptyArtwork(document)) << "one undo removes the whole stroke";
}

TEST_F(StrokeSessionTest, withoutTheBrushInThePreviewItIsThePathAsTheAssetLeftItAndTheStrokeIsTheSame) {
    curvy::SketchDocument& document = window().document();
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    look.hasStroke = false;
    look.calligraphy = true;
    look.nibWidth = 6.0f;
    look.inputAsset = "inputPressureCurve";
    curvy::StrokeSession session(document, look);
    session.throttle().setMinInterval(0.0);
    session.setBrushInPreview(false);
    session.begin(eventAt(100.0, 100.0, 5.0, 0.2f));
    for (int i = 1; i <= 20; ++i) {
        session.update(eventAt(100.0 + i * 8.0, 100.0 + i * 3.0, 5.0 + i * 0.02, 0.2f + 0.04f * float(i)), 5.0 + i * 0.02);
    }
    EXPECT_EQ("", session.previewError());
    ASSERT_TRUE(session.preview());
    ASSERT_EQ(1u, session.preview()->primitiveCount());
    EXPECT_FALSE(session.preview()->primitives()[0].closed) << "the path, not a brushed outline";
    EXPECT_GE(session.preview()->primitives()[0].count, 15u);
    ASSERT_NE(nullptr, session.preview()->findPointAttrib("w")) << "the pressure the proxy draws its band width from";

    const curvy::NodeRef layer = document.addLayer();
    EXPECT_TRUE(session.finish(eventAt(270.0, 160.0, 5.5, 1.0f), layer).valid());
    ASSERT_TRUE(document.artwork());
    ASSERT_EQ(1u, document.artwork()->primitiveCount());
    EXPECT_TRUE(document.artwork()->primitives()[0].closed) << "the stroke added to the document has the brush";
}

TEST_F(StrokeSessionTest, cancelLeavesTheDocumentAlone) {
    curvy::SketchDocument& document = window().document();
    curvy::SketchDocument::PathLook look;
    look.inputAsset = "inputCleanStroke";
    curvy::StrokeSession session(document, look);
    session.begin(eventAt(10.0, 10.0, 1.0));
    session.update(eventAt(50.0, 50.0, 1.1), 1.1);
    session.cancel();
    EXPECT_FALSE(session.active());
    EXPECT_TRUE(emptyArtwork(document));
}

TEST_F(StrokeSessionTest, aMissingAssetIsRefusedWithAMessageAndNothingIsAdded) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    curvy::SketchDocument::PathLook look;
    look.inputAsset = "noSuchInputAsset";
    curvy::StrokeSession session(document, look);
    EXPECT_THROW(session.begin(eventAt(0.0, 0.0, 1.0)), std::exception);
    EXPECT_TRUE(emptyArtwork(document));

    curvy::SketchDocument::PathLook plain;
    jitnodes::GeometryHandle raw = curvy::InputAttributePipeline::standard().build([] {
        curvy::StrokeData stroke;
        stroke.samples.resize(3);
        stroke.samples[1].x = 10.0;
        stroke.samples[2].x = 20.0;
        return stroke;
    }());
    plain.inputAsset = "noSuchInputAsset";
    EXPECT_THROW(document.addStroke(layer, raw, plain), std::runtime_error) << "the document refuses an asset that is not installed";
    EXPECT_TRUE(emptyArtwork(document));
}

TEST_F(StrokeSessionTest, theFreehandToolDrawsThroughTheChosenInputAsset) {
    window().runCommand("tool.pencil");
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    bool listed = false;
    for (const curvy::ToolOption& option : tool->options()) {
        if (option.id == "inputAsset") {
            listed = true;
            ASSERT_GE(option.choices.size(), 5u);
            EXPECT_EQ("None", option.choices[0]);
            option.set(1.0);
        }
    }
    ASSERT_TRUE(listed);
    EXPECT_FALSE(tool->inputAsset().empty());
    EXPECT_EQ(tool->inputAsset(), window().settings().pencilInputAsset) << "the choice is kept in the settings";
    EXPECT_TRUE(window().settings().paintbrushInputAsset.empty()) << "each tool has its own";

    curvy::ToolContext context{window().document(), window().graph().selectionModel(), window().canvas(), window().settings()};
    curvy::FreehandTool again(context);
    EXPECT_EQ(tool->inputAsset(), again.inputAsset()) << "a new tool starts with the saved choice";
    window().settings().pencilInputAsset = "noSuchInputAsset";
    EXPECT_TRUE(curvy::FreehandTool(context).inputAsset().empty()) << "an asset that is no longer installed is dropped";
    tool->setInputAsset("inputSpeedToWidth");

    curvy::CanvasView& canvas = window().canvas();
    newui::PenState pen;
    const auto at = [&](double x, double y) {
        const BLPoint p = canvas.toView(BLPoint(x, y));
        return newui::Point(float(p.x), float(p.y));
    };
    window().pressed(pen, at(100.0, 100.0), newui::mbmLeftButton, 0);
    for (int i = 1; i <= 30; ++i) {
        canvas.onMouseMove(canvas, at(100.0 + i * 10.0, 100.0 + 20.0 * std::sin(i * 0.4)), newui::mbmLeftButton, 0);
    }
    ASSERT_NE(nullptr, tool->session());
    canvas.onMouseUp(canvas, at(400.0, 100.0), newui::mbmLeftButton, 0);
    EXPECT_EQ(nullptr, tool->session());
    ASSERT_TRUE(window().document().artwork());
    EXPECT_EQ(1u, window().document().artwork()->primitiveCount());
    window().document().undoStack().undo();
    EXPECT_TRUE(emptyArtwork(window().document()));
}

TEST_F(StrokeSessionTest, strokeAssetOfNamesTheAssetAndReprocessStrokesRebuildsOutdatedInstances) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyReprocessAssets";
    std::filesystem::remove_all(folder);
    ASSERT_EQ("", curvy::UserAssetLibrary::duplicate("inputPressureCurve", "reprocessTestAsset", folder));

    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    curvy::StrokeData stroke;
    stroke.samples.resize(6);
    for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
        stroke.samples[i].x = 10.0 * double(i);
        stroke.samples[i].y = 4.0 * double(i % 2);
        stroke.samples[i].time = 0.1 * double(i);
    }
    curvy::SketchDocument::PathLook look;
    look.inputAsset = "reprocessTestAsset";
    const curvy::NodeRef last = document.addStroke(layer, curvy::InputAttributePipeline::standard().build(stroke), look);
    EXPECT_EQ("reprocessTestAsset", document.strokeAssetOf(last));
    EXPECT_EQ("", document.strokeAssetOf(layer));
    // Selecting the stroke on the canvas selects the node holding its samples, at the start of the chain.
    curvy::NodeRef samples = last;
    const jitnodes::Network& chain = *document.findNetwork(last.scope);
    while (chain.node(samples.id).typeName() != "geometry") {
        samples = curvy::NodeRef{last.scope, chain.inputOf(samples.id, 0)};
    }
    EXPECT_EQ("reprocessTestAsset", document.strokeAssetOf(samples));
    const curvy::NodeRef plain = document.addPath(layer, {curvy::SketchDocument::PathPoint{0.0f, 0.0f}, curvy::SketchDocument::PathPoint{5.0f, 5.0f}}, false, false, {});
    EXPECT_EQ("", document.strokeAssetOf(plain)) << "a path with no input asset, from either end of its chain";

    EXPECT_EQ(0u, document.reprocessStrokes("reprocessTestAsset")) << "nothing is outdated yet";
    jitnodes::AssetDefinition definition = jitnodes::AssetLibrary::instance().definition("reprocessTestAsset");
    jitnodes::AssetLibrary::instance().save(definition, (folder / "reprocessTestAsset.asset.json").u8string());
    const std::size_t depth = document.undoStack().depth();
    EXPECT_EQ(1u, document.reprocessStrokes("reprocessTestAsset"));
    EXPECT_EQ(depth + 1, document.undoStack().depth()) << "one undo step";
    EXPECT_EQ(0u, document.reprocessStrokes("reprocessTestAsset"));

    jitnodes::AssetLibrary::instance().uninstall("reprocessTestAsset");
    std::filesystem::remove_all(folder);
}

TEST_F(StrokeSessionTest, theRampOfTheRemapInsideAnInputAssetOpensWithItsGhostMarks) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef instance = document.addGraphNode("inputPressureCurve", "pressure");
    ASSERT_TRUE(document.hasNode(instance));
    const std::uint32_t scope = document.scopeOfSubnet(instance);
    jitnodes::Network* inner = document.findNetwork(scope);
    ASSERT_NE(nullptr, inner);
    curvy::NodeRef remap;
    for (const jitnodes::NodeId id : inner->nodeIds()) {
        if (inner->node(id).typeName() == "remap") {
            remap = curvy::NodeRef{scope, id};
        }
    }
    ASSERT_TRUE(remap.valid());
    window().nodePanel().show(remap);
    std::size_t row = ~std::size_t(0);
    for (std::size_t i = 0; i < window().nodePanel().paramCount(); ++i) {
        if (window().nodePanel().paramCaption(i) == "ramp") {
            row = i;
        }
    }
    ASSERT_NE(~std::size_t(0), row);
    ASSERT_NO_THROW(window().nodePanel().toggleRampEditor(row));
    EXPECT_TRUE(window().nodePanel().rampEditorOpen());
    window().nodePanel().show(remap);
    window().nodePanel().toggleRampEditor(row);
}
