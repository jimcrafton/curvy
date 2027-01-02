// Indexed primitives in a curvy document (docs/indexed-primitives-plan.md, DG-59 and DG-60).
#include "curvy/document/cameranode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pathpoints.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textpath.h"
#include "curvy/ui/graph/geometrytable.h"

#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/geo/topology.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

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
    BLBox box;
    ASSERT_EQ(shapes.path(ranges[1], 0.0, 0.0, 1.0).get_bounding_box(&box), BL_SUCCESS);
    EXPECT_DOUBLE_EQ(box.x1, 90.0);
    EXPECT_DOUBLE_EQ(box.y1, 90.0);
    EXPECT_EQ(shapes.path(ranges[2], 0.0, 0.0, 1.0).size(), 4u);

    const auto hit = shapes.hitAt(80.0f, 20.0f, 1.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->key, "shape1");
    EXPECT_FALSE(shapes.hitAt(10.0f, 80.0f, 1.0f).has_value()) << "only the mesh is there";
    const std::vector<BLPoint> all = {BLPoint(-5, -5), BLPoint(95, -5), BLPoint(95, 95), BLPoint(-5, 95)};
    EXPECT_EQ(shapes.keysInRegion(all, curvy::RegionMode::Inside), (std::vector<std::string>{"shape1", "shape2"}));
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

TEST(IndexedPrimitivesTest, aNewLayoutGivesPathsPointsOfTheirOwnAndRefusesAMesh) {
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
    EXPECT_FALSE(made->hasVertices());
    ASSERT_EQ(made->pointCount(), 5u);
    EXPECT_EQ(pointsOf(*made, 1), Points({3, 4}));
    EXPECT_FLOAT_EQ(made->x()[3], 90.0f);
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
