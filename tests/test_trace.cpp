#include "curvy/document/sketchdocument.h"
#include "curvy/document/tracelayer.h"

#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>

#include <filesystem>
#include <memory>

using curvy::TraceItem;

TEST(TraceLayer, aRectIsNormalisedWhicheverWayTheCornersComeIn) {
    const TraceItem item = TraceItem::rect(50.0, 80.0, 10.0, 20.0);
    EXPECT_EQ(10.0, item.x);
    EXPECT_EQ(20.0, item.y);
    EXPECT_EQ(40.0, item.width);
    EXPECT_EQ(60.0, item.height);
    EXPECT_TRUE(item.valid());
    EXPECT_FALSE(TraceItem::rect(5.0, 5.0, 5.0, 9.0).valid()) << "no width is not a shape";
}

TEST(TraceLayer, hitTestFindsTheOutlineAndNotTheInside) {
    curvy::TraceLayer layer;
    layer.add(TraceItem::rect(10.0, 10.0, 110.0, 60.0));
    EXPECT_EQ(0u, layer.hitTest(BLPoint(10.0, 30.0), 2.0));
    EXPECT_EQ(0u, layer.hitTest(BLPoint(60.0, 61.0), 2.0));
    EXPECT_EQ(1u, layer.hitTest(BLPoint(60.0, 35.0), 2.0)) << "the middle of a rectangle is not on its outline";
    EXPECT_EQ(1u, layer.hitTest(BLPoint(300.0, 300.0), 2.0));
}

TEST(TraceDocument, everyEditIsOneUndoStepAndRedoRepeatsIt) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    EXPECT_TRUE(document.trace().empty());
    EXPECT_EQ(0u, document.addTraceItem(TraceItem::rect(0.0, 0.0, 10.0, 10.0)));
    EXPECT_EQ(1u, document.addTraceItem(TraceItem::rect(20.0, 20.0, 40.0, 50.0)));
    document.setTraceItem(0, TraceItem::rect(1.0, 1.0, 11.0, 11.0));
    EXPECT_EQ(1.0, document.trace().items()[0].x);
    document.undoStack().undo();
    EXPECT_EQ(0.0, document.trace().items()[0].x);
    document.undoStack().redo();
    EXPECT_EQ(1.0, document.trace().items()[0].x);

    document.removeTraceItem(0);
    ASSERT_EQ(1u, document.trace().items().size());
    document.undoStack().undo();
    ASSERT_EQ(2u, document.trace().items().size());
    EXPECT_EQ(1.0, document.trace().items()[0].x) << "undo puts it back at its place";

    EXPECT_TRUE(document.clearTrace());
    EXPECT_FALSE(document.clearTrace());
    document.undoStack().undo();
    EXPECT_EQ(2u, document.trace().items().size());
}

TEST(TraceDocument, badEditsAndALockedLayerAreRefused) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    EXPECT_THROW(document.addTraceItem(TraceItem::rect(0.0, 0.0, 0.0, 10.0)), std::runtime_error);
    EXPECT_THROW(document.removeTraceItem(0), std::runtime_error);
    document.addTraceItem(TraceItem::rect(0.0, 0.0, 10.0, 10.0));
    const std::string last = document.undoStack().undoDescription();
    document.setTraceItem(0, TraceItem::rect(0.0, 0.0, 10.0, 10.0));
    EXPECT_EQ(last, document.undoStack().undoDescription()) << "an edit that changes nothing is not a step";

    document.setTraceLocked(true);
    EXPECT_THROW(document.addTraceItem(TraceItem::rect(0.0, 0.0, 5.0, 5.0)), std::runtime_error);
    EXPECT_THROW(document.removeTraceItem(0), std::runtime_error);
    EXPECT_EQ(1u, document.trace().items().size());
}

TEST(TraceDocument, severalShapesMoveOrGoInOneUndoStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(TraceItem::rect(0.0, 0.0, 10.0, 10.0));
    document.addTraceItem(TraceItem::rect(20.0, 20.0, 30.0, 30.0));
    document.addTraceItem(TraceItem::rect(40.0, 40.0, 50.0, 50.0));

    document.moveTraceItems({0, 2, 2}, 5.0, 7.0);
    EXPECT_EQ(5.0, document.trace().items()[0].x);
    EXPECT_EQ(20.0, document.trace().items()[1].x) << "the one that was not named stays";
    EXPECT_EQ(45.0, document.trace().items()[2].x) << "a repeated index moves once";
    document.undoStack().undo();
    EXPECT_EQ(0.0, document.trace().items()[0].x);
    EXPECT_EQ(40.0, document.trace().items()[2].x);

    const std::string last = document.undoStack().undoDescription();
    document.moveTraceItems({0}, 0.0, 0.0);
    document.moveTraceItems({}, 3.0, 3.0);
    EXPECT_EQ(last, document.undoStack().undoDescription()) << "no movement is not a step";
    EXPECT_THROW(document.moveTraceItems({0, 9}, 1.0, 1.0), std::runtime_error);
    EXPECT_EQ(0.0, document.trace().items()[0].x) << "a bad index changes nothing";
    EXPECT_THROW(document.moveTraceItems({0}, std::nan(""), 1.0), std::runtime_error);

    document.removeTraceItems({2, 0});
    ASSERT_EQ(1u, document.trace().items().size());
    EXPECT_EQ(20.0, document.trace().items()[0].x);
    document.undoStack().undo();
    ASSERT_EQ(3u, document.trace().items().size());
    EXPECT_EQ(40.0, document.trace().items()[2].x);
}

TEST(TraceDocument, theLayerIsSavedInItsOwnSectionAndReadBack) {
    const std::filesystem::path path = curvytest::tempFile("curvyTraceRoundTrip.curvy");
    {
        TestOwner scratch;
        auto& document = *scratch.make<curvy::SketchDocument>();
        document.newBlank("Trace", 612.0f, 792.0f);
        document.addTraceItem(TraceItem::rect(12.5, 20.0, 112.5, 70.0));
        document.addTraceItem(TraceItem::rect(0.0, 0.0, 30.0, 30.0));
        document.setTraceVisible(false);
        ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    }
    TestOwner owner;
    auto& loaded = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
    ASSERT_EQ(2u, loaded.trace().items().size());
    EXPECT_EQ(TraceItem::rect(12.5, 20.0, 112.5, 70.0), loaded.trace().items()[0]);
    EXPECT_FALSE(loaded.trace().visible());
    EXPECT_FALSE(loaded.trace().locked());
    EXPECT_TRUE(loaded.guides().empty()) << "the trace layer is not the guides";
    std::filesystem::remove(path);
}

TEST(TraceDocument, theLayerIsTranslucentByDefaultAndItsOpacityIsKept) {
    const std::filesystem::path path = curvytest::tempFile("curvyTraceOpacity.curvy");
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    EXPECT_EQ(curvy::TraceLayer::kDefaultOpacity, document.trace().opacity());
    EXPECT_LT(document.trace().opacity(), 1.0);
    document.setTraceOpacity(0.25);
    document.setTraceOpacity(7.0);
    EXPECT_EQ(1.0, document.trace().opacity()) << "clamped";
    document.setTraceOpacity(0.0);
    EXPECT_EQ(curvy::TraceLayer::kMinOpacity, document.trace().opacity()) << "never fully invisible";
    EXPECT_THROW(document.setTraceOpacity(std::nan("")), std::runtime_error);
    document.setTraceOpacity(0.25);
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();

    auto& loaded = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
    EXPECT_EQ(0.25, loaded.trace().opacity());
    std::filesystem::remove(path);
}

TEST(TraceLayer, theSheetWashesTheCanvasWhiteAtTheLayersOpacityAndOutlinesStaySolid) {
    BLImage image(40, 40, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    ctx.set_fill_style(BLRgba32(0xFF000000u));
    ctx.fill_all();

    curvy::TraceLayer layer;
    layer.setOpacity(0.6);
    layer.add(TraceItem::rect(10.0, 10.0, 30.0, 30.0));
    layer.paintSheet(ctx, BLRect(0.0, 0.0, 40.0, 40.0));
    layer.paint(ctx, BLPoint(0.0, 0.0), 1.0);
    ctx.end();

    BLImageData data;
    image.get_data(&data);
    const auto pixel = [&](int x, int y) { return static_cast<const std::uint32_t*>(data.pixel_data)[y * (data.stride / 4) + x]; };
    const std::uint32_t corner = pixel(2, 2);
    EXPECT_NEAR(0.6 * 255.0, double(corner & 0xFF), 2.0) << "black washed with 60% white";
    EXPECT_NEAR(0.6 * 255.0, double((corner >> 8) & 0xFF), 2.0);
    const double lineOpacity = curvy::TraceLook::current().lineOpacity;
    const double expectedRed = lineOpacity * 224.0 + (1.0 - lineOpacity) * (0.6 * 255.0);
    EXPECT_NEAR(expectedRed, double((pixel(10, 20) >> 16) & 0xFF), 3.0) << "the outline is the trace colour at 80%, over the sheet";

    layer.setVisible(false);
    BLContext again(image);
    again.set_fill_style(BLRgba32(0xFF000000u));
    again.fill_all();
    layer.paintSheet(again, BLRect(0.0, 0.0, 40.0, 40.0));
    again.end();
    image.get_data(&data);
    EXPECT_EQ(0xFF000000u, pixel(2, 2)) << "a hidden layer paints no sheet";
}

TEST(TraceDocument, aNewDocumentStartsWithAnEmptyLayer) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(TraceItem::rect(0.0, 0.0, 10.0, 10.0));
    document.setTraceVisible(false);
    document.newBlank("Next", 612.0f, 792.0f);
    EXPECT_TRUE(document.trace().empty());
    EXPECT_TRUE(document.trace().visible());
}

namespace {

    class TraceRectToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Trace", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().settings().snap.artboards = false;   // the points drawn below are near the artboard's centre
            window().runCommand("tool.traceRect");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void drag(double x1, double y1, double x2, double y2, std::uint32_t keys = 0) {
            window().pressed(pen_, at(x1, y1), newui::mbmLeftButton, keys);
            canvas().onMouseMove(canvas(), at((x1 + x2) / 2.0, (y1 + y2) / 2.0), newui::mbmLeftButton, keys);
            canvas().onMouseMove(canvas(), at(x2, y2), newui::mbmLeftButton, keys);
            canvas().onMouseUp(canvas(), at(x2, y2), newui::mbmLeftButton, keys);
        }
        const curvy::TraceLayer& trace() { return window().document().trace(); }

