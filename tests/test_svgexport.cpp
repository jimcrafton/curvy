#include "curvy/base/base64.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/io/svg/svgsyntax.h"

#include "testowner.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

// IO-4b (docs/io-plan.md): the SVG writer. Round trips export a document, import the text into a new one and compare what the two pages
// draw, shape by shape.

using curvy::FormatOptions;
using curvy::IoResult;
using curvy::NodeRef;
using curvy::SketchDocument;
using curvy::SvgFormat;
using curvy::TaskProgress;

namespace {

    struct DrawnShape {
        std::vector<std::pair<double, double>> points;
        float fill[4] = {0, 0, 0, 0};
        float stroke[4] = {0, 0, 0, 0};
        float strokeWidth = 0.0f;
        bool evenOdd = false;
    };

    std::vector<DrawnShape> drawnShapes(const jitnodes::GeometryHandle& geometry) {
        std::vector<DrawnShape> out;
        if (!geometry || geometry->primitiveCount() == 0 || !geometry->hasPointAttrib("x")) {
            return out;
        }
        const jitnodes::Geometry& geo = *geometry;
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const char* const fillNames[] = {"fill.r", "fill.g", "fill.b", "fill.a"};
        const char* const strokeNames[] = {"stroke.r", "stroke.g", "stroke.b", "stroke.a"};
        const float* width = column("stroke.width");
        const float* evenOdd = column("fill.evenOdd");
        for (const jitnodes::ShapeRange& range : geo.shapes()) {
            DrawnShape shape;
            const std::uint32_t i = range.first;
            for (int c = 0; c < 4; ++c) {
                const float* fill = column(fillNames[c]);
                const float* stroke = column(strokeNames[c]);
                shape.fill[c] = fill != nullptr ? fill[i] : 0.0f;
                shape.stroke[c] = stroke != nullptr ? stroke[i] : 0.0f;
            }
            if (shape.fill[3] <= 0.0f) {
                shape.fill[0] = shape.fill[1] = shape.fill[2] = shape.fill[3] = 0.0f;
            }
            shape.strokeWidth = width != nullptr ? width[i] : 0.0f;
            if (shape.stroke[3] <= 0.0f || shape.strokeWidth <= 0.0f) {
                shape.stroke[0] = shape.stroke[1] = shape.stroke[2] = shape.stroke[3] = 0.0f;
                shape.strokeWidth = 0.0f;
            }
            shape.evenOdd = shape.fill[3] > 0.0f && evenOdd != nullptr && evenOdd[i] != 0.0f;
            for (std::uint32_t p = range.first; p < range.first + range.count; ++p) {
                const jitnodes::Primitive& prim = geo.primitives()[p];
                for (std::uint32_t k = 0; k < prim.count; ++k) {
                    shape.points.emplace_back(geo.x()[prim.start + k], geo.y()[prim.start + k]);
                }
            }
            out.push_back(std::move(shape));
        }
        return out;
    }

    bool allNear(const std::vector<std::pair<double, double>>& from, const std::vector<std::pair<double, double>>& to, double tolerance) {
        for (const auto& a : from) {
            bool found = false;
            for (const auto& b : to) {
                if (std::fabs(a.first - b.first) <= tolerance && std::fabs(a.second - b.second) <= tolerance) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return false;
            }
        }
        return true;
    }

    // Each shape of `expected` against the shape in the same place of `actual`: its points (anchors and handles; a closing point the
    // path data repeats may be doubled) within `tolerance`, its colours to the byte, its stroke width and fill rule.
    void expectSameDrawing(const std::vector<DrawnShape>& expected, const std::vector<DrawnShape>& actual, double tolerance,
                           const std::string& what) {
        ASSERT_EQ(expected.size(), actual.size()) << what << ": shapes";
        int failures = 0;
        for (std::size_t s = 0; s < expected.size() && failures < 3; ++s) {
            const DrawnShape& a = expected[s];
            const DrawnShape& b = actual[s];
            bool same = allNear(a.points, b.points, tolerance) && allNear(b.points, a.points, tolerance) && a.evenOdd == b.evenOdd;
            for (int c = 0; c < 4; ++c) {
                same = same && std::fabs(a.fill[c] - b.fill[c]) <= 0.003f && std::fabs(a.stroke[c] - b.stroke[c]) <= 0.003f;
            }
            same = same && std::fabs(a.strokeWidth - b.strokeWidth) <= 1e-3f * (std::max)(1.0f, a.strokeWidth);
            if (!same) {
                ++failures;
                ADD_FAILURE() << what << ": shape " << s << " differs (" << a.points.size() << " / " << b.points.size() << " points, width "
                              << a.strokeWidth << " / " << b.strokeWidth << ")";
            }
        }
    }

