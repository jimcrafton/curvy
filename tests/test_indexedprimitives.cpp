// Indexed primitives in a curvy document (docs/indexed-primitives-plan.md, DG-59 to DG-61).
#include "curvy/document/artworksnaps.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pathediting.h"
#include "curvy/document/pathoperations.h"
#include "curvy/document/pathpoints.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textpath.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/graph/geometrytable.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/ui/tools/pentool.h"

#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/geo/topology.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

using curvy::SketchDocument;
using jitnodes::Geometry;
using jitnodes::PrimKind;

namespace {

    // A mesh of two triangles, and a line on the diagonal they share.
    std::shared_ptr<Geometry> sharedShape() {
        auto shape = std::make_shared<Geometry>();
        shape->resizePoints(4);
        shape->x()[1] = shape->x()[2] = 10.0f;
        shape->y()[2] = shape->y()[3] = 10.0f;
        shape->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2, 0, 2, 3});
        shape->addIndexedPrimitive(PrimKind::polyline, {0, 2});
        return shape;
    }

    jitnodes::NodeId addShape(SketchDocument& document) {
        const jitnodes::NodeId id = document.network().addNode("geometry", "shared");
        document.network().node(id).setGeometryParam("geometry", sharedShape());
        return id;
    }

}

TEST(IndexedPrimitivesTest, aDocumentKeepsThem) {
    const std::filesystem::path path = curvytest::tempFile("curvy_test_indexed.curvy");
    TestOwner owner;
    SketchDocument& saved = *owner.make<SketchDocument>();
    saved.newBlank("Indexed", 200.0f, 200.0f);
    addShape(saved);
    ASSERT_TRUE(saved.save(path.u8string()));

    SketchDocument& opened = *owner.make<SketchDocument>();
    ASSERT_TRUE(opened.load(path.u8string()));
    const jitnodes::Network& network = opened.network();
    const auto found = network.findNode("shared");
    const jitnodes::GeometryHandle back = network.node(found).geometryParam("geometry");
    EXPECT_TRUE(jitnodes::sameGeometry(*back, *sharedShape()));
    EXPECT_EQ(back->vertices(), sharedShape()->vertices());
    std::filesystem::remove(path);
}

TEST(IndexedPrimitivesTest, undoSnapshotsShareTheVertexList) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Indexed", 200.0f, 200.0f);
    const jitnodes::NodeId id = addShape(document);
    const auto list = document.network().node(id).geometryParam("geometry")->verticesHandle();
    ASSERT_NE(list, nullptr);

    const jitnodes::GraphSnapshot before = document.snapshotGraph();
    auto moved = std::make_shared<Geometry>(*document.network().node(id).geometryParam("geometry"));
    moved->x()[2] = 50.0f;
    document.network().node(id).setGeometryParam("geometry", moved);
    const jitnodes::GraphSnapshot after = document.snapshotGraph();

    EXPECT_FALSE(jitnodes::sameGraph(before, after));
    EXPECT_EQ(document.network().node(id).geometryParam("geometry")->verticesHandle(), list);
    jitnodes::restoreSnapshot(document.network(), before);
    EXPECT_EQ(document.network().node(id).geometryParam("geometry")->verticesHandle(), list);
    EXPECT_FLOAT_EQ(document.network().node(id).geometryParam("geometry")->x()[2], 10.0f);
}

namespace {

    // Two triangles, then a closed line and a curve over the same corners, all in a fill and a stroke.
    std::shared_ptr<Geometry> sharedArtwork() {
        auto shape = std::make_shared<Geometry>();
        shape->resizePoints(6);
        const float xs[] = {0, 90, 90, 0, 30, 60}, ys[] = {0, 0, 90, 90, 60, 30};
        for (std::size_t i = 0; i < 6; ++i) {
            shape->x()[i] = xs[i];
            shape->y()[i] = ys[i];
        }
        shape->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2, 0, 2, 3});
        shape->addIndexedPrimitive(PrimKind::polyline, {0, 1, 2}, true);
        shape->addIndexedPrimitive(PrimKind::cubic, {0, 4, 5, 2});
        for (std::size_t p = 0; p < 3; ++p) {
            shape->setShapeKey(p, "shape" + std::to_string(p));
        }
        return shape;
    }

    void paint(Geometry& geometry) {
        for (const char* name : {"fill.a", "stroke.a", "stroke.width"}) {
            auto& values = geometry.attrib(jitnodes::AttribClass::primitive, name).floats();
            for (std::size_t p = 0; p < geometry.primitiveCount(); ++p) {
                values[p] = 1.0f;
            }
        }
    }

    std::vector<std::uint32_t> pointsOf(const Geometry& geometry, std::size_t primitive) {
        const jitnodes::PrimPoints points = geometry.primPoints(geometry.primitives()[primitive]);
        return {points.begin(), points.end()};
    }

    using Points = std::vector<std::uint32_t>;

}