        newui::PenState pen_;
    };

}

TEST_F(TraceRectToolTest, aDragAddsOneRectToTheTraceLayerAndNothingToTheGraph) {
    const std::size_t nodesBefore = window().document().network().nodeCount();
    drag(100.0, 150.0, 300.0, 260.0);
    ASSERT_EQ(1u, trace().items().size());
    const TraceItem& item = trace().items()[0];
    EXPECT_NEAR(100.0, item.x, 0.6);
    EXPECT_NEAR(150.0, item.y, 0.6);
    EXPECT_NEAR(200.0, item.width, 0.6);
    EXPECT_NEAR(110.0, item.height, 0.6);
    EXPECT_EQ(nodesBefore, window().document().network().nodeCount()) << "the trace layer never touches the graph";
    EXPECT_TRUE(window().document().artwork() == nullptr || window().document().artwork()->shapes().empty());

    window().document().undoStack().undo();
    EXPECT_TRUE(trace().empty());
}

TEST_F(TraceRectToolTest, dragRightToLeftAndShiftMakesASquare) {
    drag(300.0, 300.0, 200.0, 250.0, newui::kmShift);
    ASSERT_EQ(1u, trace().items().size());
    const TraceItem& item = trace().items()[0];
    EXPECT_NEAR(item.width, item.height, 1e-6);
    EXPECT_NEAR(100.0, item.width, 0.6);
    EXPECT_NEAR(200.0, item.x, 0.6);
}

TEST_F(TraceRectToolTest, aShiftSquareStillSnapsWhereTheDiagonalMeetsAnotherLine) {
    window().document().addTraceItem(TraceItem::line(300.0, 100.0, 100.0, 300.0));   // x + y = 400 crosses the diagonal at (200, 200)
    drag(100.0, 100.0, 198.0, 201.0, newui::kmShift);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(100.0, trace().items()[1].width, 0.01);
    EXPECT_NEAR(100.0, trace().items()[1].height, 0.01);
}

TEST_F(TraceRectToolTest, aClickAddsNothingAndEscapeDropsTheDrag) {
    drag(100.0, 100.0, 100.5, 100.5);
    EXPECT_TRUE(trace().empty());

    window().pressed(pen_, at(100.0, 100.0), newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), at(200.0, 200.0), newui::mbmLeftButton, 0);
    EXPECT_TRUE(window().tools().current()->busy());
    EXPECT_TRUE(window().tools().current()->keyDown(curvy::ToolKeyEvent{newui::vkEscape, 0}));
    canvas().onMouseUp(canvas(), at(200.0, 200.0), newui::mbmLeftButton, 0);
    EXPECT_TRUE(trace().empty());
}