    std::filesystem::path svgData(const char* name) {
        return std::filesystem::path(__FILE__).parent_path() / "data" / "svg" / name;
    }

    // The objects on `merge` of `net` and below, as "depth name label kind" lines in drawing order; bypassed ones are left out.
    void outline(const jitnodes::Network& net, jitnodes::NodeId merge, int depth, std::vector<std::string>& lines) {
        for (const jitnodes::NodeId id : curvy::objecttree::mergeInputs(net, merge)) {
            const jitnodes::Node& node = net.node(id);
            if (node.typeName() != curvy::objectNodeType || node.bypassed()) {
                continue;
            }
            const curvy::ObjectNode* container = curvy::objecttree::asContainer(node);
            const char* kind = node.hasTag(curvy::layerTag) ? "layer" : (container != nullptr ? "group" : "shape");
            lines.push_back(std::to_string(depth) + " " + node.name() + " " + curvy::objectLabel(node) + " " + kind);
            if (container != nullptr && node.childNetwork() != nullptr) {
                outline(*node.childNetwork(), container->mergeId(), depth + 1, lines);
            }
        }
    }

    std::vector<std::string> outlineOf(const SketchDocument& document) {
        std::vector<std::string> lines;
        outline(document.network(), curvy::objecttree::rootMergeOf(document.network()), 0, lines);
        return lines;
    }

    class SvgExport : public ::testing::Test {
    protected:
        // Writes `document` on a worker thread with the document locked for the write, as the editor does.
        IoResult exportOf(SketchDocument& document, std::string& text, const FormatOptions& options = FormatOptions()) {
            IoResult result;
            bool wasLocked = false;
            std::thread worker([&]() {
                document.runLocked([&](const SketchDocument& locked) {
                    wasLocked = locked.isLocked();
                    result = format_.write(locked, options, text, progress_);
                });
            });
            worker.join();
            EXPECT_TRUE(wasLocked);
            EXPECT_FALSE(document.isLocked());
            return result;
        }

        IoResult importInto(SketchDocument& document, const std::string& text) {
            TaskProgress progress;
            return format_.read(text, document, FormatOptions(), progress);
        }

        IoResult importFile(SketchDocument& document, const char* name) {
            curvy::FormatRegistry registry;
            curvy::addStandardFormats(registry);
            TaskProgress progress;
            return registry.importFile(svgData(name).u8string(), document, FormatOptions(), progress);
        }

        // Exports `source` (at `frame` when given), imports it into a new document and compares the two drawings.
        void roundTrip(SketchDocument& source, const std::string& what, double tolerance, long long frame = -1,
                       std::vector<std::string>* exportWarnings = nullptr) {
            FormatOptions options;
            options.set("frame", int(frame));
            std::string text;
            const IoResult written = exportOf(source, text, options);
            ASSERT_TRUE(written.ok) << what << ": " << written.problem;
            if (exportWarnings != nullptr) {
                *exportWarnings = written.warnings;
            }
            TestOwner owner;
            SketchDocument& back = *owner.make<SketchDocument>();
            const IoResult read = importInto(back, text);
            ASSERT_TRUE(read.ok) << what << ": " << read.problem;
            EXPECT_TRUE(read.warnings.empty()) << what << ": " << (read.warnings.empty() ? "" : read.warnings.front());
            EXPECT_NEAR(source.pageWidth(), back.pageWidth(), 0.01) << what;
            EXPECT_NEAR(source.pageHeight(), back.pageHeight(), 0.01) << what;

            curvy::PageCopy expected(source);
            const long long at = frame >= 0 ? frame : std::llround(source.network().time() * source.frameRate());
            const std::vector<DrawnShape> drawn = drawnShapes(expected.cookAt(at).geometry);
            EXPECT_FALSE(drawn.empty()) << what;
            expectSameDrawing(drawn, drawnShapes(back.artwork()), tolerance, what);
        }