TEST(IndexedPrimitivesTest, curvysNodesKeepThem) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Indexed", 200.0f, 200.0f);
    jitnodes::Network& net = document.network();
    const auto shape = sharedArtwork();
    const jitnodes::NodeId source = net.addNode("geometry", "source");
    net.node(source).setGeometryParam("geometry", shape);
    // What each of them takes: geometry, whose primitives it keeps or draws; a picture; or nothing (a path in curvyGlyphs' case).
    const std::set<std::string> keeps = {"curvyFill", "curvyStroke", "curvyTextAnimator"}, draws = {"curvyRender", "curvyProxyRender"};
    const std::set<std::string> others = {"curvyArtboard", "curvyBloom", "curvyCamera", "curvyFlare", "curvyFringe", "curvyGlyphs", "curvyGrade", "curvyGrain",
                                          "curvyImage", "curvyLight", "curvyObject", "curvyText", "curvyVignette"};
    for (const std::string& type : jitnodes::NodeRegistry::instance().typeNames()) {
        if (type.rfind("curvy", 0) != 0) {
            continue;
        }
        EXPECT_EQ(keeps.count(type) + draws.count(type) + others.count(type), 1u) << type << " is a new node: say what it does with indexed primitives";
        if (others.count(type) != 0) {
            continue;
        }
        const jitnodes::NodeId id = net.addNode(type);
        net.connect(source, id);
        if (draws.count(type) != 0) {
            EXPECT_NO_THROW(net.cookImage(id)) << type;
            continue;
        }
        const jitnodes::GeometryHandle out = net.cook(id);
        ASSERT_EQ(out->primitiveCount(), 3u) << type;
        for (std::size_t p = 0; p < 3; ++p) {
            EXPECT_EQ(pointsOf(*out, p), pointsOf(*shape, p)) << type;
            EXPECT_EQ(out->primitives()[p].kind, shape->primitives()[p].kind) << type;
        }
    }
}

TEST(IndexedPrimitivesTest, anObjectPassesThemOnToTheArtwork) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Indexed", 200.0f, 200.0f);
    jitnodes::Network& net = document.network();
    const jitnodes::NodeId id = net.addNode(curvy::objectNodeType);
    jitnodes::Network& inside = static_cast<curvy::ObjectNode&>(net.node(id)).network();
    const jitnodes::NodeId source = inside.addNode("geometry", "source");
    inside.node(source).setGeometryParam("geometry", sharedArtwork());
    inside.setDisplayNode(source);
    net.node(id).setFloat("depth", 50.0f);
    const jitnodes::GeometryHandle out = net.cook(id);
    ASSERT_EQ(out->primitiveCount(), 3u);
    EXPECT_EQ(out->pointCount(), 6u);
    EXPECT_EQ(pointsOf(*out, 0), Points({0, 1, 2, 0, 2, 3}));
    EXPECT_EQ(out->primitives()[0].kind, PrimKind::triangles);
}

TEST(IndexedPrimitivesTest, pathsReadSharedPointsAndMeshesHaveNone) {
    const auto shape = sharedArtwork();
    paint(*shape);
    const curvy::ShapeGeometry shapes(*shape);
    const std::vector<jitnodes::ShapeRange> ranges = shape->shapes();
    EXPECT_TRUE(shapes.path(ranges[0], 0.0, 0.0, 1.0).is_empty()) << "a mesh is not drawn as a line through its points";
    EXPECT_TRUE(shapes.hasMesh(ranges[0]));
    EXPECT_FALSE(shapes.hasMesh(ranges[1]));
    EXPECT_TRUE(shapes.meshOutline(ranges[1], 0.0, 0.0, 1.0).is_empty());
    BLBox box;
    ASSERT_EQ(shapes.path(ranges[1], 0.0, 0.0, 1.0).get_bounding_box(&box), BL_SUCCESS);
    EXPECT_DOUBLE_EQ(box.x1, 90.0);
    EXPECT_DOUBLE_EQ(box.y1, 90.0);
    EXPECT_EQ(shapes.path(ranges[2], 0.0, 0.0, 1.0).size(), 4u);

    const auto hit = shapes.hitAt(80.0f, 20.0f, 1.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->key, "shape1");
    const auto mesh = shapes.hitAt(10.0f, 80.0f, 1.0f);
    ASSERT_TRUE(mesh.has_value());
    EXPECT_EQ(mesh->key, "shape0") << "in its second triangle";
    EXPECT_EQ(shapes.partAt(0, 10.0f, 80.0f, 1.0f), curvy::ShapePart::Fill);
    EXPECT_FALSE(shapes.hitAt(-10.0f, 80.0f, 1.0f).has_value());
    const std::vector<BLPoint> all = {BLPoint(-5, -5), BLPoint(95, -5), BLPoint(95, 95), BLPoint(-5, 95)};
    EXPECT_EQ(shapes.keysInRegion(all, curvy::RegionMode::Inside), (std::vector<std::string>{"shape0", "shape1", "shape2"}));
    const std::vector<BLPoint> within = {BLPoint(8, 70), BLPoint(14, 70), BLPoint(14, 76), BLPoint(8, 76)};
    EXPECT_EQ(shapes.keysInRegion(within, curvy::RegionMode::Touches), (std::vector<std::string>{"shape0"}));
    EXPECT_TRUE(shapes.keysInRegion(within, curvy::RegionMode::Inside).empty());
}