TEST_F(TraceRectToolTest, theCornersSnapToAnExistingShapeAndCtrlTurnsItOff) {
    window().document().addTraceItem(TraceItem::rect(300.0, 300.0, 400.0, 360.0));
    drag(303.0, 297.0, 500.0, 520.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_EQ(300.0, trace().items()[1].x) << "the first corner landed on the corner of the other rectangle";
    EXPECT_EQ(300.0, trace().items()[1].y);
    EXPECT_NEAR(500.0, trace().items()[1].x + trace().items()[1].width, 0.6) << "nothing near the far corner";

    drag(303.0, 297.0, 520.0, 540.0, newui::kmCtrl);
    ASSERT_EQ(3u, trace().items().size());
    EXPECT_NEAR(303.0, trace().items()[2].x, 0.6) << "Ctrl draws where the pointer is";
    EXPECT_NEAR(297.0, trace().items()[2].y, 0.6);
}

TEST_F(TraceRectToolTest, aFreeCornerLinesUpWithAnotherShapeAndWithTheFirstCorner) {
    window().document().addTraceItem(TraceItem::rect(300.0, 300.0, 400.0, 380.0));
    drag(100.0, 100.0, 220.0, 303.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(200.0, trace().items()[1].height, 0.01) << "the bottom edge lined up in y with the other rectangle's top";
    EXPECT_NEAR(120.0, trace().items()[1].width, 0.6);

    drag(100.0, 100.0, 104.0, 250.0);
    EXPECT_EQ(2u, trace().items().size()) << "lined up with its own start in x it has no width, so it is refused";
}

TEST_F(TraceRectToolTest, aLockedLayerRefusesTheDrawing) {
    window().document().setTraceLocked(true);
    drag(100.0, 100.0, 200.0, 200.0);
    EXPECT_TRUE(trace().empty());
}

TEST(TraceLayer, aLineHasAnEndHitTestsOnItsLengthAndNeedsALength) {
    const TraceItem line = TraceItem::line(10.0, 10.0, 110.0, 60.0);
    EXPECT_EQ(110.0, line.endX());
    EXPECT_EQ(60.0, line.endY());
    EXPECT_TRUE(line.valid());
    EXPECT_FALSE(TraceItem::line(5.0, 5.0, 5.0, 5.0).valid());
    EXPECT_TRUE(TraceItem::line(5.0, 5.0, 5.0, 9.0).valid()) << "a vertical line has no width and is still a line";
    EXPECT_TRUE(TraceItem::line(50.0, 50.0, 0.0, 0.0).valid()) << "a line may run up and to the left";

    curvy::TraceLayer layer;
    layer.add(line);
    EXPECT_EQ(0u, layer.hitTest(BLPoint(60.0, 35.0), 2.0));
    EXPECT_EQ(1u, layer.hitTest(BLPoint(60.0, 45.0), 2.0));
    EXPECT_EQ(3u, line.snapPoints().size());
    EXPECT_EQ(1u, line.segments().size());
}

TEST(TraceDocument, linesMoveAndSurviveSaveAndOpen) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(TraceItem::line(10.0, 20.0, 110.0, 5.0));
    document.addTraceItem(TraceItem::rect(0.0, 0.0, 10.0, 10.0));
    document.moveTraceItems({0}, 5.0, 5.0);
    EXPECT_EQ(15.0, document.trace().items()[0].x);
    EXPECT_EQ(115.0, document.trace().items()[0].endX());

    const std::filesystem::path path = curvytest::tempFile("curvyTraceLine.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    ASSERT_EQ(2u, reopened.trace().items().size());
    EXPECT_EQ(document.trace().items()[0], reopened.trace().items()[0]);
    EXPECT_EQ(TraceItem::Kind::Line, reopened.trace().items()[0].kind);
    EXPECT_EQ(TraceItem::Kind::Rect, reopened.trace().items()[1].kind);
    std::filesystem::remove(path);
}

TEST(TraceLayer, anEllipseIsHitOnItsCurveSnapsToItsQuadrantsAndIsSavedAsEllipse) {
    const TraceItem ellipse = TraceItem::ellipse(100.0, 100.0, 300.0, 200.0);
    EXPECT_EQ(TraceItem::Kind::Ellipse, ellipse.kind);
    EXPECT_TRUE(ellipse.valid());
    EXPECT_FALSE(TraceItem::ellipse(5.0, 5.0, 5.0, 50.0).valid());

    curvy::TraceLayer layer;
    layer.add(ellipse);
    EXPECT_EQ(0u, layer.hitTest(BLPoint(300.0, 150.0), 1.0)) << "the right-most point";
    EXPECT_EQ(0u, layer.hitTest(BLPoint(200.0, 100.0), 1.0)) << "the top";
    EXPECT_EQ(1u, layer.hitTest(BLPoint(100.0, 100.0), 5.0)) << "the box corner is off the curve";
    EXPECT_EQ(1u, layer.hitTest(BLPoint(200.0, 150.0), 5.0)) << "and so is the inside";

    const std::vector<curvy::TraceSnapPoint> points = ellipse.snapPoints();
    ASSERT_EQ(5u, points.size());
    EXPECT_EQ(curvy::TraceSnapPoint::Kind::Center, points.back().kind);

    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(ellipse);
    document.moveTraceItems({0}, 10.0, 0.0);
    const std::filesystem::path path = curvytest::tempFile("curvyTraceEllipse.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    ASSERT_EQ(1u, reopened.trace().items().size());
    EXPECT_EQ(TraceItem::Kind::Ellipse, reopened.trace().items()[0].kind);
    EXPECT_EQ(110.0, reopened.trace().items()[0].x);
    std::filesystem::remove(path);
}

namespace {

    class TraceEllipseToolTest : public TraceRectToolTest {
    protected:
        void SetUp() override {
            TraceRectToolTest::SetUp();
            window().runCommand("tool.traceEllipse");
        }
    };

}

TEST_F(TraceEllipseToolTest, aDragAddsOneEllipseAndShiftAndAltMakeItACircleFromTheCentre) {
    EXPECT_EQ("traceEllipse", window().tools().current()->id());
    drag(100.0, 150.0, 300.0, 260.0);
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_EQ(TraceItem::Kind::Ellipse, trace().items()[0].kind);
    EXPECT_NEAR(200.0, trace().items()[0].width, 0.6);

    drag(400.0, 400.0, 450.0, 420.0, newui::kmShift | newui::kmAlt);
    ASSERT_EQ(2u, trace().items().size());
    const TraceItem& circle = trace().items()[1];
    EXPECT_NEAR(circle.width, circle.height, 1e-6);
    EXPECT_NEAR(100.0, circle.width, 0.6);
    EXPECT_NEAR(350.0, circle.x, 0.6) << "the press point is the centre";

    window().document().undoStack().undo();
    EXPECT_EQ(1u, trace().items().size());
}

TEST(TraceLayer, aPolyLineHasVerticesAClosingPieceAndAFileEntryThatReadsBack) {
    const std::vector<BLPoint> corners = {BLPoint(10.0, 10.0), BLPoint(110.0, 10.0), BLPoint(60.0, 90.0)};
    const TraceItem open = TraceItem::polyline(corners, false);
    const TraceItem closed = TraceItem::polyline(corners, true);
    EXPECT_TRUE(open.valid());
    EXPECT_EQ(2u, open.segments().size());
    EXPECT_EQ(3u, closed.segments().size());
    EXPECT_EQ(3u + 2u, open.snapPoints().size()) << "vertices and piece midpoints";
    EXPECT_EQ(10.0, open.x);
    EXPECT_EQ(100.0, open.width);
    EXPECT_EQ(80.0, open.height);
    EXPECT_FALSE(TraceItem::polyline({BLPoint(1.0, 1.0)}, false).valid());
    EXPECT_FALSE(TraceItem::polyline({BLPoint(1.0, 1.0), BLPoint(5.0, 5.0)}, true).valid()) << "a closed shape needs three";
    EXPECT_FALSE(TraceItem::polyline({BLPoint(1.0, 1.0), BLPoint(1.0, 1.0)}, false).valid());

    curvy::TraceLayer layer;
    layer.add(open);
    EXPECT_EQ(0u, layer.hitTest(BLPoint(60.0, 10.0), 1.0));
    EXPECT_EQ(1u, layer.hitTest(BLPoint(35.0, 50.0), 1.0)) << "the closing piece is not there when open";
    const TraceItem moved = closed.translated(5.0, -5.0);
    EXPECT_EQ(15.0, moved.points[0].x);
    EXPECT_EQ(5.0, moved.points[0].y);
    EXPECT_EQ(15.0, moved.x);

    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(open);
    document.addTraceItem(closed);
    const std::filesystem::path path = curvytest::tempFile("curvyTracePolyline.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    ASSERT_EQ(2u, reopened.trace().items().size());
    EXPECT_EQ(open, reopened.trace().items()[0]);
    EXPECT_EQ(closed, reopened.trace().items()[1]);
    EXPECT_TRUE(reopened.trace().items()[1].closed);
    std::filesystem::remove(path);
}

namespace {

    class TracePolyLineToolTest : public TraceRectToolTest {
    protected:
        void SetUp() override {
            TraceRectToolTest::SetUp();
            window().runCommand("tool.tracePolyline");
        }
        void click(double x, double y, std::uint32_t keys = 0) {
            window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys);
            canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys);
        }
        bool key(std::uint32_t vk) { return window().tools().current()->keyDown({vk, 0}); }
    };

}

TEST_F(TracePolyLineToolTest, clicksAddVerticesAndEnterFinishesOneOpenShapeInOneUndoStep) {
    EXPECT_EQ("tracePolyline", window().tools().current()->id());
    click(100.0, 100.0);
    click(200.0, 150.0);
    click(150.0, 300.0);
    EXPECT_TRUE(trace().empty()) << "nothing is added until it is finished";
    EXPECT_TRUE(window().tools().current()->busy());
    EXPECT_TRUE(key(newui::vkReturn));
    ASSERT_EQ(1u, trace().items().size());
    const TraceItem& item = trace().items()[0];
    EXPECT_EQ(TraceItem::Kind::PolyLine, item.kind);
    EXPECT_FALSE(item.closed);
    ASSERT_EQ(3u, item.points.size());
    EXPECT_NEAR(150.0, item.points[2].x, 0.6);

    window().document().undoStack().undo();
    EXPECT_TRUE(trace().empty());
}

TEST_F(TracePolyLineToolTest, aShiftVertexStillSnapsWhereTheLockedRayMeetsAnotherLine) {
    window().document().addTraceItem(TraceItem::line(400.0, 50.0, 400.0, 400.0));
    click(100.0, 100.0);
    click(397.0, 103.0, newui::kmShift);
    key(newui::vkReturn);
    ASSERT_EQ(2u, trace().items().size());
    ASSERT_EQ(2u, trace().items()[1].points.size());
    EXPECT_NEAR(400.0, trace().items()[1].points[1].x, 0.01);
    EXPECT_NEAR(100.0, trace().items()[1].points[1].y, 0.01);
}

TEST_F(TracePolyLineToolTest, aVertexNearTheRayToAVanishingPointLocksOntoItLikeALine) {
    window().document().addVanishingPoint(500.0, 100.0);
    click(100.0, 300.0);
    click(300.0, 203.0);   // the ray from (100, 300) to (500, 100) passes through (300, 200)
    key(newui::vkReturn);
    ASSERT_EQ(1u, trace().items().size());
    const TraceItem& item = trace().items()[0];
    ASSERT_EQ(2u, item.points.size());
    const double cross = (item.points[1].x - 100.0) * -200.0 - (item.points[1].y - 300.0) * 400.0;
    EXPECT_NEAR(0.0, cross / std::hypot(400.0, 200.0), 1e-3) << "the vertex is on the line to the vanishing point";
    EXPECT_GT(item.points[1].x, 150.0);

    click(100.0, 300.0);
    click(300.0, 280.0);   // far from the ray: free
    key(newui::vkReturn);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(280.0, trace().items()[1].points[1].y, 0.6);

    window().settings().snap.perspective = false;
    click(50.0, 700.0);
    click(260.0, 423.0);
    key(newui::vkReturn);
    ASSERT_EQ(3u, trace().items().size());
    EXPECT_NEAR(423.0, trace().items()[2].points[1].y, 0.6) << "the Snap card's Perspective switch turns the lock off";
}

TEST_F(TracePolyLineToolTest, aClickOnTheFirstVertexClosesItAndADoubleClickFinishesOpen) {
    click(100.0, 100.0);
    click(300.0, 100.0);
    click(200.0, 250.0);
    click(100.0, 100.0);
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_TRUE(trace().items()[0].closed);
    EXPECT_EQ(3u, trace().items()[0].points.size());

    click(400.0, 400.0);
    click(450.0, 450.0);   // the first press of the double-click adds its vertex; the system sends the second as a double-click
    window().doubleClicked(pen_, at(450.0, 450.0), newui::mbmLeftButton, 0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_FALSE(trace().items()[1].closed);
    EXPECT_FALSE(window().tools().current()->busy());
}

TEST_F(TracePolyLineToolTest, backspaceRemovesTheLastVertexAndEscapeDropsEverything) {
    click(100.0, 100.0);
    click(200.0, 100.0);
    click(200.0, 200.0);
    EXPECT_TRUE(key(newui::vkBackSpace));
    EXPECT_TRUE(key(newui::vkReturn));
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_EQ(2u, trace().items()[0].points.size());

    click(100.0, 100.0);
    click(200.0, 100.0);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_EQ(1u, trace().items().size());
    EXPECT_FALSE(window().tools().current()->busy());
}

TEST_F(TracePolyLineToolTest, oneVertexAddsNothingAndTheCloseOptionClosesOnEnter) {
    click(100.0, 100.0);
    EXPECT_TRUE(key(newui::vkReturn));
    EXPECT_TRUE(trace().empty());

    auto* tool = dynamic_cast<curvy::TracePolyLineTool*>(window().tools().current());
    ASSERT_NE(nullptr, tool);
    ASSERT_EQ(1u, tool->options().size());
    tool->options()[0].set(1.0);
    click(100.0, 100.0);
    click(300.0, 100.0);
    click(200.0, 250.0);
    key(newui::vkReturn);
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_TRUE(trace().items()[0].closed);
}

TEST(TraceLayer, aCurveNeedsOnlyTwoPointsAndPassesThroughEveryOneItGets) {
    const TraceItem two = TraceItem::curve({BLPoint(10.0, 10.0), BLPoint(110.0, 10.0)}, false);
    EXPECT_TRUE(two.valid());
    EXPECT_EQ(1u, two.curvePieces().size());
    curvy::TraceLayer layer;
    layer.add(two);
    EXPECT_EQ(0u, layer.hitTest(BLPoint(60.0, 10.0), 0.5)) << "two points make a straight piece";

    const std::vector<BLPoint> bent = {BLPoint(0.0, 0.0), BLPoint(100.0, 80.0), BLPoint(200.0, 0.0)};
    const TraceItem three = TraceItem::curve(bent, false);
    EXPECT_EQ(2u, three.curvePieces().size());
    EXPECT_EQ(3u, three.snapPoints().size());
    curvy::TraceLayer second;
    second.add(three);
    EXPECT_EQ(0u, second.hitTest(BLPoint(100.0, 80.0), 0.5)) << "it goes through the middle point";
    EXPECT_EQ(1u, second.hitTest(BLPoint(50.0, 40.0), 0.5)) << "and is not the straight polyline between them";

    const TraceItem loop = TraceItem::curve(bent, true);
    EXPECT_EQ(3u, loop.curvePieces().size());
    EXPECT_FALSE(TraceItem::curve({BLPoint(0.0, 0.0), BLPoint(9.0, 9.0)}, true).valid());
    EXPECT_FALSE(TraceItem::curve({BLPoint(0.0, 0.0)}, false).valid());

    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(two);
    document.addTraceItem(loop);
    const std::filesystem::path path = curvytest::tempFile("curvyTraceCurve.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    ASSERT_EQ(2u, reopened.trace().items().size());
    EXPECT_EQ(TraceItem::Kind::Curve, reopened.trace().items()[1].kind);
    EXPECT_EQ(loop, reopened.trace().items()[1]);
    std::filesystem::remove(path);
}

namespace {

    class TraceCurveToolTest : public TracePolyLineToolTest {
    protected:
        void SetUp() override {
            TracePolyLineToolTest::SetUp();
            window().runCommand("tool.traceCurve");
        }
    };

}

TEST_F(TraceCurveToolTest, twoClicksAreEnoughAndMoreClicksAreAllowed) {
    EXPECT_EQ("traceCurve", window().tools().current()->id());
    click(100.0, 100.0);
    click(300.0, 200.0);
    EXPECT_TRUE(key(newui::vkReturn));
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_EQ(TraceItem::Kind::Curve, trace().items()[0].kind);
    EXPECT_EQ(2u, trace().items()[0].points.size());

    click(100.0, 400.0);
    click(200.0, 450.0);
    click(300.0, 400.0);
    click(400.0, 450.0);
    EXPECT_TRUE(key(newui::vkReturn));
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_EQ(4u, trace().items()[1].points.size());
    EXPECT_FALSE(trace().items()[1].closed);

    window().document().undoStack().undo();
    EXPECT_EQ(1u, trace().items().size());
}

TEST_F(TraceCurveToolTest, aClickOnTheFirstPointClosesIt) {
    click(100.0, 100.0);
    click(300.0, 100.0);
    click(200.0, 250.0);
    click(100.0, 100.0);
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_TRUE(trace().items()[0].closed);
}

TEST(TraceArcItem, threePointsGiveTheCircleAndTheArcBetweenTheEnds) {
    const TraceItem upper = TraceItem::arc(BLPoint(100.0, 0.0), BLPoint(0.0, 100.0), BLPoint(-100.0, 0.0));
    ASSERT_TRUE(upper.valid());
    BLPoint centre;
    double radius = 0.0;
    ASSERT_TRUE(upper.arcCircle(centre, radius));
    EXPECT_NEAR(0.0, centre.x, 1e-9);
    EXPECT_NEAR(0.0, centre.y, 1e-9);
    EXPECT_NEAR(100.0, radius, 1e-9);
    EXPECT_NEAR(-100.0, upper.x, 1e-6);
    EXPECT_NEAR(200.0, upper.width, 1e-6);
    EXPECT_NEAR(0.0, upper.y, 1e-6);
    EXPECT_NEAR(100.0, upper.height, 1e-6);
    EXPECT_NEAR(0.0, upper.distanceTo(BLPoint(0.0, 100.0)), 0.01);
    EXPECT_GT(upper.distanceTo(BLPoint(0.0, -100.0)), 50.0) << "the other half of the circle is not part of it";

    const TraceItem longWay = TraceItem::arc(BLPoint(100.0, 0.0), BLPoint(0.0, -100.0), BLPoint(0.0, 100.0));
    EXPECT_NEAR(0.0, longWay.distanceTo(BLPoint(-100.0, 0.0)), 0.5) << "the way round follows the middle point";
    EXPECT_GT(longWay.distanceTo(BLPoint(70.7, 70.7)), 20.0);

    const TraceItem straight = TraceItem::arc(BLPoint(0.0, 0.0), BLPoint(5.0, 5.0), BLPoint(10.0, 10.0));
    EXPECT_FALSE(straight.arcCircle(centre, radius));
    EXPECT_TRUE(straight.valid());
    EXPECT_NEAR(0.0, straight.distanceTo(BLPoint(7.0, 7.0)), 1e-9);

    EXPECT_FALSE(TraceItem::arc(BLPoint(1.0, 1.0), BLPoint(1.0, 1.0), BLPoint(1.0, 1.0)).valid());
    EXPECT_EQ(4u, upper.snapPoints().size()) << "the two ends, the middle of the arc and the centre";
}

TEST(TraceArcItem, aCentreStartAndEndGoRoundTheChosenWay) {
    const TraceItem counter = TraceItem::arcFromCentre(BLPoint(0.0, 0.0), BLPoint(100.0, 0.0), BLPoint(0.0, -50.0), false);
    ASSERT_EQ(3u, counter.points.size());
    EXPECT_NEAR(100.0, counter.points[0].x, 1e-9);
    EXPECT_NEAR(0.0, counter.points[2].x, 1e-6);
    EXPECT_NEAR(-100.0, counter.points[2].y, 1e-6) << "counterclockwise on the page, y down: east to north, ending on the circle";
    EXPECT_LT(counter.points[1].y, 0.0);

    const TraceItem clock = TraceItem::arcFromCentre(BLPoint(0.0, 0.0), BLPoint(100.0, 0.0), BLPoint(0.0, -50.0), true);
    EXPECT_NEAR(-100.0, clock.points[2].y, 1e-6);
    EXPECT_LT(clock.points[1].x, 0.0) << "the long way round, through the west";

    EXPECT_FALSE(TraceItem::arcFromCentre(BLPoint(5.0, 5.0), BLPoint(5.0, 5.0), BLPoint(9.0, 9.0), false).valid());
}

TEST(TraceArcItem, anArcMovesAndSurvivesSavingAndOpening) {
    const TraceItem arc = TraceItem::arc(BLPoint(100.0, 300.0), BLPoint(200.0, 200.0), BLPoint(300.0, 300.0));
    const TraceItem moved = arc.translated(10.0, 5.0);
    EXPECT_EQ(110.0, moved.points[0].x);
    EXPECT_EQ(TraceItem::Kind::Arc, moved.kind);
    EXPECT_EQ("arc", TraceItem::kindName(TraceItem::Kind::Arc));
    EXPECT_FALSE(TraceItem::arc(BLPoint(0.0, 0.0), BLPoint(1.0, 1.0), BLPoint(2.0, 0.0)).closed);

    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(arc);
    const std::filesystem::path path = curvytest::tempFile("curvyTraceArc.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    ASSERT_EQ(1u, reopened.trace().items().size());
    EXPECT_EQ(arc, reopened.trace().items()[0]);
    std::filesystem::remove(path);
}

namespace {

    class TraceArcToolTest : public TracePolyLineToolTest {
    protected:
        void SetUp() override {
            TracePolyLineToolTest::SetUp();
            window().runCommand("tool.traceArc");
        }
        curvy::TraceArcTool& arcTool() { return static_cast<curvy::TraceArcTool&>(*window().tools().current()); }
    };

}

TEST_F(TraceArcToolTest, threeClicksAddOneArcInOneUndoStep) {
    EXPECT_EQ("traceArc", window().tools().current()->id());
    click(100.0, 300.0);
    click(200.0, 200.0);
    EXPECT_TRUE(trace().empty());
    EXPECT_TRUE(window().tools().current()->busy());
    click(300.0, 300.0);
    ASSERT_EQ(1u, trace().items().size());
    const TraceItem& item = trace().items()[0];
    EXPECT_EQ(TraceItem::Kind::Arc, item.kind);
    EXPECT_NEAR(200.0, item.points[1].x, 0.6);
    EXPECT_NEAR(300.0, item.points[2].x, 0.6);
    EXPECT_FALSE(window().tools().current()->busy());

    window().document().undoStack().undo();
    EXPECT_TRUE(trace().empty());
}

TEST_F(TraceArcToolTest, theCentreModeTakesCentreStartAndEnd) {
    arcTool().setMode(curvy::TraceArcTool::Mode::CentreStartEnd);
    click(200.0, 300.0);
    click(300.0, 300.0);
    click(200.0, 200.0);
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_NEAR(300.0, trace().items()[0].points[0].x, 0.6);
    EXPECT_NEAR(200.0, trace().items()[0].points[2].x, 0.6);
    EXPECT_NEAR(200.0, trace().items()[0].points[2].y, 0.6);
    EXPECT_LT(trace().items()[0].points[1].y, 300.0) << "counterclockwise: through the top";

    arcTool().setClockwise(true);
    click(200.0, 500.0);
    click(300.0, 500.0);
    click(200.0, 400.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_GT(trace().items()[1].points[1].y, 500.0) << "clockwise: the long way, through the bottom";
}

TEST_F(TraceArcToolTest, escapeAndBackspaceDropClicksAndChangingTheModeStartsOver) {
    click(100.0, 300.0);
    click(200.0, 200.0);
    EXPECT_TRUE(key(newui::vkBackSpace));
    EXPECT_EQ(1u, arcTool().points().size());
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_FALSE(window().tools().current()->busy());
    click(100.0, 300.0);
    arcTool().setMode(curvy::TraceArcTool::Mode::CentreStartEnd);
    EXPECT_TRUE(arcTool().points().empty());
    EXPECT_TRUE(trace().empty());
}

namespace {

    double figureValue(const TraceItem& item, const std::string& name) {
        for (const curvy::TraceFigure& figure : curvy::tracedimensions::figures(item)) {
            if (figure.name == name) {
                return figure.value;
            }
        }
        return -1e9;
    }

}

TEST(TraceDimensions, rectsAndEllipsesResizeFromTheirTopLeftCorner) {
    const TraceItem rect = TraceItem::rect(10.0, 20.0, 110.0, 70.0);
    EXPECT_EQ(100.0, figureValue(rect, "width"));
    EXPECT_EQ(50.0, figureValue(rect, "height"));
    const std::optional<TraceItem> wider = curvy::tracedimensions::apply(rect, "width", 150.0);
    ASSERT_TRUE(wider.has_value());
    EXPECT_EQ(10.0, wider->x);
    EXPECT_EQ(150.0, wider->width);
    EXPECT_EQ(50.0, wider->height);
    EXPECT_FALSE(curvy::tracedimensions::apply(rect, "width", 0.0).has_value());
    EXPECT_FALSE(curvy::tracedimensions::apply(rect, "width", -5.0).has_value());
    EXPECT_FALSE(curvy::tracedimensions::apply(rect, "radius", 5.0).has_value());
    const std::optional<TraceItem> taller = curvy::tracedimensions::apply(TraceItem::ellipse(0.0, 0.0, 40.0, 20.0), "height", 30.0);
    ASSERT_TRUE(taller.has_value());
    EXPECT_EQ(TraceItem::Kind::Ellipse, taller->kind);
    EXPECT_EQ(30.0, taller->height);
}

TEST(TraceDimensions, aLineKeepsItsStartAndAngleWhileItsLengthChangesAndHasNoAngleFigure) {
    const TraceItem line = TraceItem::line(10.0, 10.0, 110.0, 10.0);
    EXPECT_NEAR(100.0, figureValue(line, "length"), 1e-9);
    EXPECT_EQ(1u, curvy::tracedimensions::figures(line).size());
    const std::optional<TraceItem> shorter = curvy::tracedimensions::apply(line, "length", 40.0);
    ASSERT_TRUE(shorter.has_value());
    EXPECT_NEAR(50.0, shorter->endX(), 1e-9);
    EXPECT_FALSE(curvy::tracedimensions::apply(line, "angle", 90.0).has_value());
}

TEST(TraceDimensions, anArcChangesRadiusSweepAndLengthAndKeepsItsDirection) {
    const TraceItem half = TraceItem::arc(BLPoint(100.0, 0.0), BLPoint(0.0, 100.0), BLPoint(-100.0, 0.0));
    EXPECT_NEAR(100.0, figureValue(half, "radius"), 1e-9);
    EXPECT_NEAR(180.0, figureValue(half, "sweep"), 1e-9);
    EXPECT_NEAR(314.159265, figureValue(half, "length"), 1e-5);

    const std::optional<TraceItem> smaller = curvy::tracedimensions::apply(half, "radius", 50.0);
    ASSERT_TRUE(smaller.has_value());
    EXPECT_NEAR(50.0, figureValue(*smaller, "radius"), 1e-6);
    EXPECT_NEAR(180.0, figureValue(*smaller, "sweep"), 1e-6);
    EXPECT_NEAR(50.0, smaller->points[0].x, 1e-6) << "the centre and the start angle stay";

    const std::optional<TraceItem> quarter = curvy::tracedimensions::apply(half, "sweep", 90.0);
    ASSERT_TRUE(quarter.has_value());
    EXPECT_NEAR(90.0, figureValue(*quarter, "sweep"), 1e-6);
    EXPECT_NEAR(100.0, quarter->points[0].x, 1e-6);
    EXPECT_GT(quarter->points[1].y, 0.0) << "it still goes through the lower half, where it went before";

    const std::optional<TraceItem> shorter = curvy::tracedimensions::apply(half, "length", 100.0);
    ASSERT_TRUE(shorter.has_value());
    EXPECT_NEAR(100.0, figureValue(*shorter, "length"), 1e-6);

    EXPECT_FALSE(curvy::tracedimensions::apply(half, "sweep", 360.0).has_value());
    EXPECT_FALSE(curvy::tracedimensions::apply(half, "radius", 0.0).has_value());
    EXPECT_FALSE(curvy::tracedimensions::apply(half, "length", 700.0).has_value());

    const TraceItem straight = TraceItem::arc(BLPoint(0.0, 0.0), BLPoint(5.0, 0.0), BLPoint(10.0, 0.0));
    ASSERT_EQ(1u, curvy::tracedimensions::figures(straight).size());
    EXPECT_FALSE(curvy::tracedimensions::figures(straight)[0].editable);
}

TEST(TraceDimensions, aPolylinePieceMovesEveryLaterVertexAndACurveIsReadOnly) {
    const TraceItem open = TraceItem::polyline({BLPoint(0.0, 0.0), BLPoint(100.0, 0.0), BLPoint(100.0, 100.0)}, false);
    EXPECT_EQ(2u, curvy::tracedimensions::figures(open).size());
    EXPECT_EQ(100.0, figureValue(open, "length1"));
    const std::optional<TraceItem> longer = curvy::tracedimensions::apply(open, "length1", 150.0);
    ASSERT_TRUE(longer.has_value());
    EXPECT_EQ(150.0, longer->points[1].x);
    EXPECT_EQ(150.0, longer->points[2].x);
    EXPECT_EQ(100.0, longer->points[2].y);
    EXPECT_EQ(150.0, longer->width) << "the box follows";

    const TraceItem closed = TraceItem::polyline({BLPoint(0.0, 0.0), BLPoint(100.0, 0.0), BLPoint(100.0, 100.0)}, true);
    EXPECT_EQ(3u, curvy::tracedimensions::figures(closed).size());
    EXPECT_TRUE(curvy::tracedimensions::figures(closed)[1].editable);
    EXPECT_FALSE(curvy::tracedimensions::figures(closed)[2].editable);
    EXPECT_FALSE(curvy::tracedimensions::apply(closed, "length3", 10.0).has_value());
    EXPECT_FALSE(curvy::tracedimensions::apply(open, "length9", 10.0).has_value());

    const TraceItem curve = TraceItem::curve({BLPoint(0.0, 0.0), BLPoint(100.0, 0.0)}, false);
    ASSERT_EQ(1u, curvy::tracedimensions::figures(curve).size());
    EXPECT_NEAR(100.0, curvy::tracedimensions::figures(curve)[0].value, 1e-6);
    EXPECT_FALSE(curvy::tracedimensions::figures(curve)[0].editable);
    EXPECT_FALSE(curvy::tracedimensions::apply(curve, "length", 50.0).has_value());
}

namespace {

    class TraceDimensionToolTest : public TracePolyLineToolTest {
    protected:
        void SetUp() override {
            TracePolyLineToolTest::SetUp();
            window().document().addTraceItem(TraceItem::rect(100.0, 100.0, 300.0, 200.0));
            window().runCommand("tool.traceDimension");
        }
        curvy::TraceDimensionTool& dimensionTool() { return static_cast<curvy::TraceDimensionTool&>(*window().tools().current()); }
        newui::Point centreOf(std::size_t label) {
            const newui::Rect& r = dimensionTool().labels()[label].rect;
            return newui::Point(r.left() + r.width() * 0.5f, r.top() + r.height() * 0.5f);
        }
    };

}

TEST_F(TraceDimensionToolTest, aClickOnAShapeLabelsItsFiguresAndAClickElsewhereDropsThem) {
    EXPECT_EQ("traceDimension", window().tools().current()->id());
    EXPECT_FALSE(dimensionTool().chosen().has_value());
    click(200.0, 100.0);
    ASSERT_TRUE(dimensionTool().chosen().has_value());
    EXPECT_EQ(0u, *dimensionTool().chosen());
    ASSERT_EQ(2u, dimensionTool().labels().size());
    EXPECT_EQ("width", dimensionTool().labels()[0].figure.name);
    click(500.0, 600.0);
    EXPECT_FALSE(dimensionTool().chosen().has_value());
    EXPECT_TRUE(dimensionTool().labels().empty());
}

TEST_F(TraceDimensionToolTest, theFieldOutlivesAToolThatGoesWhileEditingAndNoLongerCallsIt) {
    curvy::ToolContext context{window().document(), window().graph().selectionModel(), canvas(), window().settings()};
    context.say = [](const std::string&) {};
    context.documentOpen = []() { return true; };
    context.graphShown = []() { return false; };
    context.menuOpen = []() { return false; };
    auto other = std::make_unique<curvy::TraceDimensionTool>(context);
    other->choose(0);
    ASSERT_FALSE(other->labels().empty());
    const newui::Rect& r = other->labels().front().rect;
    ASSERT_TRUE(other->beginEdit(newui::Point(r.left() + r.width() * 0.5f, r.top() + r.height() * 0.5f)));
    auto* field = dynamic_cast<curvy::DimensionField*>(canvas().findView("traceDimensionField"));
    ASSERT_NE(nullptr, field);
    EXPECT_FALSE(field->onCommit.empty());
    EXPECT_FALSE(field->onClosed.empty());
    other.reset();
    EXPECT_TRUE(field->onCommit.empty());
    EXPECT_TRUE(field->onClosed.empty());
    field->setText(u"150pt");
    field->onReturnPressed(*field);
    field->onLostFocus(*field);
    EXPECT_EQ(200.0, trace().items()[0].width);
}

TEST_F(TraceDimensionToolTest, doubleClickingAFigureAndTypingAValueResizesTheShapeInOneUndoStep) {
    click(200.0, 100.0);
    ASSERT_EQ(2u, dimensionTool().labels().size());
    ASSERT_TRUE(dimensionTool().beginEdit(centreOf(0)));
    EXPECT_TRUE(dimensionTool().editing());
    EXPECT_TRUE(window().tools().current()->busy());
    EXPECT_TRUE(dimensionTool().commitEdit("150pt"));
    EXPECT_FALSE(dimensionTool().editing());
    EXPECT_EQ(150.0, trace().items()[0].width);
    EXPECT_EQ(100.0, trace().items()[0].x);

    window().document().undoStack().undo();
    EXPECT_EQ(200.0, trace().items()[0].width);
}

TEST_F(TraceDimensionToolTest, textThatIsNotALengthOrAValueThatDoesNotFitChangesNothing) {
    click(200.0, 100.0);
    ASSERT_TRUE(dimensionTool().beginEdit(centreOf(1)));
    EXPECT_FALSE(dimensionTool().commitEdit("tall"));
    EXPECT_EQ(100.0, trace().items()[0].height);
    ASSERT_TRUE(dimensionTool().beginEdit(centreOf(1)));
    EXPECT_FALSE(dimensionTool().commitEdit("-5pt"));
    EXPECT_EQ(100.0, trace().items()[0].height);
    ASSERT_TRUE(dimensionTool().beginEdit(centreOf(1)));
    dimensionTool().cancelEdit();
    EXPECT_FALSE(dimensionTool().editing());
}

namespace {

    class TraceLineToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Trace", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().settings().snap.artboards = false;
            window().runCommand("tool.traceLine");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void drag(double x1, double y1, double x2, double y2, std::uint32_t keys = 0) {
            window().pressed(pen_, at(x1, y1), newui::mbmLeftButton, keys);
            canvas().onMouseMove(canvas(), at((x1 + x2) / 2.0, (y1 + y2) / 2.0), newui::mbmLeftButton, keys);
            canvas().onMouseMove(canvas(), at(x2, y2), newui::mbmLeftButton, keys);
            canvas().onMouseUp(canvas(), at(x2, y2), newui::mbmLeftButton, keys);
        }
        const curvy::TraceLayer& trace() { return window().document().trace(); }

        newui::PenState pen_;
    };

}

TEST_F(TraceLineToolTest, aDragAddsOneLineAndNothingToTheGraph) {
    const std::size_t nodesBefore = window().document().network().nodeCount();
    drag(100.0, 150.0, 300.0, 260.0);
    ASSERT_EQ(1u, trace().items().size());
    const TraceItem& item = trace().items()[0];
    EXPECT_EQ(TraceItem::Kind::Line, item.kind);
    EXPECT_NEAR(100.0, item.x, 0.6);
    EXPECT_NEAR(300.0, item.endX(), 0.6);
    EXPECT_NEAR(260.0, item.endY(), 0.6);
    EXPECT_EQ(nodesBefore, window().document().network().nodeCount());
    window().document().undoStack().undo();
    EXPECT_TRUE(trace().empty());
}

TEST_F(TraceLineToolTest, shiftLocksTheAngleAndAClickAddsNothing) {
    drag(100.0, 100.0, 300.0, 130.0, newui::kmShift);
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_NEAR(0.0, trace().items()[0].height, 1e-6) << "30 points off horizontal over 200 goes onto the 0 degree ray";
    EXPECT_NEAR(std::hypot(200.0, 30.0), trace().items()[0].width, 1.0) << "the length is kept, only the angle changes";

    drag(100.0, 100.0, 100.5, 100.5);
    EXPECT_EQ(1u, trace().items().size());
}

TEST_F(TraceLineToolTest, shiftStillSnapsWhereTheLockedRayMeetsAnotherLine) {
    window().document().addTraceItem(TraceItem::line(400.0, 50.0, 400.0, 400.0));
    drag(100.0, 100.0, 397.0, 103.0, newui::kmShift);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(400.0, trace().items()[1].endX(), 0.01) << "the end lands on the crossing, on the horizontal ray";
    EXPECT_NEAR(100.0, trace().items()[1].endY(), 0.01);
}

TEST_F(TraceLineToolTest, aLineStartedOnAnEdgeLocksSquareToItWhenTheDragIsNearlySquare) {
    window().document().addTraceItem(TraceItem::line(100.0, 200.0, 300.0, 200.0));
    drag(220.0, 200.0, 226.0, 330.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(220.0, trace().items()[1].x, 0.01);
    EXPECT_NEAR(0.0, trace().items()[1].width, 1e-6) << "6 points over 130 is about 2.6 degrees off square, so it locks";
    EXPECT_NEAR(130.0, trace().items()[1].height, 1.0);

    drag(220.0, 200.0, 220.0, 70.0);
    EXPECT_NEAR(-130.0, trace().items()[2].height, 1.0) << "either side of the edge works";
    EXPECT_NEAR(0.0, trace().items()[2].width, 1e-6);

    drag(240.0, 200.0, 280.0, 330.0);
    EXPECT_NEAR(40.0, trace().items()[3].width, 1.0) << "17 degrees off square does not lock";

    drag(240.0, 200.0, 246.0, 330.0, newui::kmCtrl);
    EXPECT_NEAR(6.0, trace().items()[4].width, 1.0) << "Ctrl turns the lock off";
}

TEST_F(TraceLineToolTest, theEndStillSnapsWhenTheStartSnappedOntoAnEdge) {
    window().document().addTraceItem(TraceItem::line(100.0, 200.0, 300.0, 200.0));
    window().document().addTraceItem(TraceItem::rect(350.0, 300.0, 450.0, 380.0));
    drag(220.0, 200.0, 347.0, 303.0);
    ASSERT_EQ(3u, trace().items().size());
    EXPECT_NEAR(350.0, trace().items()[2].endX(), 0.01) << "the far end landed on the rectangle's corner";
    EXPECT_NEAR(300.0, trace().items()[2].endY(), 0.01);

    drag(220.0, 200.0, 217.0, 304.0);
    ASSERT_EQ(4u, trace().items().size());
    EXPECT_NEAR(0.0, trace().items()[3].width, 0.01) << "nearly square: locks square";

    window().document().addTraceItem(TraceItem::rect(222.0, 300.0, 260.0, 340.0));
    drag(220.0, 200.0, 224.0, 296.0);
    ASSERT_EQ(6u, trace().items().size());
    EXPECT_NEAR(222.0, trace().items()[5].endX(), 0.01) << "a corner within reach beats the square lock";
    EXPECT_NEAR(300.0, trace().items()[5].endY(), 0.01);
}

TEST_F(TraceLineToolTest, aSquareLockedEndAlsoSnapsToWhereTheRayMeetsAnotherShape) {
    window().document().addTraceItem(TraceItem::line(100.0, 200.0, 300.0, 200.0));
    window().document().addTraceItem(TraceItem::line(50.0, 100.0, 500.0, 100.0));
    drag(220.0, 200.0, 222.0, 104.0);
    ASSERT_EQ(3u, trace().items().size());
    EXPECT_NEAR(0.0, trace().items()[2].width, 1e-6) << "square to the first line";
    EXPECT_NEAR(100.0, trace().items()[2].endY(), 0.01) << "and ended exactly on the second line";

    window().document().setGuidesVisible(true);
    window().document().addGuide(false, 60.0);
    drag(220.0, 200.0, 222.0, 64.0);
    ASSERT_EQ(4u, trace().items().size());
    EXPECT_NEAR(60.0, trace().items()[3].endY(), 0.01) << "a horizontal guide is met by the ray too";
}

TEST_F(TraceLineToolTest, aSquareLockedEndLinesUpWithTheYOfAnotherShapesEnd) {
    window().document().addTraceItem(TraceItem::line(100.0, 100.0, 500.0, 100.0));
    window().document().addTraceItem(TraceItem::line(400.0, 100.0, 400.0, 340.0));
    drag(200.0, 100.0, 203.0, 336.0);
    ASSERT_EQ(3u, trace().items().size());
    EXPECT_NEAR(0.0, trace().items()[2].width, 1e-6) << "square to the top line";
    EXPECT_NEAR(340.0, trace().items()[2].endY(), 0.01) << "same y as the end of the vertical line on the right";

    drag(250.0, 100.0, 253.0, 380.0);
    EXPECT_NEAR(380.0, trace().items()[3].endY(), 0.6) << "nothing to line up with out of reach";
}

TEST_F(TraceLineToolTest, aFreeEndLinesUpWithAnotherShapeOrWithItsOwnStart) {
    window().document().addTraceItem(TraceItem::rect(300.0, 300.0, 400.0, 380.0));
    drag(100.0, 100.0, 220.0, 303.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(220.0, trace().items()[1].endX(), 0.6) << "nothing to line up with in x";
    EXPECT_NEAR(300.0, trace().items()[1].endY(), 0.01) << "y lined up with the rectangle's top corners";

    drag(100.0, 100.0, 400.0, 104.0);
    EXPECT_NEAR(100.0, trace().items()[2].endY(), 0.01) << "level with its own start";
    EXPECT_NEAR(400.0, trace().items()[2].endX(), 0.01) << "x lined up with the rectangle's right edge corner";

    drag(100.0, 100.0, 220.0, 303.0, newui::kmCtrl);
    EXPECT_NEAR(303.0, trace().items()[3].endY(), 0.6) << "Ctrl turns the line-up off too";
}

TEST_F(TraceLineToolTest, endsSnapToTheCrossingOfTwoShapesToo) {
    window().document().addTraceItem(TraceItem::line(100.0, 200.0, 300.0, 200.0));
    window().document().addTraceItem(TraceItem::line(200.0, 100.0, 200.0, 300.0));
    drag(203.0, 197.0, 400.0, 400.0);
    ASSERT_EQ(3u, trace().items().size());
    EXPECT_EQ(200.0, trace().items()[2].x);
    EXPECT_EQ(200.0, trace().items()[2].y);
}

namespace {

    class TraceSelectToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Trace", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().document().addTraceItem(TraceItem::rect(100.0, 100.0, 200.0, 180.0));
            window().document().addTraceItem(TraceItem::rect(300.0, 300.0, 400.0, 360.0));
            window().runCommand("tool.traceSelect");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::TraceSelectTool& tool() { return *static_cast<curvy::TraceSelectTool*>(window().tools().find("traceSelect")); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void drag(double x1, double y1, double x2, double y2, std::uint32_t keys = 0) {
            window().pressed(pen_, at(x1, y1), newui::mbmLeftButton, keys);
            canvas().onMouseMove(canvas(), at((x1 + x2) / 2.0, (y1 + y2) / 2.0), newui::mbmLeftButton, keys);
            canvas().onMouseMove(canvas(), at(x2, y2), newui::mbmLeftButton, keys);
            canvas().onMouseUp(canvas(), at(x2, y2), newui::mbmLeftButton, keys);
        }
        const curvy::TraceLayer& trace() { return window().document().trace(); }
        bool key(std::uint32_t vk) { return tool().keyDown(curvy::ToolKeyEvent{vk, 0}); }

        newui::PenState pen_;
    };

}

TEST_F(TraceSelectToolTest, aClickOnAnOutlineSelectsItAndTheInsideDoesNot) {
    drag(150.0, 100.0, 150.0, 100.0);
    EXPECT_EQ((std::vector<std::size_t>{0}), tool().selection());
    drag(350.0, 330.0, 350.0, 330.0);
    EXPECT_TRUE(tool().selection().empty()) << "the middle of a rectangle is empty canvas, which clears the selection";
    drag(350.0, 300.0, 350.0, 300.0);
    EXPECT_EQ((std::vector<std::size_t>{1}), tool().selection());
}

TEST(TraceItemScale, everyKindScalesAboutThePivotAndABadFactorChangesNothing) {
    const TraceItem rect = TraceItem::rect(100.0, 100.0, 200.0, 180.0);
    const TraceItem scaled = rect.scaledAbout(BLPoint(100.0, 100.0), 2.0, 0.5);
    EXPECT_DOUBLE_EQ(100.0, scaled.x);
    EXPECT_DOUBLE_EQ(200.0, scaled.width);
    EXPECT_DOUBLE_EQ(40.0, scaled.height);
    const TraceItem aroundCentre = rect.scaledAbout(BLPoint(150.0, 140.0), 2.0, 2.0);
    EXPECT_DOUBLE_EQ(50.0, aroundCentre.x) << "the pivot stays put";
    EXPECT_DOUBLE_EQ(60.0, aroundCentre.y);

    const TraceItem line = TraceItem::line(10.0, 10.0, 30.0, 0.0);
    const TraceItem longer = line.scaledAbout(BLPoint(10.0, 10.0), 3.0, 3.0);
    EXPECT_DOUBLE_EQ(60.0, longer.width) << "a line's vector scales with the pivot at its start";
    EXPECT_DOUBLE_EQ(-30.0, longer.height);

    const TraceItem poly = TraceItem::polyline({BLPoint(0.0, 0.0), BLPoint(10.0, 0.0), BLPoint(10.0, 10.0)}, false);
    const TraceItem bigger = poly.scaledAbout(BLPoint(0.0, 0.0), 2.0, 3.0);
    EXPECT_DOUBLE_EQ(20.0, bigger.points[2].x);
    EXPECT_DOUBLE_EQ(30.0, bigger.points[2].y);
    EXPECT_DOUBLE_EQ(20.0, bigger.width) << "the box follows the vertices";
    EXPECT_DOUBLE_EQ(30.0, bigger.height);

    EXPECT_EQ(rect, rect.scaledAbout(BLPoint(0.0, 0.0), 0.0, 1.0));
    EXPECT_EQ(rect, rect.scaledAbout(BLPoint(0.0, 0.0), 1.0, std::nan("")));
}

TEST(TraceDocument, severalShapesScaleInOneUndoStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(TraceItem::rect(100.0, 100.0, 200.0, 180.0));
    document.addTraceItem(TraceItem::rect(300.0, 300.0, 400.0, 360.0));
    document.scaleTraceItems({1, 0, 0}, BLPoint(100.0, 100.0), 2.0, 2.0);
    EXPECT_DOUBLE_EQ(200.0, document.trace().items()[0].width);
    EXPECT_DOUBLE_EQ(500.0, document.trace().items()[1].x);
    document.undoStack().undo();
    EXPECT_DOUBLE_EQ(100.0, document.trace().items()[0].width);
    EXPECT_DOUBLE_EQ(300.0, document.trace().items()[1].x);
    const std::string steps = document.undoStack().undoDescription();
    document.scaleTraceItems({0}, BLPoint(0.0, 0.0), 1.0, 1.0);
    document.scaleTraceItems({}, BLPoint(0.0, 0.0), 2.0, 2.0);
    EXPECT_EQ(steps, document.undoStack().undoDescription()) << "a factor of 1 or no shapes is not a step";
    EXPECT_THROW(document.scaleTraceItems({0, 9}, BLPoint(0.0, 0.0), 2.0, 2.0), std::runtime_error);
    EXPECT_THROW(document.scaleTraceItems({0}, BLPoint(0.0, 0.0), 0.0, 2.0), std::runtime_error);
    document.setTraceLocked(true);
    EXPECT_THROW(document.scaleTraceItems({0}, BLPoint(0.0, 0.0), 2.0, 2.0), std::runtime_error);
}

TEST_F(TraceSelectToolTest, widthAndHeightResizeTheSelectionAboutItsTopLeftAndTheLockKeepsTheProportions) {
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(6u, options.size());
    EXPECT_FALSE(options[0].enabled()) << "nothing is selected";
    drag(150.0, 100.0, 150.0, 100.0);
    drag(350.0, 300.0, 350.0, 300.0, newui::kmShift);
    ASSERT_EQ((std::vector<std::size_t>{0, 1}), tool().selection());
    ASSERT_TRUE(options[0].enabled());
    EXPECT_FALSE(options[0].text().empty());
    EXPECT_FALSE(options[0].setText("nonsense"));

    // The two rectangles span (100, 100) to (400, 360): 300 by 260 points.
    ASSERT_TRUE(options[0].setText("600pt"));
    EXPECT_DOUBLE_EQ(200.0, trace().items()[0].width) << "locked: both sides doubled";
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].x) << "about the top left of the selection";
    EXPECT_DOUBLE_EQ(500.0, trace().items()[1].x);
    EXPECT_DOUBLE_EQ(160.0, trace().items()[0].height);
    options[2].set(0.0);
    ASSERT_TRUE(options[1].setText("260pt"));   // the selection is 520 points high now, so the height is halved
    EXPECT_DOUBLE_EQ(200.0, trace().items()[0].width) << "unlocked: the width is unchanged";
    EXPECT_NEAR(80.0, trace().items()[0].height, 1e-9);
    window().document().undoStack().undo();
    EXPECT_NEAR(160.0, trace().items()[0].height, 1e-9);
}

TEST(TraceItem, rotatingTurnsEveryKindAboutThePivot) {
    constexpr double kHalfPi = 1.57079632679489661923;
    const BLPoint origin(0.0, 0.0);
    const TraceItem line = TraceItem::line(10.0, 0.0, 20.0, 0.0).rotatedAbout(origin, kHalfPi);
    EXPECT_EQ(TraceItem::Kind::Line, line.kind);
    EXPECT_NEAR(0.0, line.x, 1e-9);
    EXPECT_NEAR(10.0, line.y, 1e-9) << "clockwise on the page (y down): +x turns to +y";
    EXPECT_NEAR(0.0, line.width, 1e-9);
    EXPECT_NEAR(10.0, line.height, 1e-9);

    const TraceItem rect = TraceItem::rect(10.0, 0.0, 30.0, 10.0).rotatedAbout(origin, kHalfPi);
    ASSERT_EQ(TraceItem::Kind::PolyLine, rect.kind) << "a rect cannot be stored turned";
    EXPECT_TRUE(rect.closed);
    ASSERT_EQ(4u, rect.points.size());
    EXPECT_NEAR(0.0, rect.points[0].x, 1e-9);
    EXPECT_NEAR(10.0, rect.points[0].y, 1e-9);
    EXPECT_NEAR(-10.0, rect.x, 1e-9) << "the box follows the corners";
    EXPECT_NEAR(10.0, rect.width, 1e-9);
    EXPECT_NEAR(20.0, rect.height, 1e-9);

    const TraceItem ellipse = TraceItem::ellipse(0.0, 0.0, 40.0, 20.0).rotatedAbout(BLPoint(20.0, 10.0), kHalfPi);
    ASSERT_EQ(TraceItem::Kind::Curve, ellipse.kind);
    EXPECT_TRUE(ellipse.closed);
    EXPECT_NEAR(20.0, ellipse.width, 0.5) << "40 by 20 turned a quarter is 20 by 40";
    EXPECT_NEAR(40.0, ellipse.height, 0.5);

    const TraceItem arc = TraceItem::arc(BLPoint(10.0, 0.0), BLPoint(0.0, 10.0), BLPoint(-10.0, 0.0)).rotatedAbout(origin, kHalfPi);
    EXPECT_EQ(TraceItem::Kind::Arc, arc.kind);
    EXPECT_NEAR(0.0, arc.points[0].x, 1e-9);
    EXPECT_NEAR(10.0, arc.points[0].y, 1e-9);

    const TraceItem same = TraceItem::rect(1.0, 2.0, 3.0, 4.0);
    EXPECT_EQ(same, same.rotatedAbout(origin, 0.0));
    EXPECT_EQ(same, same.rotatedAbout(origin, std::nan("")));
}

TEST(TraceDocument, severalShapesRotateInOneUndoStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(TraceItem::line(10.0, 0.0, 20.0, 0.0));
    document.addTraceItem(TraceItem::line(0.0, 10.0, 0.0, 20.0));
    document.rotateTraceItems({1, 0}, BLPoint(0.0, 0.0), 3.14159265358979323846 / 2.0);
    EXPECT_NEAR(10.0, document.trace().items()[0].y, 1e-9);
    EXPECT_NEAR(-10.0, document.trace().items()[1].x, 1e-9);
    document.undoStack().undo();
    EXPECT_NEAR(10.0, document.trace().items()[0].x, 1e-9);
    EXPECT_NEAR(0.0, document.trace().items()[1].x, 1e-9);
    const std::string steps = document.undoStack().undoDescription();
    document.rotateTraceItems({0}, BLPoint(0.0, 0.0), 0.0);
    document.rotateTraceItems({}, BLPoint(0.0, 0.0), 1.0);
    EXPECT_EQ(steps, document.undoStack().undoDescription()) << "no angle or no shapes is not a step";
    EXPECT_THROW(document.rotateTraceItems({9}, BLPoint(0.0, 0.0), 1.0), std::runtime_error);
    EXPECT_THROW(document.rotateTraceItems({0}, BLPoint(0.0, 0.0), std::nan("")), std::runtime_error);
    document.setTraceLocked(true);
    EXPECT_THROW(document.rotateTraceItems({0}, BLPoint(0.0, 0.0), 1.0), std::runtime_error);
}

TEST_F(TraceSelectToolTest, positionAndRotateOptionsMoveAndTurnTheSelection) {
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(6u, options.size());
    EXPECT_EQ("traceSelectX", options[3].id);
    EXPECT_EQ("traceSelectRotate", options[5].id);
    EXPECT_FALSE(options[3].enabled()) << "nothing is selected";
    drag(150.0, 100.0, 150.0, 100.0);
    ASSERT_EQ((std::vector<std::size_t>{0}), tool().selection());
    ASSERT_TRUE(options[3].setText("150pt"));
    EXPECT_DOUBLE_EQ(150.0, trace().items()[0].x);
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].y);
    ASSERT_TRUE(options[4].setText("120pt"));
    EXPECT_DOUBLE_EQ(120.0, trace().items()[0].y);
    EXPECT_FALSE(options[3].setText("nonsense"));

    EXPECT_EQ("0", options[5].text());
    EXPECT_FALSE(options[5].setText("sideways"));
    ASSERT_TRUE(options[5].setText("90"));
    EXPECT_EQ(curvy::TraceItem::Kind::PolyLine, trace().items()[0].kind);
    EXPECT_EQ("0", options[5].text()) << "the field is a relative turn and shows 0 again";
    window().document().undoStack().undo();
    EXPECT_EQ(curvy::TraceItem::Kind::Rect, trace().items()[0].kind);
    window().document().undoStack().undo();
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].y);
}

TEST(TraceTransform, appliesScaleThenRotationThenMoveAndTheIdentityLeavesAShapeAlone) {
    const TraceItem rect = TraceItem::rect(10.0, 10.0, 20.0, 20.0);
    curvy::TraceTransform none;
    EXPECT_TRUE(none.identity());
    EXPECT_EQ(rect, none.apply(rect)) << "a rect stays a rect";
    curvy::TraceTransform scale;
    scale.scalePivot = BLPoint(0.0, 0.0);
    scale.sx = 2.0;
    scale.sy = 3.0;
    scale.move = BLPoint(5.0, 0.0);
    EXPECT_FALSE(scale.identity());
    const TraceItem big = scale.apply(rect);
    EXPECT_EQ(TraceItem::Kind::Rect, big.kind);
    EXPECT_DOUBLE_EQ(25.0, big.x);
    EXPECT_DOUBLE_EQ(30.0, big.y);
    EXPECT_DOUBLE_EQ(20.0, big.width);
    EXPECT_DOUBLE_EQ(30.0, big.height);
    curvy::TraceTransform bad;
    bad.sx = 0.0;
    EXPECT_FALSE(bad.valid());
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 612.0f, 792.0f);
    document.addTraceItem(rect);
    EXPECT_THROW(document.transformTraceItems({0}, bad), std::runtime_error);
    EXPECT_THROW(document.transformTraceItems({3}, scale), std::runtime_error);
    document.transformTraceItems({0}, scale);
    EXPECT_DOUBLE_EQ(25.0, document.trace().items()[0].x);
    document.undoStack().undo();
    EXPECT_EQ(rect, document.trace().items()[0]) << "one undo step for the whole transform";
}