        // The test document: layer Art with a group Pair (moved and turned, half opacity, Multiply) holding a live rect and ellipse, the rect
        // stretched and stroked; layer Motion with a star whose shape object moves on an animation layer between 0 and 1 s.
        void buildDocument(SketchDocument& document) {
            document.newBlank("Export", 400.0f, 300.0f);
            SketchDocument::PathLook look;
            look.fill = newui::Color(0.2f, 0.4f, 0.8f, 1.0f);
            const NodeRef art = document.addLayer("Art");
            const NodeRef pair = document.addGroup(art, "Pair");
            SketchDocument::PathLook stroked = look;
            stroked.hasStroke = true;
            stroked.stroke = newui::Color(0.9f, 0.1f, 0.1f, 1.0f);
            stroked.strokeWidth = 3.0f;
            const NodeRef rect = document.itemOf(document.addShape(pair, "rect", {}, stroked, "box"));
            document.setGraphFloats(rect, {{"tx", 20.0f}, {"sx", 2.0f}}, "Stretch");
            document.addShape(pair, "ellipse", {}, look, "dot");
            document.setGraphFloats(pair, {{"tx", 120.0f}, {"ty", 80.0f}, {"rot", 20.0f}}, "Move");
            document.setGraphParam(pair, "opacity", 0.5f);
            document.setGraphParam(pair, "blend", 1.0f);

            const NodeRef motion = document.addLayer("Motion");
            look.fill = newui::Color(0.1f, 0.7f, 0.3f, 0.8f);
            star_ = document.itemOf(document.addShape(motion, "star", {}, look, "spark"));
            const std::uint32_t walk = document.addAnimLayer("Walk");
            document.setActiveAnimLayer(walk);
            document.setAutoKey(true);
            document.setTime(0.0);
            document.setGraphParam(star_, "tx", 40.0f);
            document.setTime(1.0);
            document.setGraphParam(star_, "tx", 260.0f);
            document.setTime(0.0);
        }

        SvgFormat format_;
        TaskProgress progress_;
        NodeRef star_;
    };

}

TEST(SvgWriting, NumbersKeepTheirDecimalsAndNoMore) {
    EXPECT_EQ("1.235", curvy::svg::formatNumber(1.23456, 3));
    EXPECT_EQ("2", curvy::svg::formatNumber(2.0, 3));
    EXPECT_EQ("0", curvy::svg::formatNumber(-0.0001, 3));
    EXPECT_EQ("-12.5", curvy::svg::formatNumber(-12.5, 2));
    EXPECT_EQ("&lt;a &amp; &quot;b&quot;&gt;", curvy::svg::escapeXml("<a & \"b\">"));
    EXPECT_EQ("#ff8000", curvy::svg::hexColor(1.0f, 0.5f, 0.0f));
    EXPECT_EQ("", curvy::svg::transformText(jitnodes::Matrix2D(), 3));
    EXPECT_EQ("translate(10 -2.5)", curvy::svg::transformText(jitnodes::Matrix2D::translation(10.0, -2.5), 3));
    EXPECT_EQ("matrix(2 0 0 3 1 0)", curvy::svg::transformText(jitnodes::Matrix2D{2.0, 0.0, 0.0, 3.0, 1.0, 0.0}, 3));
}

