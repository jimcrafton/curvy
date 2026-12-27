#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>
#include <jitnodes/graph/subnet.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>

using curvy::ColorSpace;
using curvy::SketchDocument;
using curvy::TaskProgress;

namespace {

    class NativeFile : public ::testing::Test {
    protected:
        void SetUp() override {
            path_ = curvytest::tempFile("curvy_test_native.curvy");
            file_ = path_.u8string();
            std::filesystem::remove(path_);
            saved_.newBlank("Round trip", 595.0f, 842.0f, 144.0f, ColorSpace::CMYK, newui::Color(0.5f, 0.25f, 0.125f, 1.0f));
            saved_.setTaskProgress(&progress_);
        }

        void TearDown() override {
            std::filesystem::remove(path_);
            std::filesystem::remove(curvytest::tempFile("curvy_test_native_bad.curvy"));
        }

        std::string text() const {
            std::ifstream in(path_, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            return buffer.str();
        }

        std::filesystem::path path_;
        std::string file_;
        TestOwner owner_;
        SketchDocument& saved_ = *owner_.make<SketchDocument>();
        TaskProgress progress_;
    };
}

TEST_F(NativeFile, SavingWritesTheFileAndReleasesTheLock) {
    EXPECT_TRUE(saved_.save(file_));
    EXPECT_FALSE(saved_.isLocked());
    EXPECT_EQ(1.0f, progress_.fraction()) << "a save ends at 100%";
    EXPECT_EQ(file_, saved_.filePath());
    EXPECT_FALSE(saved_.isModified());
}

TEST_F(NativeFile, TheFileIsMetaThenTheDocumentThenTheGraph) {
    ASSERT_TRUE(saved_.save(file_));
    const std::string content = text();
    const std::size_t format = content.find("format"), meta = content.find("meta"), document = content.find("document"), graph = content.find("graph");
    EXPECT_LT(format, meta);
    EXPECT_LT(meta, document);
    EXPECT_LT(document, graph);
    EXPECT_NE(std::string::npos, graph);
}

TEST_F(NativeFile, LoadingReadsBackTheSameDocument) {
    ASSERT_TRUE(saved_.save(file_));
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    TaskProgress progress;
    loaded.setTaskProgress(&progress);
    EXPECT_TRUE(loaded.load(file_));
    EXPECT_FALSE(loaded.isLocked());
    EXPECT_EQ("Round trip", loaded.name());
    EXPECT_EQ(595.0f, loaded.pageWidth());
    EXPECT_EQ(842.0f, loaded.pageHeight());
    EXPECT_EQ(144.0f, loaded.ppi());
    EXPECT_EQ(ColorSpace::CMYK, loaded.colorMode());
    EXPECT_TRUE(loaded.pageColor() == saved_.pageColor());
    EXPECT_EQ(file_, loaded.filePath());
    EXPECT_FALSE(loaded.isModified());
}

TEST_F(NativeFile, ACancelledLoadOrSaveChangesNothing) {
    ASSERT_TRUE(saved_.save(file_));
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    TaskProgress progress;
    loaded.setTaskProgress(&progress);
    ASSERT_TRUE(loaded.load(file_));

    TaskProgress cancelled;
    cancelled.cancel();
    loaded.setTaskProgress(&cancelled);
    EXPECT_FALSE(loaded.load(file_));
    EXPECT_EQ("Round trip", loaded.name());
    const auto before = std::filesystem::file_size(path_);
    EXPECT_FALSE(loaded.save(file_));
    EXPECT_EQ(before, std::filesystem::file_size(path_)) << "a cancelled save leaves the file as it was";
    loaded.setTaskProgress(nullptr);
}

TEST_F(NativeFile, ABadFileIsRefusedAndTheDocumentIsUntouched) {
    ASSERT_TRUE(saved_.save(file_));
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    TaskProgress progress;
    loaded.setTaskProgress(&progress);
    ASSERT_TRUE(loaded.load(file_));

    const std::filesystem::path bad = curvytest::tempFile("curvy_test_native_bad.curvy");
    {
        std::ofstream out(bad);
        out << "{ format: \"curvy\", version: 5, document: { page: { ppi: -5 } }, graph: {} }";
    }
    EXPECT_FALSE(loaded.load(bad.u8string()));
    EXPECT_FALSE(loaded.lastError().empty());
    EXPECT_EQ(595.0f, loaded.pageWidth());
    for (const int version : {3, 4, 6}) {
        {
            std::ofstream out(bad);
            out << "{ format: \"curvy\", version: " << version << ", document: {}, graph: {} }";
        }
        EXPECT_FALSE(loaded.load(bad.u8string()));
        EXPECT_NE(std::string::npos, loaded.lastError().find("version " + std::to_string(version))) << loaded.lastError();
        EXPECT_NE(std::string::npos, loaded.lastError().find(version < 5 ? "older" : "newer")) << loaded.lastError();
        EXPECT_EQ(595.0f, loaded.pageWidth()) << "a refused file leaves the document as it was";
    }
}

namespace {