TEST_F(TraceSelectToolTest, draggingACornerHandleScalesTheSelectionInProportionAboutTheOppositeCorner) {
    drag(150.0, 100.0, 150.0, 100.0);
    ASSERT_EQ((std::vector<std::size_t>{0}), tool().selection());
    const curvy::TraceSelectTool::Handle corner = tool().handleAt(BLPoint(200.0, 180.0));
    ASSERT_TRUE(corner.valid);
    EXPECT_EQ(1, corner.hx);
    EXPECT_EQ(1, corner.hy);
    EXPECT_FALSE(tool().handleAt(BLPoint(150.0, 140.0)).valid) << "the middle of the box is not a handle";
    window().pressed(pen_, at(200.0, 180.0), newui::mbmLeftButton, 0);
    ASSERT_TRUE(tool().busy());
    canvas().onMouseMove(canvas(), at(300.0, 260.0), newui::mbmLeftButton, 0);
    EXPECT_EQ(100.0, trace().items()[0].width) << "only a preview until the button is let go";
    canvas().onMouseUp(canvas(), at(300.0, 260.0), newui::mbmLeftButton, 0);
    EXPECT_FALSE(tool().busy());
    EXPECT_NEAR(100.0, trace().items()[0].x, 1e-6);
    EXPECT_NEAR(100.0, trace().items()[0].y, 1e-6);
    EXPECT_NEAR(200.0, trace().items()[0].width, 0.5);
    EXPECT_NEAR(160.0, trace().items()[0].height, 0.5);
    window().document().undoStack().undo();
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].width);
}