TEST_F(SvgExport, TheFormatOffersItsOptionsWithThePlannedDefaults) {
    const std::vector<curvy::FormatOption> options = format_.exportOptions();
    std::vector<std::string> keys;
    for (const curvy::FormatOption& option : options) {
        keys.push_back(option.key);
    }
    EXPECT_EQ((std::vector<std::string>{"frame", "artboard", "fileName", "structure", "effects", "pictureResolution", "images", "text", "symbols", "metadata", "includeLocation", "precision"}), keys);
    EXPECT_EQ(-1, std::get<int>(options[0].defaultValue));
    EXPECT_EQ("active", std::get<std::string>(options[1].defaultValue));
    EXPECT_EQ("{doc}-{artboard}", std::get<std::string>(options[2].defaultValue));
    EXPECT_EQ("layers", std::get<std::string>(options[3].defaultValue));
    EXPECT_EQ("image", std::get<std::string>(options[4].defaultValue));
    EXPECT_EQ(144, std::get<int>(options[5].defaultValue));
    EXPECT_EQ("embed", std::get<std::string>(options[6].defaultValue));
    EXPECT_EQ("outlines", std::get<std::string>(options[7].defaultValue));
    EXPECT_EQ("expand", std::get<std::string>(options[8].defaultValue));
    EXPECT_TRUE(std::get<bool>(options[9].defaultValue));
    EXPECT_FALSE(std::get<bool>(options[10].defaultValue));
    EXPECT_EQ(3, std::get<int>(options[11].defaultValue));
    EXPECT_NE(nullptr, format_.exporter());
}

TEST_F(SvgExport, AnArtboardIsWrittenWithItsBleedAndWithoutTheOthersArtwork) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Cards", 100.0f, 80.0f);
    const NodeRef back = document.addArtboard(BLRect(200.0, 0.0, 60.0, 40.0), "Back");
    document.setArtboardBleed(back, 5.0);
    const newui::Color red(1.0f, 0.0f, 0.0f, 1.0f);
    document.addCircle(document.addLayer("Front art"), 50.0f, 40.0f, 10.0f, red);
    document.addCircle(document.addLayer("Back art"), 230.0f, 20.0f, 10.0f, red);

    std::string text;
    ASSERT_TRUE(exportOf(document, text).ok);
    EXPECT_NE(std::string::npos, text.find("viewBox=\"0 0 100 80\""));
    EXPECT_NE(std::string::npos, text.find("Front art"));
    EXPECT_EQ(std::string::npos, text.find("Back art"));
    document.setActiveArtboard(back);
    ASSERT_TRUE(exportOf(document, text).ok);
    EXPECT_NE(std::string::npos, text.find("viewBox=\"195 -5 70 50\""));
    EXPECT_EQ(std::string::npos, text.find("Front art"));

    FormatOptions options;
    options.set("artboard", std::string("each"));
    EXPECT_EQ((std::vector<std::string>{"Artboard 1", "Back"}), format_.parts(document, options));
    EXPECT_TRUE(format_.parts(document, FormatOptions()).empty());
    std::vector<std::string> texts;
    ASSERT_TRUE(format_.writeParts(document, options, texts, progress_).ok);
    ASSERT_EQ(2u, texts.size());
    EXPECT_EQ(text, texts[1]) << "the same as that artboard alone";
    EXPECT_NE(std::string::npos, texts[0].find("Front art"));

    TestOwner backOwner;
    SketchDocument& read = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(read, texts[1]).ok);
    ASSERT_EQ(1u, read.artboards().size()) << "an SVG is one artboard of its size";
    EXPECT_NEAR(70.0, read.artboard(read.activeArtboard()).rect.w, 0.01);
    EXPECT_NEAR(50.0, read.artboard(read.activeArtboard()).rect.h, 0.01);
}

