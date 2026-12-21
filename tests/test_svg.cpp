#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/io/svg/svgsyntax.h"
#include "curvy/io/svg/svgxml.h"

#include "testowner.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <thread>

using curvy::IoResult;
using curvy::ObjectNode;
using curvy::SketchDocument;
using curvy::SvgFormat;
using curvy::TaskProgress;
using jitnodes::Matrix2D;
using jitnodes::Network;

namespace {

    std::string svgOf(const std::string& body, const std::string& attributes = R"~(width="100" height="100")~") {
        return R"~(<svg xmlns="http://www.w3.org/2000/svg" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape" )~" + attributes + ">" +
               body + "</svg>";
    }

    class SvgImport : public ::testing::Test {
    protected:
        IoResult import(const std::string& text) {
            return format_.read(text, doc_, curvy::FormatOptions(), progress_);
        }

        // The object called `name` in `net` (the document's root network when null).
        ObjectNode* object(const std::string& name, Network* net = nullptr) {
            Network& in = net != nullptr ? *net : doc_.network();
            const jitnodes::NodeId id = in.findNode(name);
            if (id == jitnodes::invalidNodeId) {
                return nullptr;
            }
            return curvy::objecttree::objectAt(in, id);
        }

        // The objects (layers, groups, shapes) directly in `net`, by name.
        static std::vector<std::string> objectNames(const Network& net) {
            std::vector<std::string> names;
            for (const jitnodes::NodeId id : net.nodeIds()) {
                if (net.node(id).typeName() == curvy::objectNodeType) {
                    names.push_back(net.node(id).name());
                }
            }
            std::sort(names.begin(), names.end());
            return names;
        }

        // The first node of `type` in `net`.
        static jitnodes::Node* nodeOfType(Network& net, const char* type) {
            for (const jitnodes::NodeId id : net.nodeIds()) {
                if (net.node(id).typeName() == type) {
                    return &net.node(id);
                }
            }
            return nullptr;
        }

        static bool hasTag(const jitnodes::Node& node, const std::string& tag) {
            return std::find(node.tags().begin(), node.tags().end(), tag) != node.tags().end();
        }

        // The page box of what the cooked artwork draws.
        bool artworkBox(double& x0, double& y0, double& x1, double& y1) {
            const jitnodes::GeometryHandle art = doc_.artwork();
            if (!art || art->pointCount() == 0) {
                return false;
            }
            const float* x = art->x();
            const float* y = art->y();
            x0 = y0 = 1e30;
            x1 = y1 = -1e30;
            for (std::size_t i = 0; i < art->pointCount(); ++i) {
                x0 = (std::min)(x0, double(x[i]));
                y0 = (std::min)(y0, double(y[i]));
                x1 = (std::max)(x1, double(x[i]));
                y1 = (std::max)(y1, double(y[i]));
            }
            return true;
        }

        SvgFormat format_;
        TestOwner owner_;
        SketchDocument& doc_ = *owner_.make<SketchDocument>();
        TaskProgress progress_;
    };

}

TEST(SvgXml, ElementsAttributesTextAndPrefixesAreRead) {
    const auto root = curvy::svg::parseXml(
        "\xEF\xBB\xBF<?xml version=\"1.0\"?><!DOCTYPE svg [ <!ENTITY x \"y\"> ]><!-- c --><svg:svg a='1' xlink:href=\"#p\">"
        "<title>T &amp; &#233;</title><desc><![CDATA[<raw>]]></desc><g/></svg:svg>");
    ASSERT_TRUE(root);
    EXPECT_EQ("svg", root->name);
    EXPECT_EQ("svg", root->prefix);
    EXPECT_EQ("1", *root->attr("a"));
    EXPECT_EQ("#p", *root->attr("xlink:href"));
    ASSERT_EQ(3u, root->children.size());
    EXPECT_EQ("T & \xC3\xA9", root->child("title")->text);
    EXPECT_EQ("<raw>", root->child("desc")->text);
    EXPECT_EQ(nullptr, root->attr("b"));
}