TEST_F(TraceSelectToolTest, anEdgeHandleScalesOneSideWhenTheLockIsOffAndEscapeDropsTheDrag) {
    tool().options()[2].set(0.0);
    drag(150.0, 100.0, 150.0, 100.0);
    ASSERT_EQ((std::vector<std::size_t>{0}), tool().selection());
    drag(200.0, 140.0, 300.0, 140.0);
    EXPECT_NEAR(200.0, trace().items()[0].width, 0.5);
    EXPECT_DOUBLE_EQ(80.0, trace().items()[0].height) << "the other side is untouched";
    window().document().undoStack().undo();

    window().pressed(pen_, at(200.0, 140.0), newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), at(260.0, 140.0), newui::mbmLeftButton, 0);
    ASSERT_TRUE(tool().busy());
    key(newui::vkEscape);
    EXPECT_FALSE(tool().busy());
    canvas().onMouseUp(canvas(), at(260.0, 140.0), newui::mbmLeftButton, 0);
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].width) << "Escape drops it";
}

TEST_F(TraceSelectToolTest, theRotateKnobTurnsTheSelectionAboutTheCentreOfItsBox) {
    drag(150.0, 100.0, 150.0, 100.0);
    ASSERT_EQ((std::vector<std::size_t>{0}), tool().selection());
    const double knobY = 100.0 - curvy::boxhandles::kRotateOffset / double(canvas().zoom());
    ASSERT_TRUE(tool().handleAt(BLPoint(150.0, knobY)).rotate);
    // The box centre is (150, 140); the knob is straight above it, so a drag to the right of the centre is a quarter turn clockwise.
    drag(150.0, knobY, 250.0, 140.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_EQ(TraceItem::Kind::PolyLine, trace().items()[0].kind);
    EXPECT_NEAR(80.0, trace().items()[0].width, 0.05) << "100 by 80 turned 90 degrees is 80 by 100";
    EXPECT_NEAR(100.0, trace().items()[0].height, 0.05);
    EXPECT_NEAR(110.0, trace().items()[0].x, 0.05);
    window().document().undoStack().undo();
    EXPECT_EQ(TraceItem::Kind::Rect, trace().items()[0].kind);
}

TEST_F(TraceSelectToolTest, scrubbingTheCardLabelsPreviewsAndEndsAsOneUndoStep) {
    drag(150.0, 100.0, 150.0, 100.0);
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(6u, options.size());
    for (const std::size_t row : {0u, 1u, 3u, 4u, 5u}) {
        EXPECT_GT(options[row].scrubUnit, 0.0) << options[row].id;
    }
    EXPECT_EQ(0.0, options[2].scrubUnit) << "the lock is not a number";

    double value = 0.0;
    ASSERT_TRUE(options[3].scrubBegin(value));
    EXPECT_DOUBLE_EQ(100.0, value) << "X in the document's unit (points)";
    EXPECT_TRUE(tool().busy());
    options[3].scrubChange(130.0);
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].x) << "a preview only";
    options[3].scrubEnd(true);
    EXPECT_DOUBLE_EQ(130.0, trace().items()[0].x);
    EXPECT_FALSE(tool().busy());
    window().document().undoStack().undo();
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].x);

    ASSERT_TRUE(options[5].scrubBegin(value));
    options[5].scrubChange(90.0);
    EXPECT_EQ("90", options[5].text()) << "the field follows the scrub";
    options[5].scrubEnd(true);
    EXPECT_EQ(TraceItem::Kind::PolyLine, trace().items()[0].kind);
    window().document().undoStack().undo();

    ASSERT_TRUE(options[0].scrubBegin(value));
    EXPECT_DOUBLE_EQ(100.0, value);
    options[0].scrubChange(150.0);
    options[0].scrubEnd(false);
    EXPECT_DOUBLE_EQ(100.0, trace().items()[0].width) << "no change, no step";
}