TEST_F(SvgExport, ACurvyDocumentRoundTripsWithItsGroupsLiveShapesAndEffects) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    std::vector<std::string> warnings;
    roundTrip(document, "frame 0", 0.01, 0, &warnings);
    EXPECT_EQ((std::vector<std::string>{"1 strokes on stretched objects written at their average width"}), warnings);
    EXPECT_EQ(3u, drawnShapes(document.artwork()).size());

    std::string text;
    ASSERT_TRUE(exportOf(document, text).ok);
    EXPECT_NE(std::string::npos, text.find("<g id=\"Art\" inkscape:label=\"Art\" inkscape:groupmode=\"layer\">"));
    EXPECT_NE(std::string::npos, text.find("opacity=\"0.5\" style=\"mix-blend-mode:multiply\""));
    EXPECT_NE(std::string::npos, text.find("<path id=\"box\""));
    EXPECT_NE(std::string::npos, text.find("viewBox=\"0 0 400 300\""));

    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(back, text).ok);
    const jitnodes::NodeId art = back.network().findNode("Art");
    ASSERT_NE(jitnodes::invalidNodeId, art);
    jitnodes::Network& artNet = *back.network().node(art).childNetwork();
    const jitnodes::NodeId pair = artNet.findNode("Pair");
    ASSERT_NE(jitnodes::invalidNodeId, pair);
    EXPECT_NEAR(0.5f, artNet.node(pair).getFloat("opacity"), 1e-4f);
    EXPECT_NEAR(1.0f, artNet.node(pair).getFloat("blend"), 1e-4f);
    EXPECT_NEAR(120.0f, artNet.node(pair).getFloat("tx"), 1e-3f) << "the group's transform stays on the group";
}

TEST_F(SvgExport, InstancesOfASymbolAreWrittenAsTheArtworkTheyDraw) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Symbols", 300.0f, 200.0f);
    const NodeRef layer = document.addLayer();
    SketchDocument::PathLook look;
    look.fill = newui::Color(0.2f, 0.4f, 0.8f, 1.0f);
    const NodeRef first = document.addShape(layer, "rect", {}, look, "box");
    const NodeRef second = document.addCircle(layer, 60, 90, 20, look.fill);
    document.makeSymbol({first, second});
    const NodeRef placed = document.addInstance(document.symbols().at(0), layer, 200, 100);
    document.setObjectTransform(placed, {{"rot", 30.0f}});
    document.setGraphParam(placed, "opacity", 0.5f);
    document.setGraphParam(placed, "blend", 1.0f);
    roundTrip(document, "symbols", 0.02);
    std::string text;
    ASSERT_TRUE(exportOf(document, text).ok);
    const std::size_t faded = text.find("opacity=\"0.5\" style=\"mix-blend-mode:multiply\"");
    ASSERT_NE(std::string::npos, faded);
    EXPECT_EQ(text.rfind("<g ", faded), text.rfind('<', faded)) << "the whole instance fades, not each shape in it";
    EXPECT_EQ(std::string::npos, text.find("opacity=\"0.5\"", faded + 1));
}