TEST(IndexedPrimitivesTest, movingAnAnchorMovesThePointForEveryPathOnIt) {
    const auto shape = sharedArtwork();
    curvy::PathPoints points(*shape);
    ASSERT_EQ(points.contours().size(), 2u) << "a mesh has no contours";
    EXPECT_EQ(curvy::PathPoints::anchorCount(*shape), 5u);
    EXPECT_EQ(points.contours()[1].anchors[1].point, 2u);

    points.move({2}, 10.0, 5.0);   // the third corner of the closed line, where the curve ends too
    const std::shared_ptr<Geometry> moved = points.moved(*shape);
    ASSERT_NE(moved, nullptr);
    EXPECT_FLOAT_EQ(moved->x()[2], 100.0f);
    EXPECT_FLOAT_EQ(moved->y()[2], 95.0f);
    EXPECT_FLOAT_EQ(moved->x()[0], 0.0f);
    EXPECT_EQ(moved->verticesHandle(), shape->verticesHandle());
}

TEST(IndexedPrimitivesTest, aNewLayoutKeepsWhatIsSharedAndRefusesAMesh) {
    const auto shape = sharedArtwork();
    curvy::PathPoints points(*shape);
    points.remove({1});
    EXPECT_THROW(points.written(*shape), std::runtime_error);

    auto lines = std::make_shared<Geometry>();
    lines->resizePoints(4);
    lines->x()[1] = lines->x()[2] = 90.0f;
    lines->y()[2] = lines->y()[3] = 90.0f;
    lines->addIndexedPrimitive(PrimKind::polyline, {0, 1, 2, 3});
    lines->addIndexedPrimitive(PrimKind::polyline, {2, 0});
    curvy::PathPoints both(*lines);
    both.remove({1});
    const jitnodes::GeometryHandle made = both.written(*lines);
    ASSERT_EQ(made->pointCount(), 3u) << "the other line has no points of its own";
    EXPECT_EQ(pointsOf(*made, 0), Points({0, 1, 2}));
    EXPECT_EQ(pointsOf(*made, 1), Points({1, 0}));
    EXPECT_FLOAT_EQ(made->x()[1], 90.0f);
    EXPECT_FLOAT_EQ(made->y()[1], 90.0f);
}

TEST(IndexedPrimitivesTest, aPathThatNamesItsPointsKeepsItsPointCount) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Indexed", 200.0f, 200.0f);
    auto line = std::make_shared<Geometry>();
    line->resizePoints(3);
    line->addIndexedPrimitive(PrimKind::polyline, {2, 1, 0});
    const curvy::NodeRef path(0, document.network().addNode("geometry", "line"));
    document.network().node(path.id).setGeometryParam("geometry", line);
    std::vector<SketchDocument::PathPoint> points = document.pathPoints(path);
    ASSERT_EQ(points.size(), 3u);
    points[0].x = 7.0f;
    document.setPathPoints(path, points);
    EXPECT_FLOAT_EQ(document.network().node(path.id).geometryParam("geometry")->x()[0], 7.0f);
    points.pop_back();
    EXPECT_THROW(document.setPathPoints(path, points), std::runtime_error);
    EXPECT_THROW(document.setPathClosed(path, true), std::runtime_error);
}

TEST(IndexedPrimitivesTest, theCameraDropsPlanesBehindItAndKeepsTheList) {
    curvy::Camera camera;
    const double behind = curvy::cameras::sees(camera, 5000.0) ? -5000.0 : 5000.0;
    ASSERT_FALSE(curvy::cameras::sees(camera, behind));
    auto shape = sharedArtwork();
    shape->resizePoints(8);
    shape->addIndexedPrimitive(PrimKind::polyline, {6, 7});
    shape->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2});
    shape->pointAttrib(curvy::planeDepthAttrib)[6] = float(behind);
    const jitnodes::GeometryHandle placed = curvy::cameras::parallax(shape, camera);
    ASSERT_EQ(placed->primitiveCount(), 4u);
    EXPECT_EQ(pointsOf(*placed, 0), pointsOf(*shape, 0));
    EXPECT_EQ(pointsOf(*placed, 3), Points({0, 1, 2}));
}

