#include "curvy/document/pathediting.h"
#include "curvy/document/pathpoints.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/scripting/scriptconsole.h"
#include "pythonconsole.h"
#include "testowner.h"

#include <newui/undostack.h>

#include <gtest/gtest.h>

#include <cmath>
#include <string>

using curvy::NodeRef;
using curvy::PathPoints;
using curvy::PointType;
using jitnodes::Geometry;

namespace {

    Geometry geometryOf(const std::vector<BLPoint>& points, bool closed, bool cubic) {
        Geometry geometry;
        geometry.resizePoints(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            geometry.x()[i] = float(points[i].x);
            geometry.y()[i] = float(points[i].y);
        }
        jitnodes::Primitive prim;
        prim.count = std::uint32_t(points.size());
        prim.closed = closed;
        prim.kind = cubic ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline;
        geometry.addShapePrimitive(prim, "k");
        return geometry;
    }

    // Three anchors at (0, 0), (100, 0) and (200, 0); the middle one's handles reach 20 back and 40 on.
    Geometry wave() { return geometryOf({{0, 0}, {30, -30}, {80, 0}, {100, 0}, {140, 0}, {170, 30}, {200, 0}}, false, true); }

    Geometry square() { return geometryOf({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, true, false); }

    void expectAt(const BLPoint& got, double x, double y, double within = 1e-4) {
        EXPECT_NEAR(got.x, x, within);
        EXPECT_NEAR(got.y, y, within);
    }

    BLPoint onSegment(const PathPoints& points, std::size_t segment, double t) {
        BLPoint c[4];
        points.contours()[0].curve(segment, c);
        const double u = 1.0 - t;
        const double w[4] = {u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t};
        BLPoint p(0, 0);
        for (int i = 0; i < 4; ++i) {
            p.x += w[i] * c[i].x;
            p.y += w[i] * c[i].y;
        }
        return p;
    }

    // The types of the anchors of the first stored path in the document.
    std::vector<PointType> importedTypes(curvy::SketchDocument& document) {
        std::vector<PointType> types;
        for (const NodeRef& layer : document.childrenOf()) {
            for (const NodeRef& item : document.itemsOf(layer)) {
                const std::optional<curvy::PathShape> shape = curvy::pathShapeOf(document, item);
                if (!shape || !shape->stored) {
                    continue;
                }
                EXPECT_NE(document.node(shape->node).geometryParam("geometry")->findAttrib(jitnodes::AttribClass::point, "ptype"), nullptr);
                for (const curvy::PathAnchor& anchor : shape->points.contours()[0].anchors) {
                    types.push_back(anchor.type);
                }
                return types;
            }
        }
        return types;
    }

}

TEST(PathPointsTest, readsAnchorsHandlesAndTypesAndWritesThemBack) {
    const Geometry geometry = wave();
    PathPoints points(geometry);
    ASSERT_EQ(points.anchorCount(), 3u);
    EXPECT_EQ(PathPoints::anchorCount(geometry), 3u);
    const curvy::PathAnchor& middle = points.anchor({0, 1});
    expectAt(middle.in, 80, 0);
    expectAt(middle.out, 140, 0);
    EXPECT_EQ(middle.type, PointType::Smooth) << "in line, not equally long";
    EXPECT_EQ(points.anchor({0, 0}).type, PointType::Corner) << "an end with one handle";
    const jitnodes::GeometryHandle same = points.written(geometry);
    ASSERT_EQ(same->pointCount(), geometry.pointCount());
    for (std::size_t i = 0; i < same->pointCount(); ++i) {
        EXPECT_EQ(same->x()[i], geometry.x()[i]);
    }
    EXPECT_EQ(same->shapeKey(0), "k");
}

TEST(PathPointsTest, aStraightSegmentOfACurveHasNoHandlesAndStaysStraight) {
    // A straight segment, then a curve.
    const Geometry geometry = geometryOf({{0, 0}, {30, 0}, {60, 0}, {90, 0}, {120, 0}, {150, 30}, {150, 60}}, false, true);
    PathPoints points(geometry);
    EXPECT_FALSE(points.anchor({0, 0}).hasOut());
    EXPECT_FALSE(points.anchor({0, 1}).hasIn());
    EXPECT_TRUE(points.anchor({0, 1}).hasOut());
    points.move({0}, 0.0, 90.0);
    expectAt(onSegment(points, 0, 0.5), 45, 45);
}

TEST(PathPointsTest, movingAnAnchorMovesItsHandles) {
    PathPoints points(wave());
    points.move({1}, 5.0, 7.0);
    expectAt(points.anchor({0, 1}).at, 105, 7);
    expectAt(points.anchor({0, 1}).in, 85, 7);
    expectAt(points.anchor({0, 1}).out, 145, 7);
    expectAt(points.anchor({0, 0}).out, 30, -30);
}

TEST(PathPointsTest, theOppositeHandleFollowsByTheType) {
    PathPoints smooth(wave());
    smooth.moveHandle({0, 1}, true, BLPoint(100, 50));
    expectAt(smooth.anchor({0, 1}).in, 100, -20);   // the direction, its own length kept

    PathPoints symmetric(wave());
    symmetric.setType({0, 1}, PointType::Symmetric);
    symmetric.moveHandle({0, 1}, true, BLPoint(100, 50));
    expectAt(symmetric.anchor({0, 1}).in, 100, -50);

    PathPoints corner(wave());
    corner.setType({0, 1}, PointType::Corner);
    corner.moveHandle({0, 1}, true, BLPoint(100, 50));
    expectAt(corner.anchor({0, 1}).in, 80, 0);

    PathPoints broken(wave());
    broken.moveHandle({0, 1}, true, BLPoint(100, 50), true);
    expectAt(broken.anchor({0, 1}).in, 80, 0);
    EXPECT_EQ(broken.anchor({0, 1}).type, PointType::Corner);
}

TEST(PathPointsTest, bendingASegmentTakesTheCurveToThePointerAndLeavesTheEnds) {
    for (const double t : {0.2, 0.5, 0.8}) {
        PathPoints points(wave());
        const BLPoint before = onSegment(points, 0, t);
        points.bend(0, 0, t, 10.0, 25.0);
        expectAt(onSegment(points, 0, t), before.x + 10.0, before.y + 25.0, 1e-6);
        expectAt(points.anchor({0, 0}).at, 0, 0);
        expectAt(points.anchor({0, 1}).at, 100, 0);
        EXPECT_EQ(PathPoints::typeOf(points.anchor({0, 1})), PointType::Smooth) << "the smooth end stays in line";
    }
}

TEST(PathPointsTest, bendingAStraightPathMakesItACurveAndKeepsItsAttributes) {
    Geometry geometry = square();
    float* w = geometry.pointAttrib("w").data();
    for (int i = 0; i < 4; ++i) {
        w[i] = float(i + 1);
    }
    PathPoints points(geometry);
    points.bend(0, 3, 0.5, -20.0, 0.0);   // the segment that closes it
    const jitnodes::GeometryHandle made = points.written(geometry);
    ASSERT_EQ(made->pointCount(), 12u);
    EXPECT_TRUE(made->primitives()[0].closed);
    EXPECT_EQ(made->shapeKey(0), "k");
    EXPECT_EQ((*made->findPointAttrib("w"))[3], 2.0f) << "the second anchor";
    const PathPoints again(*made);
    expectAt(onSegment(again, 3, 0.5), -20, 50, 1e-3);
    EXPECT_FALSE(again.anchor({0, 1}).hasOut()) << "the other sides stay straight";
}

TEST(PathPointsTest, pullingHandlesAndChangingTheType) {
    PathPoints points(square());
    points.pullHandles({0, 1}, BLPoint(110, 20));
    expectAt(points.anchor({0, 1}).in, 90, -20);
    EXPECT_EQ(points.anchor({0, 1}).type, PointType::Symmetric);
    points.setType({0, 2}, PointType::Smooth);
    EXPECT_EQ(PathPoints::typeOf(points.anchor({0, 2})), PointType::Symmetric) << "along its neighbours, a third of the way to each";
    points.setHandleLength({0, 1}, true, 5.0);
    EXPECT_NEAR(std::hypot(points.anchor({0, 1}).in.x - 100, points.anchor({0, 1}).in.y), 5.0, 1e-6);
}

TEST(PathPointsTest, removingAnchorsJoinsWhatIsLeft) {
    PathPoints open(wave());
    open.remove({1});
    const jitnodes::GeometryHandle joined = open.written(wave());
    ASSERT_EQ(joined->pointCount(), 4u);
    EXPECT_EQ(joined->x()[1], 30.0f) << "the handles on the far sides stay";
    EXPECT_EQ(joined->x()[2], 170.0f);
    PathPoints closed(square());
    closed.remove({0});
    EXPECT_TRUE(closed.written(square())->primitives()[0].closed);
    closed = PathPoints(square());
    closed.remove({0, 1, 2});
    EXPECT_TRUE(closed.contours().empty());
}

TEST(PathPointsTest, importsWriteTheTypes) {
    // A smooth, a symmetric and a corner join between curves.
    TestOwner owner;
    curvy::TaskProgress progress;
    const std::vector<PointType> wanted = {PointType::Corner, PointType::Smooth, PointType::Symmetric, PointType::Corner, PointType::Corner};
    auto& svg = *owner.make<curvy::SketchDocument>();
    const std::string path = "M0 0 C0 10 10 20 20 20 C40 20 50 10 50 0 C50 -10 60 -20 70 -20 C80 -30 90 -30 90 0";
    ASSERT_TRUE(curvy::SvgFormat().read("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" height=\"100\"><path fill=\"none\" stroke=\"#000\" d=\"" + path + "\"/></svg>",
                                        svg, curvy::FormatOptions(), progress).ok);
    EXPECT_EQ(importedTypes(svg), wanted);
    const std::string content = "0 0 m 0 10 10 20 20 20 c 40 20 50 10 50 0 c 50 -10 60 -20 70 -20 c 80 -30 90 -30 90 0 c S";
    auto& pdf = *owner.make<curvy::SketchDocument>();
    const std::string file = "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                             "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [-100 -100 100 100] >> endobj\n"
                             "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << >> >> endobj\n4 0 obj << /Length " +
                             std::to_string(content.size()) + " >>\nstream\n" + content + "\nendstream\nendobj\ntrailer << /Root 1 0 R >>\n%%EOF\n";
    ASSERT_TRUE(curvy::PdfFormat().read(file, pdf, curvy::FormatOptions(), progress).ok);
    EXPECT_EQ(importedTypes(pdf), wanted);
}

TEST(PathPointsTest, whichShapesAreStoredPaths) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Paths", 612.0f, 792.0f);
    const NodeRef layer = document.addLayer();
    curvy::SketchDocument::PathLook look;
    look.hasFill = true;
    const NodeRef path = document.addPath(layer, {{0, 0}, {10, 0}, {10, 10}}, true, false, look);
    const NodeRef rect = document.addShape(layer, "rect", {{"width", 40.0f}, {"height", 20.0f}}, look);
    const NodeRef text = document.addText(layer, "o", 10.0f, 100.0f, "", 48.0f, look);
    EXPECT_TRUE(curvy::storedPathOf(document, path).valid());
    EXPECT_TRUE(curvy::storedPathOf(document, document.itemOf(path)).valid()) << "by its shape object";
    for (const NodeRef& live : {rect, text}) {
        EXPECT_FALSE(curvy::storedPathOf(document, live).valid());
        const std::optional<curvy::PathShape> shape = curvy::pathShapeOf(document, live);
        ASSERT_TRUE(shape.has_value());
        EXPECT_FALSE(shape->stored);
        EXPECT_GE(shape->points.anchorCount(), 4u);
    }
    EXPECT_FALSE(curvy::pathShapeOf(document, layer).has_value());
    document.convertTextsToOutlines({text});
    const std::optional<curvy::PathShape> outlines = curvy::pathShapeOf(document, text);
    ASSERT_TRUE(outlines.has_value() && outlines->stored);
    EXPECT_NE(document.node(outlines->node).geometryParam("geometry")->findAttrib(jitnodes::AttribClass::point, "ptype"), nullptr);
}

