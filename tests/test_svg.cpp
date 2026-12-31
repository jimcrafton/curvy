#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/io/pathgeometry.h"
#include "curvy/io/svg/svgsyntax.h"
#include "curvy/io/svg/svgxml.h"
#include "curvy/ui/panels/outlinetree.h"

#include "testowner.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
    std::vector<curvy::Subpath> parts = curvy::subpathsOf(path);
    ASSERT_EQ(2u, parts.size());
    EXPECT_FALSE(parts[0].cubic);
    EXPECT_TRUE(parts[0].closed);
    EXPECT_EQ(4u, parts[0].points.size());
    EXPECT_FALSE(parts[1].closed);
    EXPECT_DOUBLE_EQ(20.0, parts[1].points[0].x) << "a move after Z is relative to the subpath start";
    EXPECT_DOUBLE_EQ(25.0, parts[1].points[1].x);

    BLPath curved;
    ASSERT_TRUE(curvy::svg::parsePathData("M0,0 L10,0 Q20,0 20,10 Z", curved));
    parts = curvy::subpathsOf(curved);
    ASSERT_EQ(1u, parts.size());
    EXPECT_TRUE(parts[0].cubic);
    EXPECT_TRUE(parts[0].closed);
    EXPECT_EQ(9u, parts[0].points.size()) << "three segments (line, quad, the closing line), 3 points each";
    EXPECT_NEAR(10.0 + 20.0 / 3.0, parts[0].points[4].x, 1e-9) << "the quad's first handle, raised to a cubic";

    BLPath arc;
    ASSERT_TRUE(curvy::svg::parsePathData("M0 0 A10 10 0 0 1 20 0", arc));
    parts = curvy::subpathsOf(arc);
    ASSERT_EQ(1u, parts.size());
    EXPECT_TRUE(parts[0].cubic);
    EXPECT_EQ(1u, parts[0].points.size() % 3);

    BLPath broken;
    EXPECT_FALSE(curvy::svg::parsePathData("M0 0 L10 10 L oops", broken));
    EXPECT_EQ(1u, curvy::subpathsOf(broken).size()) << "what came before the error is kept";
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
    EXPECT_FLOAT_EQ(30.0f * 0.75f, rect->getFloat("width")) << "in points";
    EXPECT_FLOAT_EQ(4.0f * 0.75f, rect->getFloat("radius"));
    EXPECT_NE(nullptr, nodeOfType(box, curvy::fillNodeType));
    EXPECT_EQ(nullptr, nodeOfType(box, curvy::strokeNodeType));

    EXPECT_FLOAT_EQ(5.0f * 0.75f, nodeOfType(object("circle", &layer)->network(), "ellipse")->getFloat("ry"));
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
    EXPECT_FLOAT_EQ(1.0f, layer->getFloat("sx")) << "pixels are converted to points in the numbers, not put on the layer";
    ObjectNode* outer = object("outer", &layer->network());
    ASSERT_NE(nullptr, outer);
    EXPECT_FLOAT_EQ(75.0f, outer->getFloat("tx")) << "100 px in points";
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

    ObjectNode* hiddenShape = object("h", &group->network());
    ASSERT_NE(nullptr, hiddenShape);
    EXPECT_TRUE(hiddenShape->bypassed()) << "visibility:hidden hides the shape object itself";
    jitnodes::Node* hidden = nodeOfType(hiddenShape->network(), curvy::fillNodeType);
    ASSERT_NE(nullptr, hidden);
    EXPECT_FLOAT_EQ(1.0f, hidden->getFloat("g"));
    EXPECT_FLOAT_EQ(1.0f, hidden->getFloat("visible")) << "the look nodes are left alone";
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
    EXPECT_FLOAT_EQ(7.5f, dot->getFloat("tx"));
    EXPECT_FLOAT_EQ(15.0f, dot->getFloat("ty"));
    ObjectNode* shown = object("sym", &layer);
    ASSERT_NE(nullptr, shown);
    EXPECT_FLOAT_EQ(2.0f, shown->getFloat("sx")) << "the symbol's viewBox is fitted to the use's size";
    ASSERT_EQ(2u, doc_.symbols().size()) << "the unused loop makes none";
    ObjectNode* symbol = object("sym", &doc_.network());
    ASSERT_NE(nullptr, symbol);
    EXPECT_NE(nullptr, object("c", &symbol->network()));
    EXPECT_EQ(1u, doc_.instancesOf(curvy::NodeRef(symbol->id())).size());
}