TEST(SvgXml, BrokenXmlGivesNothing) {
    EXPECT_FALSE(curvy::svg::parseXml("<svg><g></svg>"));
    EXPECT_FALSE(curvy::svg::parseXml("<svg a=1/>"));
    EXPECT_FALSE(curvy::svg::parseXml("<svg>"));
    EXPECT_FALSE(curvy::svg::parseXml("just text"));
}

TEST(SvgXml, SimpleStyleRulesAreFoldedIntoEachElement) {
    const auto root = curvy::svg::parseXml(
        "<svg><style>/* x */ rect { fill: red } .a, #b { stroke: blue } g rect { fill: green } @media print { rect { fill: black } }</style>"
        "<rect class='z a' style='fill: lime'/><circle id='b'/></svg>");
    ASSERT_TRUE(root);
    EXPECT_EQ(2u, curvy::svg::applyStyleRules(*root)) << "the descendant selector and the @media block";
    const std::string rect = *root->children[1]->attr("style");
    EXPECT_LT(rect.find("fill: red"), rect.find("fill: lime")) << "the element's own style comes last, so it wins";
    EXPECT_NE(std::string::npos, rect.find("stroke: blue"));
    EXPECT_EQ("stroke: blue;", *root->children[2]->attr("style"));
}

TEST(SvgSyntax, LengthsAreInPixels) {
    double v = 0.0;
    ASSERT_TRUE(curvy::svg::parseLength("10", v));
    EXPECT_DOUBLE_EQ(10.0, v);
    ASSERT_TRUE(curvy::svg::parseLength(" 1in ", v));
    EXPECT_DOUBLE_EQ(96.0, v);
    ASSERT_TRUE(curvy::svg::parseLength("72pt", v));
    EXPECT_DOUBLE_EQ(96.0, v);
    ASSERT_TRUE(curvy::svg::parseLength("25.4mm", v));
    EXPECT_DOUBLE_EQ(96.0, v);
    ASSERT_TRUE(curvy::svg::parseLength("50%", v, 300.0));
    EXPECT_DOUBLE_EQ(150.0, v);
    EXPECT_FALSE(curvy::svg::parseLength("12furlongs", v));
    EXPECT_FALSE(curvy::svg::parseLength("auto", v));
}

TEST(SvgSyntax, ColoursInEveryForm) {
    const auto matches = [](const std::optional<newui::Color>& c, float r, float g, float b, float a) {
        return c && std::fabs(c->r - r) < 0.003f && std::fabs(c->g - g) < 0.003f && std::fabs(c->b - b) < 0.003f && std::fabs(c->a - a) < 0.003f;
    };
    EXPECT_TRUE(matches(curvy::svg::parseColor("#f00"), 1, 0, 0, 1));
    EXPECT_TRUE(matches(curvy::svg::parseColor("#00FF0080"), 0, 1, 0, 128.0f / 255.0f));
    EXPECT_TRUE(matches(curvy::svg::parseColor("rgb(0, 0, 255)"), 0, 0, 1, 1));
    EXPECT_TRUE(matches(curvy::svg::parseColor("rgba(100%,0%,0%,0.5)"), 1, 0, 0, 0.5f));
    EXPECT_TRUE(matches(curvy::svg::parseColor("hsl(120, 100%, 50%)"), 0, 1, 0, 1));
    EXPECT_TRUE(matches(curvy::svg::parseColor("RebeccaPurple"), 0x66 / 255.0f, 0x33 / 255.0f, 0x99 / 255.0f, 1));
    EXPECT_TRUE(matches(curvy::svg::parseColor("transparent"), 0, 0, 0, 0));
    EXPECT_FALSE(curvy::svg::parseColor("none"));
    EXPECT_FALSE(curvy::svg::parseColor("currentColor"));
    EXPECT_FALSE(curvy::svg::parseColor("#12"));
}

