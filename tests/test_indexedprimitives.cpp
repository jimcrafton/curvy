// Indexed primitives in a curvy document (docs/indexed-primitives-plan.md, DG-59).
#include "curvy/document/sketchdocument.h"

#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>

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