TEST_F(SvgExport, SymbolsAndUsesAreWrittenAndReadBackAsInstances) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Symbols", 300.0f, 200.0f);
    const NodeRef layer = document.addLayer("Art");
    const newui::Color blue(0.2f, 0.4f, 0.8f, 1.0f);
    const NodeRef inner = document.makeSymbol({document.addCircle(layer, 60, 90, 20, blue)}, "Dot");
    const NodeRef outer = document.makeSymbol({inner, document.addCircle(layer, 90, 90, 5, blue)}, "Pair");
    const NodeRef dot = document.symbols().at(0), pair = document.definitionOf(outer);
    const NodeRef turned = document.addInstance(pair, layer, 200, 100);
    document.setObjectTransform(turned, {{"rot", 30.0f}});
    document.setGraphParam(turned, "opacity", 0.5f);
    document.setExposed(curvy::findInShape(document, curvy::SelectionModel::Role::Fill, document.itemsOf(dot).at(0)), "r", true, "Colour");
    const NodeRef own = document.addInstance(dot, layer, 250, 150);
    FormatOptions options;
    options.set("symbols", std::string("use"));
    std::string text;
    const IoResult plain = exportOf(document, text, options);
    ASSERT_TRUE(plain.ok);
    EXPECT_TRUE(plain.warnings.empty()) << plain.warnings.front();
    const auto count = [&text](const std::string& what) {
        std::size_t found = 0;
        for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
            ++found;
        }
        return found;
    };
    EXPECT_EQ(2u, count("<symbol "));
    EXPECT_EQ(4u, count("<use ")) << "two of Pair, one of Dot in it, one of Dot";
    EXPECT_EQ(2u, count("<path "));

    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    const IoResult read = importInto(back, text);
    ASSERT_TRUE(read.ok) << read.problem;
    EXPECT_TRUE(read.warnings.empty()) << read.warnings.front();
    expectSameDrawing(drawnShapes(document.artwork()), drawnShapes(back.artwork()), 0.02, "symbols=use");
    ASSERT_EQ(2u, back.symbols().size());
    std::vector<std::size_t> instances;
    for (const NodeRef& symbol : back.symbols()) {
        instances.push_back(back.instancesOf(symbol).size());
    }
    EXPECT_EQ((std::vector<std::size_t>{2, 2}), instances);

    // One with a colour of its own is a copy, and says so.
    document.setGraphFloats(document.instanceNodeOf(own), {{"Colour_r", 1.0f}}, "Colour");
    const IoResult changed = exportOf(document, text, options);
    ASSERT_TRUE(changed.ok);
    EXPECT_EQ((std::vector<std::string>{"1 instance with values of its own written as a copy"}), changed.warnings);
    EXPECT_EQ(3u, count("<use "));
    TestOwner again;
    SketchDocument& copy = *again.make<SketchDocument>();
    ASSERT_TRUE(importInto(copy, text).ok);
    expectSameDrawing(drawnShapes(document.artwork()), drawnShapes(copy.artwork()), 0.02, "an instance with a colour of its own");

    ASSERT_TRUE(exportOf(document, text).ok);
    EXPECT_EQ(0u, count("<use ")) << "copies are the default";
}

TEST_F(SvgExport, InstancesAtOtherTimesOrWithStrokesAtOtherSizesHaveSymbolsOfTheirOwn) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Symbols", 400.0f, 200.0f);
    const NodeRef layer = document.addLayer("Art");
    SketchDocument::PathLook look;
    look.fill = newui::Color(0.2f, 0.4f, 0.8f, 1.0f);
    look.hasStroke = true;
    look.strokeWidth = 4.0f;
    const NodeRef first = document.makeSymbol({document.addShape(layer, "rect", {}, look, "box")}, "Box");
    const NodeRef symbol = document.definitionOf(first);
    const NodeRef box = document.itemsOf(symbol).at(0);
    document.node(box).setKeyframes("tx", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 24.0f, jitnodes::KeyInterp::linear}});
    document.networkOf(box.scope).markDirty(box.id);
    document.addInstance(symbol, layer, 200, 60);
    const NodeRef later = document.addInstance(symbol, layer, 300, 60);
    document.setGraphParam(document.instanceNodeOf(later), "timeOffset", -6.0f);
    const NodeRef large = document.addInstance(symbol, layer, 200, 140);
    document.setObjectTransform(large, {{"sx", 1.5f}, {"sy", 1.5f}});
    FormatOptions options;
    options.set("symbols", std::string("use"));
    std::string text;
    ASSERT_TRUE(exportOf(document, text, options).ok);
    std::size_t symbols = 0;
    for (std::size_t at = text.find("<symbol "); at != std::string::npos; at = text.find("<symbol ", at + 1)) {
        ++symbols;
    }
    EXPECT_EQ(3u, symbols) << "at the time, six frames on, and at half as large again";
    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(back, text).ok);
    expectSameDrawing(drawnShapes(document.artwork()), drawnShapes(back.artwork()), 0.02, "times and sizes");
}

TEST_F(SvgExport, AnAnimatedDocumentIsWrittenAsDrawnAtTheFrameAsked) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    const long long second = std::llround(document.frameRate());
    roundTrip(document, "frame 0", 0.01, 0);
    roundTrip(document, "one second in", 0.01, second);
    EXPECT_NEAR(0.0, document.network().time(), 1e-9) << "the document's playhead does not move";

    FormatOptions first;
    first.set("frame", 0);
    FormatOptions later;
    later.set("frame", int(second));
    std::string a, b;
    ASSERT_TRUE(exportOf(document, a, first).ok);
    ASSERT_TRUE(exportOf(document, b, later).ok);
    EXPECT_NE(std::string::npos, a.find("translate(40"));
    EXPECT_NE(std::string::npos, b.find("translate(260"));

    document.setTime(1.0);
    std::string current;
    ASSERT_TRUE(exportOf(document, current).ok);
    EXPECT_EQ(b, current) << "the default frame is the current one";
}