TEST_F(TraceSelectToolTest, shiftAddsAndRemoves) {
    drag(150.0, 100.0, 150.0, 100.0);
    drag(350.0, 300.0, 350.0, 300.0, newui::kmShift);
    EXPECT_EQ((std::vector<std::size_t>{0, 1}), tool().selection());
    drag(150.0, 100.0, 150.0, 100.0, newui::kmShift);
    EXPECT_EQ((std::vector<std::size_t>{1}), tool().selection());
}

TEST_F(TraceSelectToolTest, draggingAnOutlineMovesTheSelectionInOneUndoStep) {
    drag(150.0, 100.0, 170.0, 130.0);
    ASSERT_EQ(2u, trace().items().size());
    EXPECT_NEAR(120.0, trace().items()[0].x, 0.6);
    EXPECT_NEAR(130.0, trace().items()[0].y, 0.6);
    EXPECT_EQ(300.0, trace().items()[1].x) << "the other shape stays";
    EXPECT_EQ((std::vector<std::size_t>{0}), tool().selection()) << "it is still selected";
    window().document().undoStack().undo();
    EXPECT_EQ(100.0, trace().items()[0].x);
}

TEST_F(TraceSelectToolTest, aSmallJitterIsAClickNotAMove) {
    drag(150.0, 100.0, 151.0, 100.5);
    EXPECT_EQ(100.0, trace().items()[0].x);
    EXPECT_EQ(2u, window().document().trace().items().size());
}