TEST_F(SvgImport, UsesOfOneElementAreInstancesOfOneSymbol) {
    const IoResult imported = import(svgOf(R"~(<symbol id="sym" viewBox="0 0 10 10"><circle id="c" cx="5" cy="5" r="5" fill="red"/><use href="#bit" x="1"/></symbol>
        <rect id="bit" width="2" height="2" fill="blue"/>
        <use href="#sym" width="20" height="20"/><use id="big" href="#sym" x="40" width="40" height="40" opacity="0.5" transform="translate(0 10)"/>
        <use href="#bit" x="50"/><use href="other.svg#x"/>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    EXPECT_EQ((std::vector<std::string>{"1 <use> of something in another file skipped"}), imported.warnings);
    ASSERT_EQ(2u, doc_.symbols().size());
    ObjectNode* sym = object("sym");
    ObjectNode* bit = object("bit");
    ASSERT_NE(nullptr, sym);
    ASSERT_NE(nullptr, bit);
    EXPECT_EQ(2u, doc_.instancesOf(curvy::NodeRef(sym->id())).size());
    EXPECT_EQ(2u, doc_.instancesOf(curvy::NodeRef(bit->id())).size()) << "one of them in the other symbol";
    ObjectNode* big = object("big", &object("Layer1")->network());
    ASSERT_NE(nullptr, big);
    EXPECT_FLOAT_EQ(4.0f, big->getFloat("sx"));
    EXPECT_FLOAT_EQ(30.0f, big->getFloat("tx"));
    EXPECT_FLOAT_EQ(7.5f, big->getFloat("ty"));
    EXPECT_FLOAT_EQ(0.5f, big->getFloat("opacity"));
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(artworkBox(x0, y0, x1, y1));
    EXPECT_NEAR(60.0, x1, 0.01);
    EXPECT_NEAR(37.5, y1, 0.01);
}

TEST_F(SvgImport, UsesWithAnotherLookOrAnotherStrokeSizeGetASymbolOfTheirOwn) {
    const IoResult imported = import(svgOf(R"~(<defs><circle id="c" r="5"/><circle id="ring" r="5" stroke="black" stroke-width="2"/></defs>
        <use href="#c" fill="red"/><use href="#c" fill="blue"/><use href="#c" fill="red" x="20"/>
        <use href="#ring" x="50"/><use href="#ring" transform="translate(50 50) scale(2)"/>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    std::vector<std::string> labels;
    for (const curvy::NodeRef& symbol : doc_.symbols()) {
        labels.push_back(curvy::objectLabel(doc_.node(symbol)));
    }
    std::sort(labels.begin(), labels.end());
    EXPECT_EQ((std::vector<std::string>{"c", "c 2", "ring", "ring 2"}), labels);
    ASSERT_EQ(1u, imported.warnings.size());
    EXPECT_EQ(0u, imported.warnings[0].find("1 <use> at another size"));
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
    EXPECT_EQ(2u, doc_.texts().size());
    EXPECT_EQ(1, mentions("1 image"));
    EXPECT_EQ(1, mentions("1 gradient"));
    EXPECT_EQ(1, mentions("1 pattern"));
    EXPECT_EQ(1, mentions("1 dashed stroke"));
    EXPECT_EQ(1, mentions("1 stroke with round"));
    EXPECT_EQ(1, mentions("1 unknown element"));
    EXPECT_EQ(1, mentions("1 element whose transform flattens it"));
    EXPECT_EQ(1, mentions("1 colour"));
    EXPECT_EQ(8u, result.warnings.size());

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
    EXPECT_EQ((std::vector<std::string>{"1 gradient drawn as a flat average colour",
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
    EXPECT_FLOAT_EQ(1.0f, tower->getFloat("sx")) << "millimetres are converted into the numbers";
    EXPECT_EQ((std::vector<std::string>{"g1", "path2", "text1"}), objectNames(tower->network()));
    ObjectNode* lamp = object("path1", &object("g1", &tower->network())->network());
    ASSERT_NE(nullptr, lamp);
    jitnodes::Node* stroke = nodeOfType(lamp->network(), curvy::strokeNodeType);
    ASSERT_NE(nullptr, stroke);
    EXPECT_NEAR(0.5 * 72.0 / 25.4, stroke->getFloat("width"), 1e-4);
    EXPECT_NE(nullptr, nodeOfType(lamp->network(), "ellipse"));
}

namespace {

    // The same drawing under four roots: plain px, mm with a viewBox, a viewBox moved by its origin and the meet alignment, and a stretch.
    const char* const kUnitsBody = R"~(<rect id="box" x="10" y="20" width="30" height="15" rx="3" stroke="#000" stroke-width="2"/>
        <circle cx="60" cy="60" r="10"/><ellipse cx="20" cy="70" rx="8" ry="4" transform="rotate(30 20 70)"/>
        <line x1="5" y1="5" x2="80" y2="40" stroke="red" stroke-width="1.5"/>
        <g id="slanted" transform="translate(40 10) rotate(15) skewX(10)"><path d="M0 0 C10 0 20 10 20 20 L0 20 Z"/>
          <rect x="2" y="2" width="5" height="5" transform="scale(2 1)"/></g>
        <g inkscape:groupmode="layer" id="L2" transform="translate(5 5)"><polygon points="0,0 10,0 5,8"/></g>)~";

    struct UnitsCase {
        const char* name;
        const char* root;
        double scale;   // points per user unit
    };
    const UnitsCase kUnitsCases[] = {
        {"px", R"~(width="100" height="100")~", 0.75},
        {"mm", R"~(width="100mm" height="80mm" viewBox="0 0 100 80")~", 72.0 / 25.4},
        {"translated", R"~(width="200" height="100" viewBox="-20 -10 100 100")~", 0.75},
        {"stretched", R"~(width="200" height="100" viewBox="0 0 100 100" preserveAspectRatio="none")~", 0.0},
    };

    std::filesystem::path cookedSnapshot(const char* name) {
        return std::filesystem::path(__FILE__).parent_path() / "data" / "svg" / "cooked" / (std::string(name) + ".txt");
    }

    std::vector<double> cookedPoints(const jitnodes::GeometryHandle& art) {
        std::vector<double> values;
        if (!art) {
            return values;
        }
        for (std::size_t i = 0; i < art->pointCount(); ++i) {
            values.push_back(art->x()[i]);
            values.push_back(art->y()[i]);
        }
        return values;
    }

}

// The cooked points of each case against tests/data/svg/cooked/<case>.txt, recorded from the import as it was before units were converted
// into the geometry (CURVY_UPDATE_SVG_COOKED=1 records them again).
TEST_F(SvgImport, ConvertingUnitsLeavesTheCookedGeometryAsItWas) {
    for (const UnitsCase& unitsCase : kUnitsCases) {
        TestOwner owner;
        SketchDocument& doc = *owner.make<SketchDocument>();
        TaskProgress progress;
        const IoResult result = format_.read(svgOf(kUnitsBody, unitsCase.root), doc, curvy::FormatOptions(), progress);
        ASSERT_TRUE(result.ok) << unitsCase.name << ": " << result.problem;
        const std::vector<double> points = cookedPoints(doc.artwork());
        ASSERT_FALSE(points.empty()) << unitsCase.name;
        const std::filesystem::path file = cookedSnapshot(unitsCase.name);
        if (std::getenv("CURVY_UPDATE_SVG_COOKED") != nullptr) {
            std::filesystem::create_directories(file.parent_path());
            std::ofstream out(file);
            out.precision(9);
            for (const double value : points) {
                out << value << "\n";
            }
            continue;
        }
        std::ifstream in(file);
        ASSERT_TRUE(in.good()) << "no snapshot " << file.u8string();
        std::vector<double> expected;
        double value = 0.0;
        while (in >> value) {
            expected.push_back(value);
        }
        ASSERT_EQ(expected.size(), points.size()) << unitsCase.name;
        for (std::size_t i = 0; i < points.size(); ++i) {
            EXPECT_NEAR(expected[i], points[i], 1e-3) << unitsCase.name << " value " << i;
        }
    }
}

TEST_F(SvgImport, AnEvenRootIsConvertedIntoPointsAndAStretchStaysOnTheLayers) {
    for (const UnitsCase& unitsCase : kUnitsCases) {
        TestOwner owner;
        SketchDocument& doc = *owner.make<SketchDocument>();
        TaskProgress progress;
        const IoResult result = format_.read(svgOf(kUnitsBody, unitsCase.root), doc, curvy::FormatOptions(), progress);
        ASSERT_TRUE(result.ok) << unitsCase.name;
        Network& root = doc.network();
        ObjectNode* layer = curvy::objecttree::objectAt(root, root.findNode("Layer1"));
        ObjectNode* second = curvy::objecttree::objectAt(root, root.findNode("L2"));
        ASSERT_NE(nullptr, layer) << unitsCase.name;
        ASSERT_NE(nullptr, second) << unitsCase.name;
        const bool stretched = unitsCase.scale == 0.0;
        const bool warned = std::any_of(result.warnings.begin(), result.warnings.end(),
                                        [](const std::string& line) { return line.find("viewBox stretched unevenly") != std::string::npos; });
        EXPECT_EQ(stretched, warned) << unitsCase.name;
        if (stretched) {
            EXPECT_FLOAT_EQ(1.5f, layer->getFloat("sx")) << "200 px wide showing 100 units, in points";
            EXPECT_FLOAT_EQ(0.75f, layer->getFloat("sy"));
            continue;
        }
        for (const char* name : {"tx", "ty", "rot", "sx", "sy", "skew"}) {
            EXPECT_FLOAT_EQ(jitnodes::transformParamDefault(name), layer->getFloat(name)) << unitsCase.name << " " << name;
        }
        EXPECT_NEAR(5.0 * unitsCase.scale, second->getFloat("tx"), 1e-4) << unitsCase.name << ": the layer's own move, in points";
        EXPECT_FLOAT_EQ(1.0f, second->getFloat("sx")) << unitsCase.name;
        Network& box = curvy::objecttree::objectAt(layer->network(), layer->network().findNode("box"))->network();
        EXPECT_NEAR(30.0 * unitsCase.scale, nodeOfType(box, "rect")->getFloat("width"), 1e-4) << unitsCase.name;
        EXPECT_NEAR(3.0 * unitsCase.scale, nodeOfType(box, "rect")->getFloat("radius"), 1e-4) << unitsCase.name;
        EXPECT_NEAR(2.0 * unitsCase.scale, nodeOfType(box, curvy::strokeNodeType)->getFloat("width"), 1e-4) << unitsCase.name;
        ObjectNode* slanted = curvy::objecttree::objectAt(layer->network(), layer->network().findNode("slanted"));
        EXPECT_NEAR(15.0, slanted->getFloat("rot"), 1e-3) << unitsCase.name << ": turns and skews are unchanged";
        EXPECT_NEAR(10.0, slanted->getFloat("skew"), 1e-3) << unitsCase.name;
    }
}

TEST_F(SvgImport, HiddenLayersGroupsAndShapesAreBypassedAsTheOutlineEyeHidesThem) {
    const IoResult imported = import(svgOf(R"~(<g inkscape:groupmode="layer" id="offLayer" style="display:none"><rect id="inOff" width="1" height="1"/></g>
        <g inkscape:groupmode="layer" id="onLayer">
          <g id="offGroup" visibility="hidden"><rect id="inGroup" width="1" height="1"/></g>
          <rect id="offShape" width="1" height="1" style="display:none"/>
          <rect id="ghost" width="1" height="1" visibility="collapse"/>
          <rect id="shown" width="1" height="1" fill="red"/></g>)~"));
    ASSERT_TRUE(imported.ok) << imported.problem;
    Network& on = object("onLayer")->network();
    EXPECT_TRUE(object("offLayer")->bypassed());
    EXPECT_FALSE(object("onLayer")->bypassed());
    EXPECT_TRUE(object("offGroup", &on)->bypassed());
    EXPECT_FALSE(object("inGroup", &object("offGroup", &on)->network())->bypassed()) << "hidden with its group, not on its own";
    EXPECT_TRUE(object("offShape", &on)->bypassed());
    EXPECT_TRUE(object("ghost", &on)->bypassed());
    EXPECT_FALSE(object("shown", &on)->bypassed());
    EXPECT_FLOAT_EQ(1.0f, nodeOfType(object("offShape", &on)->network(), curvy::fillNodeType)->getFloat("visible")) << "looks untouched";

    curvy::SelectionModel selection(&doc_);
    std::map<std::string, bool> hidden;
    for (const curvy::OutlineRow& row : curvy::outlineDocumentRows(doc_, selection)) {
        if (row.kind != curvy::OutlineRow::Kind::Node && row.kind != curvy::OutlineRow::Kind::Link) {
            hidden[row.text] = row.hidden;
        }
    }
    EXPECT_TRUE(hidden["offLayer"]);
    EXPECT_FALSE(hidden["onLayer"]);
    EXPECT_TRUE(hidden["offGroup"]);
    EXPECT_TRUE(hidden["offShape"]);
    EXPECT_TRUE(hidden["ghost"]);
    EXPECT_FALSE(hidden["shown"]);
    EXPECT_EQ(1u, hidden.count("shown")) << "the shape has a row of its own";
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

// IO-2: the editor imports into a scratch document on a worker, then the shown document adopts it on the UI thread.
TEST_F(SvgImport, TheShownDocumentAdoptsAnImportAsAReplace) {
    const std::string body = R"~(<g inkscape:groupmode="layer" id="Ink" inkscape:label="Ink"><rect id="box" x="10" y="20" width="30" height="40" fill="#ff0000"/></g>)~";
    const std::string text = svgOf("<title>Boxes</title>" + body, R"~(width="200" height="100")~");
    IoResult result;
    std::thread worker([&]() {
        result = import(text);
    });
    worker.join();
    ASSERT_TRUE(result.ok) << result.problem;

    TestOwner owner;
    SketchDocument& shown = *owner.make<SketchDocument>();
    shown.newBlank("Old", 612.0f, 792.0f);
    shown.addLayer("Old layer");
    ASSERT_GT(shown.undoStack().depth(), 0u);
    const std::uint64_t replaces = shown.replaceCount();
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(artworkBox(x0, y0, x1, y1));
    const std::size_t points = doc_.artwork()->pointCount();
    shown.adoptImport(doc_, "boxes");

    EXPECT_EQ(replaces + 1, shown.replaceCount());
    EXPECT_EQ("boxes", shown.name());
    EXPECT_FALSE(shown.hasFilePath()) << "untitled: Save asks where";
    EXPECT_TRUE(shown.isModified()) << "closing it asks to save it";
    EXPECT_EQ(0u, shown.undoStack().depth());
    EXPECT_NEAR(150.0f, shown.pageWidth(), 0.01f);
    EXPECT_NEAR(75.0f, shown.pageHeight(), 0.01f);
    EXPECT_EQ("Boxes", shown.metadata().title);
    EXPECT_EQ(jitnodes::invalidNodeId, shown.network().findNode("Old_layer"));
    EXPECT_NE(jitnodes::invalidNodeId, shown.network().findNode("Ink"));

    const jitnodes::GeometryHandle adopted = shown.artwork();
    ASSERT_TRUE(adopted && adopted->pointCount() > 0);
    EXPECT_EQ(points, adopted->pointCount()) << "the shown document draws what the scratch one drew";
    EXPECT_EQ(jitnodes::invalidNodeId, doc_.network().findNode("Ink")) << "the graph was handed over";
    EXPECT_TRUE(doc_.itemsOf(curvy::kNoNode).empty()) << "the scratch document is blank and still works";
    EXPECT_TRUE(doc_.addLayer("Again").valid());

    shown.addLayer("After");
    EXPECT_EQ(1u, shown.undoStack().depth()) << "the adopted document edits and undoes as any other";
    shown.undoStack().undo();
    EXPECT_EQ(jitnodes::invalidNodeId, shown.network().findNode("After"));
    EXPECT_NE(jitnodes::invalidNodeId, shown.network().findNode("Ink"));
}

// IO-9: Place pastes the layers of the scratch document, copied on the worker, into the shown one.
TEST_F(SvgImport, AnImportIsPlacedOnTopOfTheLayersAsOneStep) {
    const std::string text = svgOf(
        R"~(<title>Boxes</title><g inkscape:groupmode="layer" id="Ink" inkscape:label="Ink"><g id="G"><rect id="box" x="10" y="20" width="30" height="40"/></g></g>
        <g inkscape:groupmode="layer" id="Top" inkscape:label="Top lines"><circle id="dot" cx="80" cy="80" r="4"/></g>)~");
    IoResult result;
    std::string items;
    std::thread worker([&]() {
        result = import(text);
        items = doc_.copyItems(doc_.itemsOf(curvy::kNoNode));
    });
    worker.join();
    ASSERT_TRUE(result.ok) << result.problem;
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(SketchDocument::copiedItemsBounds(items, x0, y0, x1, y1));

    TestOwner owner;
    SketchDocument& shown = *owner.make<SketchDocument>();
    shown.newBlank("Mine", 612.0f, 792.0f);
    const curvy::NodeRef ink = shown.addLayer("Ink");
    const std::string before = jitnodes::saveNetwork(shown.network());
    const std::size_t depth = shown.undoStack().depth();
    const std::vector<curvy::NodeRef> placed = shown.pasteItems(items, curvy::kNoNode, 100.0f, 50.0f, "Place boxes.svg");

    ASSERT_EQ(2u, placed.size());
    EXPECT_EQ((std::vector<curvy::NodeRef>{ink, placed[0], placed[1]}), shown.itemsOf(curvy::kNoNode)) << "on top, in the file's order";
    EXPECT_NE("Ink", shown.node(placed[0]).name()) << "the name was taken";
    EXPECT_EQ("Top lines", curvy::objectLabel(shown.node(placed[1])));
    EXPECT_NE(nullptr, object("G", &shown.networkOf(shown.scopeOfSubnet(placed[0])))) << "the group inside came along";
    double px0 = 0.0, py0 = 0.0, px1 = 0.0, py1 = 0.0;
    ASSERT_TRUE(SketchDocument::copiedItemsBounds(shown.copyItems(placed), px0, py0, px1, py1));
    EXPECT_NEAR(x0 + 100.0, px0, 0.01);
    EXPECT_NEAR(y0 + 50.0, py0, 0.01);
    EXPECT_NEAR(x1 + 100.0, px1, 0.01);
    EXPECT_NEAR(y1 + 50.0, py1, 0.01);
    EXPECT_EQ("Mine", shown.name());
    EXPECT_FLOAT_EQ(612.0f, shown.pageWidth());
    EXPECT_EQ("", shown.metadata().title) << "the metadata is not merged";

    EXPECT_EQ(depth + 1, shown.undoStack().depth());
    EXPECT_EQ("Place boxes.svg", shown.undoStack().undoDescription());
    shown.undoStack().undo();
    EXPECT_EQ(before, jitnodes::saveNetwork(shown.network()));
}

TEST_F(SvgImport, ALockedDocumentRefusesToAdoptAnImport) {
    ASSERT_TRUE(import(svgOf(R"~(<rect width="10" height="10"/>)~")).ok);
    TestOwner owner;
    SketchDocument& shown = *owner.make<SketchDocument>();
    shown.newBlank("Kept", 300.0f, 200.0f);
    const std::uint64_t replaces = shown.replaceCount();
    shown.runLocked([&](const SketchDocument&) {
        EXPECT_THROW(shown.adoptImport(doc_, "nope"), std::runtime_error);
    });
    EXPECT_EQ(replaces, shown.replaceCount());
    EXPECT_EQ("Kept", shown.name());
    EXPECT_THROW(shown.adoptImport(shown, "self"), std::runtime_error);
}

namespace {

    // A real file in tests/data/svg (README.md there says where each comes from) and what importing it gives today.
    struct RealFile {
        const char* name;
        std::vector<std::string> warnings;
        std::size_t containers;   // layers and groups
        std::size_t shapes;
        double pageWidth, pageHeight;
    };

    void countObjects(Network& net, std::size_t& containers, std::size_t& shapes) {
        for (const jitnodes::NodeId id : net.nodeIds()) {
            ObjectNode* object = curvy::objecttree::objectAt(net, id);
            if (object == nullptr) {
                continue;
            }
            if (curvy::objecttree::asShapeObject(*object) != nullptr) {
                ++shapes;
            } else {
                ++containers;
                countObjects(object->network(), containers, shapes);
            }
        }
    }

}

// The owner's CC0 files: each opens, with exactly these warnings (a change in them shows here), these many objects, and drawing on its page.
// The bounds may pass the page edge by 1%: the files' own art does (chinesePaintings' first path bulges to x = -3.6).
TEST_F(SvgImport, RealFilesOpenWithTheirWarningsAndStayOnTheirPage) {
    const RealFile files[] = {
        {"floralLineArt.svg", {"936 gradients drawn as a flat average colour"}, 2, 936, 1321.48, 1255.91},
        {"colorfulVortex.svg", {}, 2, 30171, 3838.0, 2700.0},
        {"chinesePaintings.svg", {}, 1, 826, 375.0, 480.0},
    };
    curvy::FormatRegistry registry;
    curvy::addStandardFormats(registry);
    for (const RealFile& file : files) {
        TestOwner owner;
        SketchDocument& doc = *owner.make<SketchDocument>();
        TaskProgress progress;
        const std::filesystem::path path = std::filesystem::path(__FILE__).parent_path() / "data" / "svg" / file.name;
        const auto start = std::chrono::steady_clock::now();
        const IoResult result = registry.importFile(path.u8string(), doc, curvy::FormatOptions(), progress);
        const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        ASSERT_TRUE(result.ok) << file.name << ": " << result.problem;
        EXPECT_EQ(file.warnings, result.warnings) << file.name;
        EXPECT_NEAR(file.pageWidth, doc.pageWidth(), 0.01) << file.name;
        EXPECT_NEAR(file.pageHeight, doc.pageHeight(), 0.01) << file.name;
        // Placed in another document (IO-9): the copy runs on the worker, the paste on the UI thread.
        const auto copyStart = std::chrono::steady_clock::now();
        const std::string items = doc.copyItems(doc.itemsOf(curvy::kNoNode));
        const auto pasteStart = std::chrono::steady_clock::now();
        SketchDocument& shown = *owner.make<SketchDocument>();
        shown.newBlank("Shown", doc.pageWidth(), doc.pageHeight());
        EXPECT_EQ(doc.itemsOf(curvy::kNoNode).size(), shown.pasteItems(items, curvy::kNoNode, 0.0f, 0.0f).size()) << file.name;
        const auto pasteEnd = std::chrono::steady_clock::now();
        EXPECT_EQ(doc.artwork()->pointCount(), shown.artwork()->pointCount()) << file.name;
        std::cout << "[ time ] " << file.name << ": " << std::chrono::duration_cast<std::chrono::milliseconds>(pasteStart - copyStart).count()
                  << " ms to copy, " << std::chrono::duration_cast<std::chrono::milliseconds>(pasteEnd - pasteStart).count() << " ms to paste" << std::endl;
        std::size_t containers = 0, shapes = 0;
        countObjects(doc.network(), containers, shapes);
        EXPECT_EQ(file.containers, containers) << file.name;
        EXPECT_EQ(file.shapes, shapes) << file.name;

        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
        const jitnodes::GeometryHandle art = doc.artwork();
        ASSERT_TRUE(art && art->pointCount() > 0) << file.name;
        x0 = x1 = art->x()[0];
        y0 = y1 = art->y()[0];
        for (std::size_t i = 1; i < art->pointCount(); ++i) {
            x0 = (std::min)(x0, double(art->x()[i]));
            y0 = (std::min)(y0, double(art->y()[i]));
            x1 = (std::max)(x1, double(art->x()[i]));
            y1 = (std::max)(y1, double(art->y()[i]));
        }
        const double slackX = doc.pageWidth() * 0.01, slackY = doc.pageHeight() * 0.01;
        EXPECT_GE(x0, -slackX) << file.name;
        EXPECT_GE(y0, -slackY) << file.name;
        EXPECT_LE(x1, doc.pageWidth() + slackX) << file.name;
        EXPECT_LE(y1, doc.pageHeight() + slackY) << file.name;
        EXPECT_GT(x1 - x0, doc.pageWidth() * 0.5) << file.name << ": the drawing fills a good part of its page";
        std::printf("[ time ] %s: %lld ms to import, %zu shapes\n", file.name, static_cast<long long>(took), shapes);
    }
}