TEST(IndexedPrimitivesTest, textRunsAlongACurveThatNamesItsPoints) {
    const auto shape = sharedArtwork();
    const Geometry curve = jitnodes::extractPrimitives(*shape, {2});
    const auto measured = curvy::MeasuredCurve::of(curve, jitnodes::Matrix2D());
    const auto own = curvy::MeasuredCurve::of(jitnodes::withOwnPoints(curve, "test"), jitnodes::Matrix2D());
    ASSERT_TRUE(measured.has_value() && own.has_value());
    EXPECT_GT(measured->length(), 90.0);
    EXPECT_DOUBLE_EQ(measured->length(), own->length());
    EXPECT_FALSE(curvy::MeasuredCurve::of(jitnodes::extractPrimitives(*shape, {0}), jitnodes::Matrix2D()).has_value());
}

TEST(IndexedPrimitivesTest, theDataTableSaysWhatTheyAre) {
    const curvy::GeometryTableModel table(sharedArtwork(), curvy::GeometryTableModel::Kind::Primitives);
    EXPECT_EQ(table.cellText(0, 3), "triangles");
    EXPECT_EQ(table.cellText(0, 1), "6");
    EXPECT_EQ(table.cellText(1, 3), "polyline, indexed");
    EXPECT_EQ(table.cellText(2, 3), "cubic, indexed");
}

// ---- Shared points as one point (DG-61) ----

namespace {

    // Three lines that meet at (200, 200), point 0.
    std::shared_ptr<Geometry> network() {
        auto lines = std::make_shared<Geometry>();
        lines->resizePoints(4);
        const float xs[] = {200, 100, 300, 200}, ys[] = {200, 100, 100, 320};
        for (std::size_t i = 0; i < 4; ++i) {
            lines->x()[i] = xs[i];
            lines->y()[i] = ys[i];
        }
        lines->addIndexedPrimitive(PrimKind::polyline, {0, 1});
        lines->addIndexedPrimitive(PrimKind::polyline, {2, 0});
        lines->addIndexedPrimitive(PrimKind::polyline, {0, 3});
        return lines;
    }

    // Two curves that run together from (0, 0) to (30, 0) and part there, both smooth: 0 1 2 3, then 4 5 6 or 7 8 9. The second is the other way round.
    std::shared_ptr<Geometry> fork() {
        auto curves = std::make_shared<Geometry>();
        curves->resizePoints(10);
        const float xs[] = {0, 10, 20, 30, 40, 50, 60, 45, 55, 60}, ys[] = {0, 10, 0, 0, 0, 20, 30, 0, -20, -30};
        for (std::size_t i = 0; i < 10; ++i) {
            curves->x()[i] = xs[i];
            curves->y()[i] = ys[i];
        }
        curves->addIndexedPrimitive(PrimKind::cubic, {0, 1, 2, 3, 4, 5, 6});
        curves->addIndexedPrimitive(PrimKind::cubic, {9, 8, 7, 3, 2, 1, 0});
        return curves;
    }

    // As many points as the contours have anchors for, told by where they are.
    bool together(const curvy::PathPoints& points, const std::set<std::size_t>& anchors) {
        const BLPoint at = points.anchor(*points.find(*anchors.begin())).at;
        return std::all_of(anchors.begin(), anchors.end(), [&](std::size_t number) {
            const BLPoint other = points.anchor(*points.find(number)).at;
            return other.x == at.x && other.y == at.y;
        });
    }

}

TEST(SharedPointsTest, aSharedAnchorIsOnePoint) {
    const auto lines = network();
    curvy::PathPoints points(*lines);
    EXPECT_TRUE(points.sharesPoints());
    EXPECT_EQ(points.withShared({0, 1}), (std::set<std::size_t>{0, 1, 3, 4}));
    EXPECT_EQ(points.onePerPoint({0, 1, 3, 4}), (std::set<std::size_t>{0, 1}));

    points.move({3}, 5.0, 0.0);
    EXPECT_TRUE(together(points, {0, 3, 4}));
    points.move({0, 3, 4}, 5.0, 0.0);
    EXPECT_DOUBLE_EQ(points.anchor({0, 0}).at.x, 210.0) << "once, not three times";
    points.moveTo({2, 0}, BLPoint(250.0, 260.0));
    const jitnodes::GeometryHandle written = points.written(*lines);
    EXPECT_EQ(written->pointCount(), 4u);
    EXPECT_EQ(written->verticesHandle(), lines->verticesHandle());
    EXPECT_FLOAT_EQ(written->x()[0], 250.0f);
    EXPECT_FLOAT_EQ(points.moved(*lines)->y()[0], 260.0f);

    auto own = std::make_shared<Geometry>(jitnodes::withOwnPoints(*lines, "test"));
    EXPECT_FALSE(curvy::PathPoints(*own).sharesPoints()) << "three ends in one place are three points";
}