    curvy::ViewState sampleView(jitnodes::NodeId subnet) {
        curvy::ViewState view;
        view.canvas = curvy::CanvasViewState{2.5f, -30.0f, 12.5f};
        curvy::GraphViewState graph;
        graph.open = true;
        graph.level = {subnet};
        graph.placed = true;
        graph.zoom = 0.75;
        graph.panX = -120.5;
        graph.panY = 40.25;
        graph.selected = {subnet};
        view.graph = graph;
        view.activeLayer = curvy::NodeRef(0, subnet);
        return view;
    }
}

TEST_F(NativeFile, TheViewComesBackWithTheFile) {
    const curvy::NodeRef layer = saved_.addLayer();
    saved_.setViewState(sampleView(layer.id));
    ASSERT_TRUE(saved_.save(file_));
    const std::string content = text();
    ASSERT_NE(std::string::npos, content.find("view"));
    EXPECT_LT(content.find("document"), content.find("view")) << "the view follows the document";
    EXPECT_LT(content.find("view"), content.find("nodes")) << "and comes before the node graph";

    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_));
    const curvy::ViewState& view = loaded.viewState();
    ASSERT_TRUE(view.canvas.has_value());
    EXPECT_EQ(2.5f, view.canvas->zoom);
    EXPECT_EQ(-30.0f, view.canvas->panX);
    EXPECT_EQ(12.5f, view.canvas->panY);
    ASSERT_TRUE(view.graph.has_value());
    EXPECT_TRUE(view.graph->open);
    EXPECT_EQ(std::vector<jitnodes::NodeId>{layer.id}, view.graph->level);
    EXPECT_TRUE(view.graph->placed);
    EXPECT_EQ(0.75, view.graph->zoom);
    EXPECT_EQ(-120.5, view.graph->panX);
    EXPECT_EQ(40.25, view.graph->panY);
    EXPECT_EQ(std::vector<jitnodes::NodeId>{layer.id}, view.graph->selected);
    EXPECT_EQ(layer, view.activeLayer);
    EXPECT_FALSE(loaded.isModified()) << "a view is not an edit";
}

TEST_F(NativeFile, AFileWithoutAViewOpensWithNoneAndNewClearsIt) {
    ASSERT_TRUE(saved_.save(file_));
    EXPECT_EQ(std::string::npos, text().find("view"));
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    loaded.setViewState(sampleView(1));
    ASSERT_TRUE(loaded.load(file_));
    EXPECT_FALSE(loaded.viewState().canvas.has_value());
    EXPECT_FALSE(loaded.viewState().graph.has_value());

    loaded.setViewState(sampleView(1));
    loaded.newBlank("Fresh", 100.0f, 100.0f);
    EXPECT_FALSE(loaded.viewState().graph.has_value());
}

TEST_F(NativeFile, AMalformedPartOfTheViewIsDroppedAndTheFileStillOpens) {
    saved_.setViewState(sampleView(1));
    ASSERT_TRUE(saved_.save(file_));
    std::string content = text();
    int renamed = 0;
    for (std::size_t at = content.find("pan"); at != std::string::npos; at = content.find("pan", at)) {
        content.replace(at, 3, "pxn");   // both parts lose their pan
        ++renamed;
    }
    ASSERT_EQ(2, renamed);
    {
        std::ofstream out(path_, std::ios::binary | std::ios::trunc);
        out << content;
    }
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_)) << loaded.lastError();
    EXPECT_FALSE(loaded.viewState().canvas.has_value()) << "a canvas part without a pan is not used";
    ASSERT_TRUE(loaded.viewState().graph.has_value());
    EXPECT_TRUE(loaded.viewState().graph->open);
    EXPECT_FALSE(loaded.viewState().graph->placed) << "without a zoom and pan the graph view fits itself";
}