TEST_F(TraceSelectToolTest, aMarqueeTakesTheShapesItFullyContains) {
    drag(90.0, 90.0, 210.0, 190.0);
    EXPECT_EQ((std::vector<std::size_t>{0}), tool().selection());
    drag(250.0, 250.0, 350.0, 330.0);
    EXPECT_TRUE(tool().selection().empty()) << "touching a shape is not containing it, and a new marquee replaces the selection";
    drag(50.0, 50.0, 350.0, 330.0);
    EXPECT_EQ((std::vector<std::size_t>{0}), tool().selection()) << "the second shape sticks out of this box";
    drag(50.0, 50.0, 450.0, 400.0);
    EXPECT_EQ((std::vector<std::size_t>{0, 1}), tool().selection());
}

TEST_F(TraceSelectToolTest, deleteRemovesTheSelectionAndEscapeClearsIt) {
    drag(90.0, 90.0, 450.0, 400.0);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_TRUE(tool().selection().empty());
    EXPECT_FALSE(key(newui::vkEscape)) << "nothing left for Escape to do";

    EXPECT_FALSE(key(newui::vkDelete)) << "nothing selected";
    drag(350.0, 300.0, 350.0, 300.0);
    EXPECT_TRUE(key(newui::vkDelete));
    ASSERT_EQ(1u, trace().items().size());
    EXPECT_EQ(100.0, trace().items()[0].x);
    window().document().undoStack().undo();
    EXPECT_EQ(2u, trace().items().size());
}