TEST(SharedPointsTest, aLineThatComesBackToItsPointMovesItOnce) {
    auto loop = std::make_shared<Geometry>();
    loop->resizePoints(4);
    for (std::size_t i = 0; i < 4; ++i) {
        loop->x()[i] = float(i * i);
    }
    loop->addIndexedPrimitive(PrimKind::polyline, {0, 1, 2, 0, 3});
    curvy::PathPoints points(*loop);
    points.move({0, 3}, 0.0, 7.0);
    EXPECT_DOUBLE_EQ(points.anchor({0, 0}).at.y, 7.0);
    EXPECT_DOUBLE_EQ(points.anchor({0, 3}).at.y, 7.0);
    EXPECT_EQ(points.written(*loop)->pointCount(), 4u);
}

TEST(SharedPointsTest, aSharedHandleIsOneHandleAndTheOthersFollow) {
    const auto curves = fork();
    curvy::PathPoints points(*curves);
    ASSERT_EQ(points.anchor({0, 1}).type, curvy::PointType::Symmetric);
    ASSERT_EQ(points.anchor({1, 1}).type, curvy::PointType::Smooth);
    points.moveHandle({0, 1}, false, BLPoint(30.0, 20.0));   // the handle both curves come in by
    EXPECT_DOUBLE_EQ(points.anchor({1, 1}).out.y, 20.0);
    EXPECT_NEAR(points.anchor({0, 1}).out.y, -20.0, 1e-9) << "symmetric";
    EXPECT_NEAR(points.anchor({1, 1}).in.y, -15.0, 1e-9) << "smooth: its own length";
    EXPECT_NEAR(points.anchor({1, 1}).in.x, 30.0, 1e-9);

    points = curvy::PathPoints(*curves);
    points.moveHandle({0, 1}, true, BLPoint(30.0, 10.0));   // one of its own: the shared one turns, and the other curve after it
    EXPECT_NEAR(points.anchor({0, 1}).in.y, -10.0, 1e-9);
    EXPECT_NEAR(points.anchor({1, 1}).out.y, -10.0, 1e-9);
    EXPECT_NEAR(points.anchor({1, 1}).in.y, 15.0, 1e-9);
    const jitnodes::GeometryHandle written = points.written(*curves);
    EXPECT_EQ(written->pointCount(), 10u);
    EXPECT_EQ(written->verticesHandle(), curves->verticesHandle());
    EXPECT_FLOAT_EQ(written->y()[2], -10.0f);
}

TEST(SharedPointsTest, theTypeOfASharedPointIsSetForAllOfThem) {
    const auto curves = fork();
    curvy::PathPoints points(*curves);
    points.convert({1, 1}, curvy::PointType::Corner);
    EXPECT_FALSE(points.anchor({0, 1}).hasIn() || points.anchor({0, 1}).hasOut() || points.anchor({1, 1}).hasIn() || points.anchor({1, 1}).hasOut());
    const jitnodes::GeometryHandle corner = points.written(*curves);
    EXPECT_EQ(corner->pointCount(), 10u);
    EXPECT_EQ(curvy::PathPoints(*corner).anchor({0, 1}).type, curvy::PointType::Corner);

    // A handle broken on one curve leaves the other smooth, though there is one type stored.
    points = curvy::PathPoints(*curves);
    points.moveHandle({0, 1}, true, BLPoint(30.0, 25.0), true);
    const curvy::PathPoints back(*points.written(*curves));
    EXPECT_EQ(back.anchor({0, 1}).type, curvy::PointType::Corner);
    EXPECT_EQ(back.anchor({1, 1}).type, curvy::PointType::Smooth);
}

TEST(SharedPointsTest, pointsThatComeAndGoLeaveTheRestShared) {
    const auto lines = network();
    curvy::PathPoints points(*lines);
    const curvy::PathPoints::Place added = points.insert(0, 0, 0.5);
    points.move({points.numberOf(added)}, 0.0, 20.0);
    jitnodes::GeometryHandle made = points.written(*lines);
    EXPECT_EQ(made->pointCount(), 5u);
    EXPECT_TRUE(curvy::PathPoints(*made).sharesPoints());
    EXPECT_EQ(curvy::PathPoints(*made).withShared({0}), (std::set<std::size_t>{0, 4, 5}));

    points = curvy::PathPoints(*lines);
    curvy::PathAnchor anchor;
    anchor.at = anchor.in = anchor.out = BLPoint(200.0, 200.0);
    points.extend(0, true, {anchor});   // ends where the others meet, and is a point of its own
    EXPECT_EQ(points.written(*lines)->pointCount(), 5u);

    points = curvy::PathPoints(*lines);
    points.bend(0, 0, 0.5, 0.0, 30.0);
    made = points.written(*lines);
    EXPECT_EQ(made->pointCount(), 6u) << "two handles more";
    EXPECT_EQ(made->primitives()[0].kind, PrimKind::cubic);
    EXPECT_EQ(made->primitives()[1].kind, PrimKind::polyline);
    EXPECT_EQ(curvy::PathPoints(*made).withShared({0}).size(), 3u);

    points = curvy::PathPoints(*lines);
    points.remove({0});
    EXPECT_TRUE(points.contours().empty()) << "the point all three need";
}