TEST_F(NativeFile, TheParameterTagsAPersonAddedAreSavedAndTheDeclaredOnesAreNot) {
    const curvy::NodeRef ref = saved_.addGraphNode("transform");
    jitnodes::Node& node = saved_.node(ref);
    node.addParamTag("sx", "hot");
    node.addSpareFloat("mine", 2.0f);
    node.setParamTags("mine", {"group:color", "channel:r"});
    ASSERT_TRUE(saved_.save(file_));
    EXPECT_NE(std::string::npos, text().find("ptags"));
    EXPECT_EQ(std::string::npos, text().find("unit:0.01")) << "a tag the node type declares is not written";

    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_));
    const jitnodes::Node& back = loaded.node(ref);
    EXPECT_EQ((std::vector<std::string>{"unit:0.01", "combine:multiply", "hot"}), back.paramTags("sx"));
    EXPECT_EQ((std::vector<std::string>{"group:color", "channel:r"}), back.paramTags("mine"));
    EXPECT_TRUE((back.paramTags("sy") == std::vector<std::string>{"unit:0.01", "combine:multiply"}));
}

namespace {

    std::string readText(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return buffer.str();
    }

    // A file's text without when it was saved: two saves of one test may be in different seconds.
    std::string withoutSaveTimes(const std::string& text) {
        static const std::regex time("(saved|modified): \"[0-9T:Z-]+\"");
        EXPECT_EQ(std::distance(std::sregex_iterator(text.begin(), text.end(), time), std::sregex_iterator()), 2);
        return std::regex_replace(text, time, "$1: \"\"");
    }

    void expectSamePicture(const jitnodes::GeometryHandle& a, const jitnodes::GeometryHandle& b, double time) {
        ASSERT_TRUE(a && b) << "at " << time;
        ASSERT_EQ(a->pointCount(), b->pointCount()) << "at " << time;
        ASSERT_EQ(a->primitiveCount(), b->primitiveCount()) << "at " << time;
        for (std::size_t i = 0; i < a->pointCount(); ++i) {
            EXPECT_EQ(a->x()[i], b->x()[i]) << "point " << i << " at " << time;
            EXPECT_EQ(a->y()[i], b->y()[i]) << "point " << i << " at " << time;
        }
    }

    // A layer of four circles: one at its defaults, one with a keyed radius, one with an expression, one drawn through an asset whose
    // parameter stays at the asset's default.
    void buildMixedDocument(SketchDocument& document) {
        jitnodes::Network rig(1);
        const jitnodes::NodeId sub = rig.addNode("subnet", "scaleRig");
        jitnodes::Network& inner = dynamic_cast<jitnodes::SubnetNode&>(rig.node(sub)).network();
        const jitnodes::NodeId in = inner.addNode("subnetInput", "in");
        const jitnodes::NodeId xf = inner.addNode("transform", "xf");
        inner.connect(in, xf);
        inner.setDisplayNode(xf);
        rig.node(sub).addSpareFloat("gain", 0.5f);
        inner.node(xf).setExpression("sx", "parent.gain * 2");
        jitnodes::registerAsset(jitnodes::saveAsset(rig, sub, "nativeFileScaleAssetT"));

        const newui::Color red(1.0f, 0.0f, 0.0f, 1.0f);
        const curvy::NodeRef layer = document.addLayer("L");
        document.addCircle(layer, 50.0f, 50.0f, 10.0f, red);
        const curvy::NodeRef keyed = curvy::shapeOf(document, document.addCircle(layer, 100.0f, 50.0f, 10.0f, red));
        document.node(keyed).setKeyframes("radius", {{0.0, 10.0f, jitnodes::KeyInterp::linear}, {2.0, 30.0f, jitnodes::KeyInterp::linear}});
        const curvy::NodeRef driven = curvy::shapeOf(document, document.addCircle(layer, 150.0f, 50.0f, 10.0f, red));
        document.node(driven).setExpression("cy", "50 + time * 4");
        const curvy::NodeRef scaled = curvy::shapeOf(document, document.addCircle(layer, 200.0f, 50.0f, 10.0f, red));
        jitnodes::Network& net = document.networkOf(scaled.scope);
        for (const jitnodes::NodeId id : net.nodeIds()) {
            if (net.node(id).inputCount() > 0 && net.inputOf(id, 0) == scaled.id) {
                const jitnodes::NodeId asset = net.addNode("nativeFileScaleAssetT", "scale");
                net.connect(scaled.id, asset);
                net.connect(asset, id, 0);
                break;
            }
        }
    }
}