TEST_F(TraceSelectToolTest, aMoveSnapsTheShapeOntoItsNeighbourAndCtrlTurnsItOff) {
    // Pressed at x = 120, not at the middle of the edge: once the shape is selected that spot is a scale handle.
    drag(120.0, 100.0, 317.0, 203.0 + 100.0);
    EXPECT_NEAR(300.0, trace().items()[0].x, 1e-6) << "the corner of the moved rectangle landed on the corner of the other";
    EXPECT_NEAR(300.0, trace().items()[0].y, 1e-6);

    window().document().undoStack().undo();
    drag(120.0, 100.0, 317.0, 303.0, newui::kmCtrl);
    EXPECT_NEAR(297.0, trace().items()[0].x, 0.6);
    EXPECT_NEAR(303.0, trace().items()[0].y, 0.6);
}

TEST_F(TraceSelectToolTest, aMoveLinesUpWithAnotherShapeWhenNothingCloserSnaps) {
    drag(120.0, 100.0, 180.0, 218.0);
    EXPECT_NEAR(160.0, trace().items()[0].x, 0.6) << "nothing to line up with in x";
    EXPECT_NEAR(220.0, trace().items()[0].y, 1e-6) << "the bottom edge (298) lined up in y with the top of the other rectangle (300)";

    window().document().undoStack().undo();
    drag(120.0, 100.0, 180.0, 218.0, newui::kmCtrl);
    EXPECT_NEAR(218.0, trace().items()[0].y, 0.6) << "Ctrl turns it off";
}

TEST_F(TraceSelectToolTest, aLockedLayerRefusesTheMoveAndTheDelete) {
    drag(150.0, 100.0, 150.0, 100.0);
    window().document().setTraceLocked(true);
    drag(150.0, 100.0, 190.0, 140.0);
    EXPECT_EQ(100.0, trace().items()[0].x);
    EXPECT_FALSE(key(newui::vkDelete));
    EXPECT_EQ(2u, trace().items().size());
}

TEST_F(TraceSelectToolTest, theGraphIsNeverTouched) {
    const std::size_t nodes = window().document().network().nodeCount();
    drag(150.0, 100.0, 170.0, 130.0);
    key(newui::vkDelete);
    EXPECT_EQ(nodes, window().document().network().nodeCount());
}