TEST(PathPointsTest, pythonReadsAndEditsThePoints) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Paths", 612.0f, 792.0f);
    const std::size_t steps = document.undoStack().depth();
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "layer = doc.add_layer('a')\n"
        "layer.add_path([(0, 0), (30, -30), (80, 0), (100, 0), (140, 0), (170, 30), (200, 0)], curve=True, name='wave')\n"
        "p = layer.items[0]\n"
        "print(type(p).__name__, len(p.points), [q.type for q in p.points])\n"
        "q = p.points[1]\n"
        "print(q.x, q.y, q.in_, q.out, q.subpath, q.closed, p.points[0].in_)\n"
        "p.set_point(1, x=110, y=5)\n"
        "print(p.points[1].in_, p.points[1].out)\n"
        "p.set_point(1, out=(110, 45))\n"
        "print([round(v, 3) for v in p.points[1].in_])\n"
        "p.set_point(1, type='symmetric')\n"
        "p.set_point(-1, in_=(150, 0), out=(250, 0))\n"
        "print(p.points[1].type, p.points[-1].type)\n"
        "for bad in (lambda: p.set_point(9, x=1), lambda: p.set_point(0, type='round'), lambda: p.set_point(0, x=float('nan'))):\n"
        "    try:\n"
        "        bad()\n"
        "    except (IndexError, ValueError) as e:\n"
        "        print(type(e).__name__)\n"
        "print(p.delete_points([1]), len(p.points))\n"
        "print(p.delete_points([0]), len(layer.items))\n",
        &document);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "Path 3 ['corner', 'smooth', 'corner']\n"
              "100.0 0.0 (80.0, 0.0) (140.0, 0.0) 0 False None\n"
              "(90.0, 5.0) (150.0, 5.0)\n"
              "[110.0, -15.0]\n"
              "symmetric symmetric\n"
              "IndexError\nValueError\nValueError\n"
              "1 2\n"
              "1 0\n");
    EXPECT_EQ(document.undoStack().depth(), steps + 1u) << "a run is one step";
}