TEST_F(SvgExport, TheInkscapeFileAndTheRealFilesRoundTrip) {
    const char* files[] = {"inkscapeLayers.svg", "floralLineArt.svg", "colorfulVortex.svg", "chinesePaintings.svg"};
    for (const char* name : files) {
        TestOwner owner;
        SketchDocument& document = *owner.make<SketchDocument>();
        const IoResult imported = importFile(document, name);
        ASSERT_TRUE(imported.ok) << name << ": " << imported.problem;
        const auto start = std::chrono::steady_clock::now();
        std::string text;
        const IoResult written = exportOf(document, text);
        const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        ASSERT_TRUE(written.ok) << name;
        std::printf("[ time ] %s: %lld ms to export, %zu bytes\n", name, static_cast<long long>(took), text.size());
        roundTrip(document, name, 0.02);
    }
}

TEST_F(SvgExport, LayersAndGroupsKeepTheirNamesLabelsAndOrder) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    ASSERT_TRUE(importFile(document, "inkscapeLayers.svg").ok);
    FormatOptions options;
    options.set("text", std::string("live"));   // as outlines its text is a path for each letter
    std::string text;
    ASSERT_TRUE(exportOf(document, text, options).ok);
    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(back, text).ok);
    const std::vector<std::string> before = outlineOf(document);
    const std::vector<std::string> after = outlineOf(back);
    EXPECT_FALSE(before.empty());
    EXPECT_EQ(before, after);
}

TEST_F(SvgExport, FlatPutsEveryShapeOnThePage) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    FormatOptions options;
    options.set("structure", std::string("flat"));
    std::string text;
    const IoResult written = exportOf(document, text, options);
    ASSERT_TRUE(written.ok);
    EXPECT_EQ(std::string::npos, text.find("<g"));
    EXPECT_EQ(std::string::npos, text.find("transform="));
    EXPECT_EQ((std::vector<std::string>{"opacity and blend of layers and groups put on each shape (flat structure)"}), written.warnings);

    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(back, text).ok);
    expectSameDrawing(drawnShapes(document.artwork()), drawnShapes(back.artwork()), 0.01, "flat");
}

TEST_F(SvgExport, MetadataIsWrittenUnlessTurnedOffAndTheLocationOnlyWhenAsked) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    document.setMetadataText(SketchDocument::MetadataText::Title, "Tiles & <Dots>");
    document.setMetadataText(SketchDocument::MetadataText::Description, "A test page");
    document.setMetadataText(SketchDocument::MetadataText::Licence, "https://creativecommons.org/publicdomain/zero/1.0/");
    document.setMetadataText(SketchDocument::MetadataText::Copyright, "Nobody");
    document.setAuthors({"Ann", "Bo"});
    document.setKeywords({"tiles", "dots"});
    curvy::GeoLocation location;
    location.latitude = 52.3676;
    location.longitude = 4.9041;
    location.altitude = 2.5;
    location.placeName = "Amsterdam";
    document.setLocation(location);

    std::string text;
    ASSERT_TRUE(exportOf(document, text).ok);
    EXPECT_NE(std::string::npos, text.find("<title>Tiles &amp; &lt;Dots&gt;</title>"));
    EXPECT_EQ(std::string::npos, text.find("geo:")) << "the location is off by default";
    EXPECT_EQ(std::string::npos, text.find("Amsterdam"));
    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(back, text).ok);
    EXPECT_EQ("Tiles & <Dots>", back.metadata().title);
    EXPECT_EQ("A test page", back.metadata().description);
    EXPECT_EQ((std::vector<std::string>{"Ann", "Bo"}), back.metadata().authors);
    EXPECT_EQ((std::vector<std::string>{"tiles", "dots"}), back.metadata().keywords);
    EXPECT_EQ("Nobody", back.metadata().copyright);
    EXPECT_EQ("https://creativecommons.org/publicdomain/zero/1.0/", back.metadata().licence);
    EXPECT_FALSE(back.metadata().location.has_value());

    FormatOptions withLocation;
    withLocation.set("includeLocation", true);
    ASSERT_TRUE(exportOf(document, text, withLocation).ok);
    TestOwner placedOwner;
    SketchDocument& placed = *placedOwner.make<SketchDocument>();
    ASSERT_TRUE(importInto(placed, text).ok);
    ASSERT_TRUE(placed.metadata().location.has_value());
    EXPECT_EQ(location, *placed.metadata().location);

    FormatOptions without;
    without.set("metadata", false);
    without.set("includeLocation", true);
    ASSERT_TRUE(exportOf(document, text, without).ok);
    EXPECT_EQ(std::string::npos, text.find("<title"));
    EXPECT_EQ(std::string::npos, text.find("<metadata"));
    EXPECT_EQ(std::string::npos, text.find("Amsterdam"));
}