TEST_F(NativeFile, SaveLoadSaveGivesTheSameTextAndTheSamePicture) {
    buildMixedDocument(saved_);
    ASSERT_TRUE(saved_.save(file_));
    const std::string first = text();
    EXPECT_NE(first.find("nativeFileScaleAssetT"), std::string::npos) << "the asset is embedded";

    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_)) << loaded.lastError();
    const std::string again = curvytest::tempFile("curvy_test_native_again.curvy").u8string();
    ASSERT_TRUE(loaded.save(again));
    EXPECT_EQ(withoutSaveTimes(readText(again)), withoutSaveTimes(first));
    std::filesystem::remove(std::filesystem::u8path(again));

    for (double t : {0.0, 1.0, 2.5}) {
        saved_.setTime(t);
        loaded.setTime(t);
        expectSamePicture(saved_.artwork(), loaded.artwork(), t);
    }
}

TEST_F(NativeFile, EachShapesNodesAreOneLineAndEmptySectionsAreLeftOut) {
    buildMixedDocument(saved_);
    ASSERT_TRUE(saved_.save(file_));
    const std::string content = text();
    for (const char* empty : {"floats: {}", "strings: {}", "inputs: []", "tags: []", "geometries: {}"}) {
        EXPECT_EQ(content.find(empty), std::string::npos) << empty << " is left out";
    }
    const std::size_t circle = content.find("type: \"circle\"");
    ASSERT_NE(circle, std::string::npos);
    const std::size_t lineEnd = content.find('\n', circle);
    EXPECT_LT(content.find("radius:", circle), lineEnd) << "a node's record is one line";
    EXPECT_EQ(content.find("\n" + std::string(30, ' ')), std::string::npos) << "no deep indentation";
    std::size_t fpsKeys = 0;
    for (std::size_t at = content.find("fps:"); at != std::string::npos; at = content.find("fps:", at + 1)) {
        ++fpsKeys;
    }
    EXPECT_LE(fpsKeys, 2u) << "the root graph's and the embedded asset's, not one per shape";
}

TEST(NativeFileNodeTypes, EveryNodeTypeReadsBackAtItsDefaultsWhenTheyAreLeftOut) {
    TestOwner owner;
    owner.make<SketchDocument>()->newBlank("Types", 100.0f, 100.0f);   // registers curvy's node types
    std::size_t checked = 0;
    for (const std::string& type : jitnodes::NodeRegistry::instance().typeNames()) {
        jitnodes::Network net(1);
        jitnodes::NodeId id = jitnodes::invalidNodeId;
        try {
            id = net.addNode(type, "n");
        } catch (const std::exception&) {
            continue;
        }
        const std::unique_ptr<jitnodes::Node> fresh = jitnodes::NodeRegistry::instance().create(type);
        jitnodes::Network loaded(1);
        try {
            jitnodes::loadNetwork(loaded, jitnodes::saveNetwork(net));
        } catch (const std::exception& problem) {
            ADD_FAILURE() << type << ": " << problem.what();
            continue;
        }
        const jitnodes::Node& back = loaded.node(id);
        EXPECT_EQ(back.floatNames(), fresh->floatNames()) << type;
        EXPECT_EQ(back.stringNames(), fresh->stringNames()) << type;
        for (const std::string& name : fresh->floatNames()) {
            EXPECT_TRUE(back.hasFloat(name) && back.baseFloat(name) == fresh->baseFloat(name)) << type << "." << name;
        }
        for (const std::string& name : fresh->stringNames()) {
            EXPECT_TRUE(back.hasString(name) && back.getString(name) == fresh->getString(name)) << type << "." << name;
        }
        ++checked;
    }
    EXPECT_GT(checked, 80u);
    for (const char* type : {"curvyObject", "curvyFill", "curvyStroke", "curvyRender"}) {
        EXPECT_TRUE(jitnodes::NodeRegistry::instance().has(type)) << type;
    }
    std::printf("  %zu node types read back at their defaults\n", checked);
}