TEST(SvgSyntax, TransformListsNestLikeSvg) {
    const Matrix2D m = curvy::svg::parseTransform("translate(10,20) scale(2)");
    auto [x, y] = m.apply(1.0, 1.0);
    EXPECT_DOUBLE_EQ(12.0, x);
    EXPECT_DOUBLE_EQ(22.0, y);

    const Matrix2D r = curvy::svg::parseTransform("rotate(90 10 0)");
    const auto [rx, ry] = r.apply(20.0, 0.0);
    EXPECT_NEAR(10.0, rx, 1e-9);
    EXPECT_NEAR(10.0, ry, 1e-9);

    bool complete = true;
    const Matrix2D partial = curvy::svg::parseTransform("translate(5) wobble(3)", &complete);
    EXPECT_FALSE(complete);
    EXPECT_DOUBLE_EQ(5.0, partial.e);
}

TEST(SvgSyntax, PathDataBecomesPolylinesOrCubics) {
    BLPath path;
    ASSERT_TRUE(curvy::svg::parsePathData("M0 0 H10 V10 h-10 z m20 0 l5 5", path));
    std::vector<curvy::svg::Subpath> parts = curvy::svg::subpathsOf(path);
    ASSERT_EQ(2u, parts.size());
    EXPECT_FALSE(parts[0].cubic);
    EXPECT_TRUE(parts[0].closed);
    EXPECT_EQ(4u, parts[0].points.size());
    EXPECT_FALSE(parts[1].closed);
    EXPECT_DOUBLE_EQ(20.0, parts[1].points[0].x) << "a move after Z is relative to the subpath start";
    EXPECT_DOUBLE_EQ(25.0, parts[1].points[1].x);

    BLPath curved;
    ASSERT_TRUE(curvy::svg::parsePathData("M0,0 L10,0 Q20,0 20,10 Z", curved));
    parts = curvy::svg::subpathsOf(curved);
    ASSERT_EQ(1u, parts.size());
    EXPECT_TRUE(parts[0].cubic);
    EXPECT_TRUE(parts[0].closed);
    EXPECT_EQ(9u, parts[0].points.size()) << "three segments (line, quad, the closing line), 3 points each";
    EXPECT_NEAR(10.0 + 20.0 / 3.0, parts[0].points[4].x, 1e-9) << "the quad's first handle, raised to a cubic";

    BLPath arc;
    ASSERT_TRUE(curvy::svg::parsePathData("M0 0 A10 10 0 0 1 20 0", arc));
    parts = curvy::svg::subpathsOf(arc);
    ASSERT_EQ(1u, parts.size());
    EXPECT_TRUE(parts[0].cubic);
    EXPECT_EQ(1u, parts[0].points.size() % 3);

    BLPath broken;
    EXPECT_FALSE(curvy::svg::parsePathData("M0 0 L10 10 L oops", broken));
    EXPECT_EQ(1u, curvy::svg::subpathsOf(broken).size()) << "what came before the error is kept";
}

TEST_F(SvgImport, TheFormatRecognisesSvgByItsFirstBytes) {
    EXPECT_TRUE(format_.recognises("<?xml version=\"1.0\"?>\n<svg xmlns=..."));
    EXPECT_FALSE(format_.recognises("%PDF-1.7"));
    EXPECT_EQ("svg", format_.info().id);
}

TEST_F(SvgImport, AFileThatIsNotSvgLeavesTheDocumentAsItWas) {
    const std::size_t nodes = doc_.network().nodeIds().size();
    IoResult result = import("<svg><g></svg>");
    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.problem.empty());
    result = import("<html><body/></html>");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(std::string::npos, result.problem.find("<html>"));
    EXPECT_EQ(nodes, doc_.network().nodeIds().size());
}