TEST_F(SvgExport, HiddenObjectsAreLeftOut) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    const NodeRef motion(document.network().findNode("Motion"));
    document.setObjectVisible(motion, false);
    std::string text;
    ASSERT_TRUE(exportOf(document, text).ok);
    EXPECT_EQ(std::string::npos, text.find("Motion"));
    EXPECT_EQ(std::string::npos, text.find("spark"));
    EXPECT_NE(std::string::npos, text.find("Pair"));
    roundTrip(document, "hidden layer", 0.01);
}

TEST_F(SvgExport, SplatsAreDrawnIntoAPictureOrLeftOut) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    const std::filesystem::path sample = std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "dnaWave.curvy";
    ASSERT_TRUE(document.load(sample.u8string())) << document.lastError();
    std::string text;
    IoResult written = exportOf(document, text);
    ASSERT_TRUE(written.ok);
    EXPECT_EQ((std::vector<std::string>{"splats, drawn as a picture"}), written.warnings);
    const std::size_t image = text.find("<image id=\"splats\"");
    ASSERT_NE(std::string::npos, image);
    const std::string prefix = "data:image/png;base64,";
    const std::size_t data = text.find(prefix, image);
    ASSERT_NE(std::string::npos, data);
    const std::size_t end = text.find('"', data);
    const std::optional<std::string> png = curvy::decodeBase64(text.substr(data + prefix.size(), end - data - prefix.size()));
    ASSERT_TRUE(png.has_value());
    EXPECT_EQ("\x89PNG", png->substr(0, 4));

    FormatOptions omit;
    omit.set("effects", std::string("omit"));
    written = exportOf(document, text, omit);
    ASSERT_TRUE(written.ok);
    EXPECT_EQ(std::string::npos, text.find("<image"));
    EXPECT_EQ((std::vector<std::string>{"splats left out"}), written.warnings);
}

TEST_F(SvgExport, ACancelledWriteLeavesTheTextAsItWas) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    std::string text = "before";
    progress_.cancel();
    EXPECT_THROW(format_.write(document, FormatOptions(), text, progress_), curvy::TaskCancelled);
    EXPECT_EQ("before", text);
}

TEST_F(SvgExport, TheRegistryWritesAFile) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    buildDocument(document);
    curvy::FormatRegistry registry;
    curvy::addStandardFormats(registry);
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvySvgExportTest.svg";
    TaskProgress progress;
    const IoResult result = registry.exportFile(document, path.u8string(), FormatOptions(), progress);
    ASSERT_TRUE(result.ok) << result.problem;
    TestOwner backOwner;
    SketchDocument& back = *backOwner.make<SketchDocument>();
    ASSERT_TRUE(registry.importFile(path.u8string(), back, FormatOptions(), progress).ok);
    expectSameDrawing(drawnShapes(document.artwork()), drawnShapes(back.artwork()), 0.01, "registry");
    std::filesystem::remove(path);
}