TEST(SharedPointsTest, aCutComesApartAndASplitEdgeKeepsTheOtherCurve) {
    auto line = std::make_shared<Geometry>();
    line->resizePoints(4);
    for (std::size_t i = 0; i < 4; ++i) {
        line->x()[i] = float(i) * 10.0f;
    }
    line->addIndexedPrimitive(PrimKind::polyline, {0, 1, 2, 3}, true);
    curvy::PathPoints points(*line);
    EXPECT_TRUE(points.cut(0, {1}).empty());
    const jitnodes::GeometryHandle opened = points.written(*line);
    EXPECT_EQ(opened->pointCount(), 5u) << "two ends";
    EXPECT_FALSE(curvy::PathPoints(*opened).sharesPoints());

    const auto curves = fork();
    points = curvy::PathPoints(*curves);
    points.insert(0, 0, 0.5);
    const curvy::PathPoints back(*points.written(*curves));
    EXPECT_NEAR(back.anchor({1, 2}).in.x, 10.0, 1e-5) << "as long as it was";
    EXPECT_NEAR(back.anchor({0, 0}).out.x, 5.0, 1e-5);
    EXPECT_TRUE(together(back, back.withShared({0})));
    EXPECT_EQ(back.withShared({0}).size(), 2u);
}

TEST(SharedPointsTest, simplifyKeepsThePointsOthersUse) {
    auto lines = std::make_shared<Geometry>();
    lines->resizePoints(6);
    for (std::size_t i = 0; i < 5; ++i) {
        lines->x()[i] = float(i) * 10.0f;
    }
    lines->x()[5] = 20.0f;
    lines->y()[5] = 40.0f;
    lines->addIndexedPrimitive(PrimKind::polyline, {0, 1, 2, 3, 4});
    lines->addIndexedPrimitive(PrimKind::polyline, {2, 5});
    curvy::SimplifyOptions options;
    options.tolerance = 1.0;
    const curvy::PathPoints fewer = curvy::simplified(curvy::PathPoints(*lines), {}, options);
    ASSERT_EQ(fewer.contours()[0].anchors.size(), 3u);
    const jitnodes::GeometryHandle made = fewer.written(*lines);
    EXPECT_EQ(made->pointCount(), 4u);
    EXPECT_EQ(curvy::PathPoints(*made).withShared({1}), (std::set<std::size_t>{1, 3}));
}

namespace {

    class SharedPointsToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Shared", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            window().canvas().zoomToFit(1.0f);
            window().settings().snap.enabled = false;
            layer_ = document().addLayer();
        }

        // A stored path with this geometry, in a black stroke.
        curvy::NodeRef add(const std::shared_ptr<Geometry>& geometry) {
            SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            const curvy::NodeRef path = curvy::storedPathOf(document(), document().addPath(layer_, std::vector<SketchDocument::PathPoint>{{0, 0}, {1, 1}}, false, false, look));
            const std::string key = document().node(path).geometryParam("geometry")->shapeKey(0);
            for (std::size_t p = 0; p < geometry->primitiveCount(); ++p) {
                geometry->setShapeKey(p, key);
            }
            document().node(path).setGeometryParam("geometry", geometry);
            document().graphReplaced();
            return path;
        }
        SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        jitnodes::GeometryHandle geometryOf(const curvy::NodeRef& path) { return document().node(path).geometryParam("geometry"); }
        newui::Point at(double x, double y) {
            const BLPoint p = window().canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void drag(double x0, double y0, double x1, double y1, std::uint32_t keys = 0) {
            curvy::CanvasView& canvas = window().canvas();
            window().pressed(pen_, at(x0, y0), newui::mbmLeftButton, keys);
            for (const double t : {0.5, 1.0}) {
                if (x0 != x1 || y0 != y1) {
                    canvas.onMouseMove(canvas, at(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t), newui::mbmLeftButton, keys);
                }
            }
            canvas.onMouseUp(canvas, at(x1, y1), newui::mbmLeftButton, keys);
        }
        void click(double x, double y, std::uint32_t keys = 0) { drag(x, y, x, y, keys); }
        std::string note() { return static_cast<curvy::DirectSelectTool&>(*window().tools().find("directSelect")).optionsNote(); }

        newui::PenState pen_;
        curvy::NodeRef layer_;
    };

}