TEST_F(SvgImport, ThePageComesFromWidthHeightAndViewBox) {
    const IoResult imported = import(svgOf("", R"~(width="200mm" height="1in" viewBox="0 0 10 10")~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    EXPECT_NEAR(200.0 / 25.4 * 72.0, doc_.pageWidth(), 1e-3);
    EXPECT_NEAR(72.0, doc_.pageHeight(), 1e-3);
    EXPECT_EQ(0u, doc_.undoStack().depth()) << "an import is not something to undo";
}

TEST_F(SvgImport, ShapesBecomeLiveShapesOrPathsInALayer) {
    const IoResult result = import(svgOf(R"~(<rect id="box" x="10" y="10" width="30" height="20" rx="4"/>
        <circle cx="50" cy="50" r="5"/><ellipse cx="1" cy="2" rx="3" ry="4"/><line x1="0" y1="0" x2="10" y2="10" stroke="black"/>
        <polygon points="0,0 10,0 10,10"/><path d="M0 0 C 5 0 10 5 10 10"/><rect x="0" y="0" width="0" height="5"/>)~"));
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_TRUE(result.warnings.empty());
    ASSERT_EQ(std::vector<std::string>{"Layer1"}, objectNames(doc_.network()));
    Network& layer = object("Layer1")->network();
    EXPECT_EQ((std::vector<std::string>{"box", "circle", "ellipse", "line", "path", "polygon"}), objectNames(layer))
        << "the empty rect draws nothing and is left out";

    Network& box = object("box", &layer)->network();
    jitnodes::Node* rect = nodeOfType(box, "rect");
    ASSERT_NE(nullptr, rect);
    EXPECT_FLOAT_EQ(30.0f, rect->getFloat("width"));
    EXPECT_FLOAT_EQ(4.0f, rect->getFloat("radius"));
    EXPECT_NE(nullptr, nodeOfType(box, curvy::fillNodeType));
    EXPECT_EQ(nullptr, nodeOfType(box, curvy::strokeNodeType));

    EXPECT_FLOAT_EQ(5.0f, nodeOfType(object("circle", &layer)->network(), "ellipse")->getFloat("ry"));
    Network& line = object("line", &layer)->network();
    EXPECT_EQ(nullptr, nodeOfType(line, curvy::fillNodeType)) << "a line has no fill";
    EXPECT_NE(nullptr, nodeOfType(line, curvy::strokeNodeType));

    jitnodes::Node* curve = nodeOfType(object("path", &layer)->network(), "geometry");
    ASSERT_NE(nullptr, curve);
    const jitnodes::GeometryHandle& geometry = curve->geometryParam("geometry");
    ASSERT_EQ(1u, geometry->primitives().size());
    EXPECT_EQ(jitnodes::PrimKind::cubic, geometry->primitives()[0].kind);
    EXPECT_EQ(4u, geometry->primitives()[0].count);
    const jitnodes::GeometryHandle& triangle = nodeOfType(object("polygon", &layer)->network(), "geometry")->geometryParam("geometry");
    EXPECT_EQ(jitnodes::PrimKind::polyline, triangle->primitives()[0].kind);
    EXPECT_TRUE(triangle->primitives()[0].closed);
}

TEST_F(SvgImport, TransformsLandOnTheObjectsAndThePageIsInPoints) {
    const IoResult imported = import(svgOf(R"~(<g id="outer" transform="translate(100 0)"><rect id="r" x="0" y="0" width="10" height="10" transform="scale(2)"/></g>)~",
                             R"~(width="400" height="400")~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    ObjectNode* layer = object("Layer1");
    ASSERT_NE(nullptr, layer);
    EXPECT_FLOAT_EQ(0.75f, layer->getFloat("sx")) << "the top level carries the pixel-to-point scale";
    ObjectNode* outer = object("outer", &layer->network());
    ASSERT_NE(nullptr, outer);
    EXPECT_FLOAT_EQ(100.0f, outer->getFloat("tx"));
    ObjectNode* r = object("r", &outer->network());
    ASSERT_NE(nullptr, r);
    EXPECT_FLOAT_EQ(2.0f, r->getFloat("sx"));
    EXPECT_FLOAT_EQ(2.0f, r->getFloat("sy"));

    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(artworkBox(x0, y0, x1, y1));
    EXPECT_NEAR(75.0, x0, 1e-3);
    EXPECT_NEAR(0.0, y0, 1e-3);
    EXPECT_NEAR(90.0, x1, 1e-3);
    EXPECT_NEAR(15.0, y1, 1e-3);
}

TEST_F(SvgImport, TheViewBoxIsFittedToTheViewport) {
    const IoResult imported = import(svgOf(R"~(<rect x="0" y="0" width="10" height="10"/>)~", R"~(width="200" height="100" viewBox="0 0 10 10")~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(artworkBox(x0, y0, x1, y1));
    EXPECT_NEAR(37.5, x0, 1e-3) << "xMidYMid meet: a 100 px square centred in 200 px, in points";
    EXPECT_NEAR(112.5, x1, 1e-3);
    EXPECT_NEAR(75.0, y1, 1e-3);
}

TEST_F(SvgImport, InkscapeLayersBecomeLayersAndTheRestItsOwnLayer) {
    const IoResult imported = import(svgOf(R"~(<rect id="loose" width="5" height="5"/>
        <g inkscape:groupmode="layer" inkscape:label="Sky &amp; Sea" id="layer1" style="display:none"><circle r="2"/></g>
        <g inkscape:groupmode="layer" inkscape:label="Ink" sodipodi:insensitive="true" opacity="0.5" style="mix-blend-mode:multiply"/>
        <g id="grp"><title>Group title</title><rect width="1" height="1"/></g>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    EXPECT_EQ((std::vector<std::string>{"Ink", "Layer1", "Layer2", "layer1"}), objectNames(doc_.network()));
    ObjectNode* sky = object("layer1");
    EXPECT_TRUE(sky->bypassed());
    EXPECT_TRUE(hasTag(*sky, "label:Sky & Sea"));
    ObjectNode* ink = object("Ink");
    EXPECT_FLOAT_EQ(1.0f, ink->getFloat("locked"));
    EXPECT_FLOAT_EQ(0.5f, ink->getFloat("opacity"));
    EXPECT_FLOAT_EQ(1.0f, ink->getFloat("blend"));
    EXPECT_FALSE(hasTag(*ink, "label:Ink")) << "the label is kept only where it differs from the name";
    ObjectNode* grp = object("grp", &object("Layer2")->network());
    ASSERT_NE(nullptr, grp) << "content after a layer goes into a new layer";
    EXPECT_TRUE(hasTag(*grp, "label:Group title"));
}

TEST_F(SvgImport, StylesAreInheritedAndFoldedIntoTheLooks) {
    const IoResult imported = import(svgOf(R"~(<style>.s { stroke: #00f }</style>
        <g fill="red" fill-opacity="0.5" stroke-width="4" transform="scale(2)"><path id="p" class="s" d="M0 0 L10 0 L0 10 Z" fill-rule="evenodd"/>
        <rect id="h" width="1" height="1" visibility="hidden" style="fill:currentColor;color:lime"/></g>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    Network& layer = object("Layer1")->network();
    ObjectNode* group = nullptr;
    for (const std::string& name : objectNames(layer)) {
        group = object(name, &layer);
    }
    ASSERT_NE(nullptr, group);
    Network& p = object("p", &group->network())->network();
    jitnodes::Node* fill = nodeOfType(p, curvy::fillNodeType);
    ASSERT_NE(nullptr, fill);
    EXPECT_FLOAT_EQ(1.0f, fill->getFloat("r"));
    EXPECT_FLOAT_EQ(0.5f, fill->getFloat("alpha"));
    EXPECT_FLOAT_EQ(1.0f, fill->getFloat("evenOdd"));
    jitnodes::Node* stroke = nodeOfType(p, curvy::strokeNodeType);
    ASSERT_NE(nullptr, stroke);
    EXPECT_FLOAT_EQ(1.0f, stroke->getFloat("b"));
    EXPECT_FLOAT_EQ(4.0f * 2.0f * 0.75f, stroke->getFloat("width")) << "the stroke width is scaled by the whole transform to the page";

    jitnodes::Node* hidden = nodeOfType(object("h", &group->network())->network(), curvy::fillNodeType);
    ASSERT_NE(nullptr, hidden);
    EXPECT_FLOAT_EQ(1.0f, hidden->getFloat("g"));
    EXPECT_FLOAT_EQ(0.0f, hidden->getFloat("visible"));
}

TEST_F(SvgImport, UseIsFollowedAndPlaced) {
    const IoResult imported = import(svgOf(R"~(<defs><rect id="dot" width="2" height="2"/>
        <symbol id="sym" viewBox="0 0 10 10"><circle id="c" cx="5" cy="5" r="5"/></symbol>
        <g id="loop"><use href="#loop"/></g></defs>
        <use xlink:href="#dot" x="10" y="20"/><use href="#sym" width="20" height="20"/><use href="#missing"/>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    Network& layer = object("Layer1")->network();
    ObjectNode* dot = object("dot", &layer);
    ASSERT_NE(nullptr, dot);
    EXPECT_FLOAT_EQ(10.0f, dot->getFloat("tx"));
    EXPECT_FLOAT_EQ(20.0f, dot->getFloat("ty"));
    ObjectNode* symbol = object("Group1", &layer);
    ASSERT_NE(nullptr, symbol);
    EXPECT_FLOAT_EQ(2.0f, symbol->getFloat("sx")) << "the symbol's viewBox is fitted to the use's size";
    EXPECT_NE(nullptr, object("c", &symbol->network()));
}

TEST_F(SvgImport, WhatCurvyCannotDrawIsCountedOnceForEachKind) {
    const IoResult result = import(svgOf(R"~(<defs><linearGradient id="g"><stop offset="0" stop-color="#000"/><stop offset="1" stop-color="#fff"/></linearGradient>
        <pattern id="pt"/></defs>
        <text>hi</text><text>there</text><image href="x.png"/>
        <rect id="grad" width="1" height="1" fill="url(#g)"/><rect width="1" height="1" fill="url(#pt) blue"/>
        <path d="M0 0 L1 1" stroke="black" stroke-dasharray="2 2" stroke-linecap="round"/><blink/>
        <rect width="1" height="1" transform="scale(0)"/><rect width="1" height="1" fill="nonsense"/>)~"));
    ASSERT_TRUE(result.ok);
    const auto mentions = [&result](const std::string& text) {
        return std::count_if(result.warnings.begin(), result.warnings.end(), [&text](const std::string& line) { return line.find(text) == 0; });
    };
    EXPECT_EQ(1, mentions("2 text elements"));
    EXPECT_EQ(1, mentions("1 image"));
    EXPECT_EQ(1, mentions("1 gradient"));
    EXPECT_EQ(1, mentions("1 pattern"));
    EXPECT_EQ(1, mentions("1 dashed stroke"));
    EXPECT_EQ(1, mentions("1 stroke with round"));
    EXPECT_EQ(1, mentions("1 unknown element"));
    EXPECT_EQ(1, mentions("1 element whose transform flattens it"));
    EXPECT_EQ(1, mentions("1 colour"));
    EXPECT_EQ(9u, result.warnings.size());

    jitnodes::Node* fill = nodeOfType(object("grad", &object("Layer1")->network())->network(), curvy::fillNodeType);
    ASSERT_NE(nullptr, fill);
    EXPECT_NEAR(0.5f, fill->getFloat("r"), 1e-6f) << "a gradient is drawn as the average of its stops";
}

TEST_F(SvgImport, NamesAreMadeUniqueIdentifiersAndKeepUtf8Labels) {
    const IoResult imported = import(svgOf(u8"<rect id=\"caf\u00e9 one\" width=\"1\" height=\"1\"/><rect inkscape:label=\"caf\u00e9 one\" width=\"1\" height=\"1\"/>"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    Network& layer = object("Layer1")->network();
    const std::vector<std::string> names = objectNames(layer);
    ASSERT_EQ(2u, names.size());
    EXPECT_NE(names[0], names[1]);
    for (const std::string& name : names) {
        EXPECT_EQ(curvy::identifierOf(name), name);
        EXPECT_TRUE(hasTag(*object(name, &layer), u8"label:caf\u00e9 one") || name == curvy::identifierOf(u8"caf\u00e9 one"));
    }
}

TEST_F(SvgImport, TitleDescriptionAndDublinCoreFillTheMetadata) {
    const IoResult imported = import(svgOf(R"~(<title>Harbour</title><desc>Boats at dawn</desc>
        <metadata><rdf:RDF xmlns:rdf="r" xmlns:cc="c" xmlns:dc="d"><cc:Work>
          <dc:creator><cc:Agent><dc:title>Ana</dc:title></cc:Agent></dc:creator>
          <dc:subject><rdf:Bag><rdf:li>sea</rdf:li><rdf:li>boat</rdf:li></rdf:Bag></dc:subject>
          <dc:rights><cc:Agent><dc:title>CC0</dc:title></cc:Agent></dc:rights>
          <dc:date>2024-05-01</dc:date>
          <cc:license rdf:resource="https://creativecommons.org/publicdomain/zero/1.0/"/>
        </cc:Work></rdf:RDF></metadata>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    const curvy::DocumentMetadata& meta = doc_.metadata();
    EXPECT_EQ("Harbour", meta.title);
    EXPECT_EQ("Boats at dawn", meta.description);
    EXPECT_EQ(std::vector<std::string>{"Ana"}, meta.authors);
    EXPECT_EQ((std::vector<std::string>{"sea", "boat"}), meta.keywords);
    EXPECT_EQ("CC0", meta.copyright);
    EXPECT_EQ("https://creativecommons.org/publicdomain/zero/1.0/", meta.licence);
    EXPECT_EQ("2024-05-01", meta.created.substr(0, 10));
}

TEST_F(SvgImport, AnInkscapeFileOpensThroughTheRegistry) {
    curvy::FormatRegistry registry;
    curvy::addStandardFormats(registry);
    const std::filesystem::path file = std::filesystem::path(__FILE__).parent_path() / "data" / "svg" / "inkscapeLayers.svg";
    const IoResult result = registry.importFile(file.u8string(), doc_, curvy::FormatOptions(), progress_);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ((std::vector<std::string>{"1 text element skipped (curvy has no text yet)", "1 gradient drawn as a flat average colour",
                                        "1 stroke with round or square caps or joins drawn with butt caps and miter joins"}),
              result.warnings);
    EXPECT_NEAR(595.276, doc_.pageWidth(), 0.01) << "210 mm in points";
    EXPECT_EQ("Lighthouse", doc_.metadata().title);
    EXPECT_EQ(std::vector<std::string>{"Test Author"}, doc_.metadata().authors);

    EXPECT_EQ((std::vector<std::string>{"layer1", "layer2"}), objectNames(doc_.network()));
    ObjectNode* background = object("layer1");
    EXPECT_FLOAT_EQ(1.0f, background->getFloat("locked"));
    EXPECT_TRUE(hasTag(*background, "label:Background"));
    ObjectNode* tower = object("layer2");
    EXPECT_NEAR(10.0 * 72.0 / 25.4, tower->getFloat("tx"), 1e-3) << "the layer's transform, in points (one user unit is a millimetre)";
    EXPECT_NEAR(72.0 / 25.4, tower->getFloat("sx"), 1e-4);
    EXPECT_EQ((std::vector<std::string>{"g1", "path2"}), objectNames(tower->network()));
    ObjectNode* lamp = object("path1", &object("g1", &tower->network())->network());
    ASSERT_NE(nullptr, lamp);
    jitnodes::Node* stroke = nodeOfType(lamp->network(), curvy::strokeNodeType);
    ASSERT_NE(nullptr, stroke);
    EXPECT_NEAR(0.5 * 72.0 / 25.4, stroke->getFloat("width"), 1e-4);
    EXPECT_NE(nullptr, nodeOfType(lamp->network(), "ellipse"));
}

TEST_F(SvgImport, AnImportRunsOnAWorkerIntoAScratchDocument) {
    std::string body;
    for (int i = 0; i < 200; ++i) {
        body += "<rect id=\"r" + std::to_string(i) + "\" x=\"" + std::to_string(i) + "\" width=\"1\" height=\"1\"/>";
    }
    const std::string text = svgOf(body);
    IoResult result;
    std::thread worker([&]() {
        result = import(text);
    });
    worker.join();
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ(200u, objectNames(object("Layer1")->network()).size());
    EXPECT_FLOAT_EQ(1.0f, progress_.fraction());
}

TEST_F(SvgImport, ACancelledImportLeavesTheDocumentAsItWas) {
    const std::size_t nodes = doc_.network().nodeIds().size();
    progress_.cancel();
    EXPECT_THROW(import(svgOf(R"~(<rect width="1" height="1"/>)~")), curvy::TaskCancelled);
    EXPECT_EQ(nodes, doc_.network().nodeIds().size());
    EXPECT_EQ(0u, doc_.undoStack().depth());
}