TEST_F(SharedPointsToolTest, directSelectTakesAndMovesASharedPointOnce) {
    const curvy::NodeRef path = add(network());
    window().runCommand("tool.directSelect");
    click(200, 200);
    EXPECT_EQ(selection().points(), (std::vector<curvy::PointSelection>{{path, {0, 3, 4}}}));
    EXPECT_EQ(note(), "1 point selected");
    click(100, 100, newui::kmShift);
    EXPECT_EQ(note(), "2 points selected");
    click(200, 200, newui::kmShift);
    EXPECT_EQ(selection().points(), (std::vector<curvy::PointSelection>{{path, {1}}})) << "and lets go of it as one";

    drag(200, 200, 230, 240);
    EXPECT_NEAR(geometryOf(path)->x()[0], 230.0f, 0.6f);
    EXPECT_NEAR(geometryOf(path)->y()[0], 240.0f, 0.6f);
    EXPECT_EQ(geometryOf(path)->pointCount(), 4u);
    EXPECT_EQ(document().undoStack().undoDescription(), "Move Points");
    document().undoStack().undo();
    EXPECT_FLOAT_EQ(geometryOf(path)->x()[0], 200.0f);

    // A marquee round it, then an arrow key.
    selection().clearPoints();
    drag(170, 190, 230, 215);
    EXPECT_EQ(note(), "1 point selected");
    window().canvas().filterKey(0, newui::vkRightArrow);
    EXPECT_NEAR(geometryOf(path)->x()[0], 200.0f + float(window().settings().nudgeDistance), 1e-3f);
}

TEST_F(SharedPointsToolTest, theEditNodeMovesASharedPointOnce) {
    const curvy::NodeRef path = add(network());
    ASSERT_TRUE(curvy::offsetPathPoints(document(), path, {3}, 10.0, 0.0));
    const curvy::NodeRef edit = curvy::editNodeOf(document(), path);
    ASSERT_TRUE(edit.valid());
    EXPECT_EQ(curvy::editedAnchorCount(document(), edit), 1u);
    EXPECT_FLOAT_EQ(document().cook(edit)->x()[0], 210.0f);
    EXPECT_FLOAT_EQ(geometryOf(path)->x()[0], 200.0f);

    // The path itself is moved through the edit node, which keeps what it says.
    window().runCommand("tool.directSelect");
    drag(210, 200, 240, 200);
    EXPECT_NEAR(geometryOf(path)->x()[0], 230.0f, 0.6f);
    EXPECT_NEAR(document().cook(edit)->x()[0], 240.0f, 0.6f);
    EXPECT_EQ(geometryOf(path)->pointCount(), 4u);
}

TEST_F(SharedPointsToolTest, thePenAddsConvertsAndDeletesOnANetwork) {
    const curvy::NodeRef path = add(network());
    window().runCommand("tool.directSelect");
    click(200, 200);
    window().runCommand("tool.pen");
    click(150, 150);
    ASSERT_EQ(geometryOf(path)->pointCount(), 5u) << "a point on the first line";
    EXPECT_EQ(curvy::PathPoints(*geometryOf(path)).withShared({0}).size(), 3u);
    window().runCommand("tool.directSelect");
    click(200, 200);
    window().runCommand("path.smooth");
    EXPECT_EQ(curvy::PathPoints(*geometryOf(path)).withShared({0}).size(), 3u);
    click(150, 150);
    EXPECT_TRUE(window().canvas().filterKey(0, newui::vkDelete));
    EXPECT_EQ(curvy::PathPoints(*geometryOf(path)).anchorCount(), 6u);
    EXPECT_EQ(curvy::PathPoints(*geometryOf(path)).withShared({0}).size(), 3u);
}

TEST_F(SharedPointsToolTest, averagingCountsASharedPointOnce) {
    const curvy::NodeRef path = add(network());
    curvy::runPathOperation(document(), {{path, {0, 1}}}, curvy::PathOperation::Average);
    EXPECT_FLOAT_EQ(geometryOf(path)->x()[0], 150.0f);
    EXPECT_FLOAT_EQ(geometryOf(path)->y()[1], 150.0f);
}

TEST_F(SharedPointsToolTest, theSnapperFindsSharedPointsAndMeshCorners) {
    add(network());
    auto mesh = sharedShape();
    for (std::size_t i = 0; i < 4; ++i) {
        mesh->x()[i] = mesh->x()[i] * 10.0f + 400.0f;
        mesh->y()[i] = mesh->y()[i] * 10.0f + 400.0f;
    }
    add(mesh);
    curvy::ArtworkSnaps snaps(document());
    snaps.look(document().artwork(), std::nullopt, false);
    const auto count = [&snaps](double x, double y) {
        return std::count_if(snaps.targets().begin(), snaps.targets().end(), [&](const curvy::ArtworkSnaps::Target& one) {
            return one.kind == curvy::ArtworkSnaps::Kind::Anchor && one.at.x == x && one.at.y == y;
        });
    };
    EXPECT_GE(count(200, 200), 1);
    EXPECT_EQ(count(500, 400), 1) << "a corner of one triangle";
    EXPECT_EQ(count(400, 500), 1);
}

TEST_F(SharedPointsToolTest, aMeshIsOutlinedSelectedAndSaysThatItIsNotRendered) {
    auto mesh = std::make_shared<Geometry>();
    mesh->resizePoints(4);
    mesh->x()[1] = mesh->x()[2] = 200.0f;
    mesh->y()[2] = mesh->y()[3] = 200.0f;
    for (std::size_t i = 0; i < 4; ++i) {
        mesh->x()[i] += 100.0f;
        mesh->y()[i] += 100.0f;
    }
    mesh->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2, 0, 2, 3});
    const curvy::NodeRef path = add(mesh);
    const curvy::NodeRef item = document().itemOf(path);
    EXPECT_NE(document().meshHint(item).find("has a mesh"), std::string::npos);
    EXPECT_EQ(document().missingHint(item), document().meshHint(item));
    EXPECT_EQ(document().meshHint(document().itemOf(add(network()))), "");

    window().runCommand("tool.select");
    click(150, 250);
    EXPECT_FALSE(selection().empty());

    // Deleting from a shape with a mesh is refused and changes nothing.
    auto mixed = std::make_shared<Geometry>(*network());
    mixed->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2});
    const curvy::NodeRef both = add(mixed);
    const std::size_t steps = document().undoStack().depth();
    EXPECT_THROW(curvy::deletePathPoints(document(), {{both, {1}}}), std::runtime_error);
    EXPECT_THROW(curvy::deletePathPoints(document(), {{both, {0}}}), std::runtime_error) << "no line is left, but the mesh is";
    EXPECT_EQ(document().undoStack().depth(), steps);
    EXPECT_TRUE(document().hasNode(both));
    curvy::runPathOperation(document(), {{both, {0, 1}}}, curvy::PathOperation::Average);
    EXPECT_FLOAT_EQ(geometryOf(both)->x()[0], 150.0f) << "moving is fine, and the triangle goes along";
    EXPECT_EQ(geometryOf(both)->primitiveCount(), 4u);
}

TEST_F(SharedPointsToolTest, theCanvasOutlinesAMeshAndTheRenderLeavesItOut) {
    auto mesh = std::make_shared<Geometry>();
    mesh->resizePoints(3);
    mesh->x()[0] = mesh->x()[2] = 100.0f;
    mesh->x()[1] = 300.0f;
    mesh->y()[0] = mesh->y()[1] = 200.0f;
    mesh->y()[2] = 400.0f;
    mesh->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2});
    const auto painted = [this]() {
        const newui::Rect client = window().canvas().getClientBounds();
        BLImage image(int(client.width()), int(client.height()), BL_FORMAT_PRGB32);
        BLContext ctx(image);
        window().canvas().paint(ctx);
        ctx.end();
        BLImageData data;
        image.get_data(&data);
        const newui::Point on = at(200, 200);   // the middle of its upper edge
        std::uint32_t darkest = 0xFF;
        for (int y = int(on.y) - 1; y <= int(on.y) + 1; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
            darkest = std::min(darkest, row[int(on.x)] & 0xFFu);
        }
        return darkest;
    };
    EXPECT_GT(painted(), 0xF0u);
    add(mesh);
    EXPECT_LT(painted(), 0xE0u);
    EXPECT_TRUE(curvy::ShapeGeometry(*document().artwork()).path(document().artwork()->shapes()[0], 0.0, 0.0, 1.0).is_empty());
}

TEST_F(SharedPointsToolTest, svgAndPdfWriteEachLineAndCountTheMeshes) {
    add(network());
    const auto write = [this](curvy::FileFormat& format, std::string& text) {
        curvy::TaskProgress progress;
        return format.exporter()->write(document(), curvy::FormatOptions(), text, progress);
    };
    curvy::SvgFormat svg;
    curvy::PdfFormat pdf;
    std::string text, file;
    EXPECT_TRUE(write(svg, text).warnings.empty());
    EXPECT_TRUE(write(pdf, file).warnings.empty());
    const std::size_t from = text.find(" d=\"");
    ASSERT_NE(from, std::string::npos);
    const std::string d = text.substr(from + 4, text.find('"', from + 4) - from - 4);
    EXPECT_EQ(std::count(d.begin(), d.end(), 'M'), 3) << d;

    add(sharedArtwork());   // a mesh, a line and a curve in one shape
    auto mesh = std::make_shared<Geometry>();
    mesh->resizePoints(3);
    mesh->x()[1] = mesh->y()[2] = 50.0f;
    mesh->addIndexedPrimitive(PrimKind::triangles, {0, 1, 2});
    add(mesh);
    for (curvy::FileFormat* format : {static_cast<curvy::FileFormat*>(&svg), static_cast<curvy::FileFormat*>(&pdf)}) {
        const curvy::IoResult written = write(*format, text);
        ASSERT_TRUE(written.ok);
        EXPECT_EQ(written.warnings, (std::vector<std::string>{"2 meshes left out"}));
    }
}
