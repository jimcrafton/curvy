#include "curvy/document/cameranode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/panels/sideviewpanel.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using curvy::TransformMode;
    using Grab = curvy::SideView::Grab;

    const newui::Color red(1.0f, 0.0f, 0.0f, 1.0f);
    constexpr std::uint32_t redPixel = 0xFFFF0000u;

    // EX-26. A 200 x 100 artboard with a layer behind it (depth 400, with a group in it) and one in front (depth -200), and a camera.
    class SideViewTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Depths", 200.0f, 100.0f);
            canvas().setZoom(1.0f);
            canvas().setPan(150.0f, 150.0f);
            far_ = document().addLayer("Far");
            group_ = document().addGroup(far_, "Bird");
            near_ = document().addLayer("Near");
            circle_ = document().addCircle(near_, 100.0f, 20.0f, 10.0f, red);
            document().setGraphParam(far_, "depth", 400.0f);
            document().setGraphParam(near_, "depth", -200.0f);
        }

        // A camera, with the panel open and laid out.
        void open() {
            window().runCommand("camera.add");
            camera_ = document().activeCamera();
            selection().clear();
            window().showDockPanel(&panel());
            panel().view().setBounds(newui::Rect(0.0f, 0.0f, 300.0f, 210.0f));
        }

        template <typename T>
        T& component() {
            for (newui::Component* each : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<T*>(each)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no such controller");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        newui::UndoStack& undo() { return document().undoStack(); }
        curvy::SideViewPanel& panel() { return window().sideViewPanel(); }
        curvy::SideView& side() { return panel().view(); }
        bool panelOffered() { return window().panelLayout().shown("sideView"); }
        double depth(const NodeRef& node) { return double(document().networkOf(node.scope).paramValue(node.id, "depth")); }

        // On a plane's line, away from the camera and the wedge's edges.
        newui::Point onPlane(double total) { return newui::Point(float(side().xOf(total)), side().getClientBounds().bottom() - 14.0f); }
        void press(const newui::Point& p) { side().onMouseDown(side(), p, newui::mbmLeftButton, 0); }
        void moveTo(const newui::Point& p, std::uint32_t keys = newui::kmCtrl) { side().onMouseMove(side(), p, newui::mbmLeftButton, keys); }
        void release(const newui::Point& p) { side().onMouseUp(side(), p, 0, 0); }
        void drag(const newui::Point& from, const newui::Point& to, std::uint32_t keys = newui::kmCtrl) {
            press(from);
            moveTo(newui::Point((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f), keys);
            moveTo(to, keys);
            release(to);
        }

        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void canvasDrag(const newui::Point& from, const newui::Point& to) {
            window().pressed(pen_, from, newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), newui::Point((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f), newui::mbmLeftButton, newui::kmCtrl);
            canvas().onMouseMove(canvas(), to, newui::mbmLeftButton, newui::kmCtrl);
            canvas().onMouseUp(canvas(), to, newui::mbmLeftButton, newui::kmCtrl);
        }
        std::uint32_t canvasPixel(double x, double y) {
            const newui::Rect client = canvas().getClientBounds();
            BLImage image(int(client.width()), int(client.height()), BL_FORMAT_PRGB32);
            BLContext ctx(image);
            canvas().paint(ctx);
            ctx.end();
            BLImageData data;
            image.get_data(&data);
            const newui::Point p = at(x, y);
            return *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + data.stride * int(p.y) + int(p.x) * 4);
        }

        newui::PenState pen_;
        NodeRef far_, group_, near_, circle_, camera_;
    };

}

TEST_F(SideViewTest, thePanelIsThereWhileTheDocumentHasACamera) {
    EXPECT_FALSE(panelOffered());
    window().runCommand("camera.add");
    EXPECT_TRUE(panelOffered());
    undo().undo();
    EXPECT_FALSE(panelOffered());
    undo().redo();
    EXPECT_TRUE(panelOffered());
    window().documents().setUnsavedChangesHandler([](newui::Document&) { return newui::UnsavedChangesChoice::Discard; });
    window().newDocument("Another", 100.0f, 100.0f);
    EXPECT_FALSE(panelOffered());
}

TEST_F(SideViewTest, theListHasTheCameraAndEveryLayerAndGroupTopFirst) {
    open();
    EXPECT_EQ(panel().listed(), (std::vector<NodeRef>{near_, far_, group_}));
    EXPECT_EQ(panel().value(camera_, "distance"), "1000");
    EXPECT_EQ(panel().value(camera_, "focal"), "1000");
    EXPECT_EQ(panel().value(near_, "depth"), "-200");
    EXPECT_EQ(panel().value(far_, "depth"), "400");
    EXPECT_EQ(panel().value(group_, "depth"), "0") << "its own depth, not its layer's";
    const NodeRef added = document().addLayer("Top");
    EXPECT_EQ(panel().listed().front(), added);
    undo().undo();
    EXPECT_EQ(panel().listed().front(), near_);
}

TEST_F(SideViewTest, aTypedNumberIsOneUndoStep) {
    open();
    const std::size_t steps = undo().depth();
    ASSERT_TRUE(panel().setValue(near_, "depth", "-350"));
    EXPECT_NEAR(depth(near_), -350.0, 1e-3);
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();
    EXPECT_EQ(panel().value(near_, "depth"), "-200");
    panel().setValue(camera_, "distance", "0");
    EXPECT_DOUBLE_EQ(document().camera(camera_).distance, 1.0) << "a camera stays in front of its artboard";
    panel().setValue(camera_, "focal", "500");
    EXPECT_DOUBLE_EQ(document().camera(camera_).focal, 500.0);
    const std::size_t before = undo().depth();
    panel().setValue(near_, "depth", "-200");
    EXPECT_EQ(undo().depth(), before) << "nothing changed";
}

TEST_F(SideViewTest, aLayerTheCameraDoesNotSeeIsStruckOut) {
    open();
    EXPECT_FALSE(panel().caption(near_, "depth")->style().font().strikeThrough());
    panel().setValue(near_, "depth", "-1200");
    EXPECT_TRUE(panel().caption(near_, "depth")->style().font().strikeThrough());
    EXPECT_FALSE(panel().caption(far_, "depth")->style().font().strikeThrough());
}

TEST_F(SideViewTest, hazeShowsItsStartAndColoursThePlanesWithTheirDistance) {
    open();
    const auto planeOf = [&](const NodeRef& node) {
        for (const curvy::DepthPlane& plane : curvy::depthPlanes(document())) {
            if (plane.node == node) {
                return plane;
            }
        }
        throw std::runtime_error("no such plane");
    };
    const auto painted = [&] {
        BLImage image(300, 210, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        side().paint(ctx);
        ctx.end();
        return image;
    };
    const auto pixel = [](const BLImage& image, double x, int y) {
        BLImageData data;
        image.get_data(&data);
        return *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + data.stride * y + int(x) * 4);
    };
    EXPECT_EQ(side().toneOf(planeOf(far_)), planeOf(far_).colour);
    curvy::CameraHaze haze;
    haze.on = true;
    haze.colour = newui::Color(1.0f, 1.0f, 1.0f, 1.0f);
    haze.density = 0.005;
    haze.start = 1200.0;
    const BLImage before = painted();
    document().setCameraHaze(camera_, haze);
    EXPECT_EQ(side().toneOf(planeOf(near_)), planeOf(near_).colour) << "800 points away, before the haze";
    EXPECT_NE(side().toneOf(planeOf(far_)), planeOf(far_).colour) << "1400";
    EXPECT_GT(side().toneOf(planeOf(far_)) & 0xFF00u, planeOf(far_).colour & 0xFF00u) << "lighter";
    const BLImage after = painted();
    const double start = side().xOf(200.0);
    EXPECT_NE(pixel(after, start, 40), pixel(before, start, 40)) << "where it starts";
    EXPECT_EQ(pixel(after, start - 20.0, 40), pixel(before, start - 20.0, 40));
    haze.start = 3000.0;
    document().setCameraHaze(camera_, haze);
    EXPECT_LT(side().xOf(2000.0), 300.0) << "a start behind every plane is in view";
}

TEST_F(SideViewTest, theFocusLineIsDraggedAndSnapsToThePlanes) {
    open();
    EXPECT_EQ(panel().value(camera_, "focus"), "1000");
    EXPECT_FALSE(side().sharpDepths()) << "everything is sharp";
    const auto handle = [&](double depth) { return newui::Point(float(side().xOf(depth)), side().getClientBounds().bottom() - 5.0f); };
    EXPECT_NE(side().grabAt(handle(0.0)), Grab::Focus);
    document().setGraphParam(camera_, "aperture", 100.0f);
    ASSERT_TRUE(side().sharpDepths());
    EXPECT_LT((*side().sharpDepths())[0], 0.0);
    EXPECT_GT((*side().sharpDepths())[1], 0.0);
    EXPECT_LT((*side().sharpDepths())[1], 400.0);
    ASSERT_EQ(side().grabAt(handle(0.0)), Grab::Focus);

    const std::size_t depth = undo().depth();
    drag(handle(0.0), newui::Point(handle(400.0).x + 3.0f, handle(0.0).y), 0);
    EXPECT_NEAR(document().camera(camera_).focus.distance, 1400.0, 1e-3) << "onto the far layer";
    EXPECT_EQ(undo().depth(), depth + 1);
    EXPECT_EQ(panel().value(camera_, "focus"), "1400");
    undo().undo();
    EXPECT_NEAR(document().camera(camera_).focus.distance, 1000.0, 1e-3);
    drag(handle(0.0), handle(200.0));
    const double free = document().camera(camera_).focus.distance;
    EXPECT_NEAR(free, 1200.0, 10.0);
    EXPECT_EQ(side().grabAt(onPlane(free - 1000.0)), Grab::Focus) << "the line is taken where no plane is";
    EXPECT_TRUE(panel().setValue(camera_, "focus", "900"));
    EXPECT_NEAR(document().camera(camera_).focus.distance, 900.0, 1e-3);

    BLImage image(300, 210, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    side().paint(ctx);
    ctx.end();
}

TEST_F(SideViewTest, aPressOnAPlaneSelectsItsLayer) {
    open();
    const std::size_t steps = undo().depth();
    press(onPlane(-200.0));
    release(onPlane(-200.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{near_});
    press(onPlane(400.0));
    release(onPlane(400.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{far_}) << "the layer, over the group at the same depth";
    selection().set(group_);
    press(onPlane(400.0));
    release(onPlane(400.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{group_}) << "the one picked keeps it";
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(SideViewTest, aDragOfAPlaneChangesItsDepthInOneUndoStep) {
    open();
    const std::size_t steps = undo().depth();
    const newui::Point to = onPlane(-500.0);
    drag(onPlane(-200.0), to);
    EXPECT_NEAR(depth(near_), -500.0, 10.0);
    EXPECT_DOUBLE_EQ(depth(near_), std::round(depth(near_)));
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Layer Depth");
    undo().undo();
    EXPECT_NEAR(depth(near_), -200.0, 1e-6);
    drag(onPlane(-200.0), onPlane(-500.0), newui::kmCtrl | newui::kmShift);
    EXPECT_NEAR(std::remainder(depth(near_), 10.0), 0.0, 1e-3);
}

TEST_F(SideViewTest, aPlaneNearTheArtboardSnapsToItUnlessCtrlIsHeld) {
    open();
    const newui::Point artboard = onPlane(0.0);
    const newui::Point beside(artboard.x - 3.0f, artboard.y);
    drag(onPlane(-200.0), beside, 0);
    EXPECT_DOUBLE_EQ(depth(near_), 0.0);
    undo().undo();
    drag(onPlane(-200.0), beside, newui::kmCtrl);
    EXPECT_LT(depth(near_), -1.0);

    selection().set(group_);
    drag(onPlane(400.0), newui::Point(onPlane(0.0).x + 3.0f, artboard.y), 0);
    EXPECT_NEAR(depth(group_), -400.0, 1e-3) << "what lands on the artboard is the group with its layer's depth";
    EXPECT_NEAR(depth(far_), 400.0, 1e-3);
}

TEST_F(SideViewTest, dragsOfTheCameraAndTheFieldOfViewChangeTheLens) {
    open();
    const std::size_t steps = undo().depth();
    const BLPoint eye = side().cameraPoint();
    const newui::Point from(float(eye.x) - 8.0f, float(eye.y));
    ASSERT_EQ(side().grabAt(from), Grab::Camera);
    drag(from, newui::Point(float(side().xOf(-700.0)) - 8.0f, from.y));
    EXPECT_NEAR(document().camera(camera_).distance, 700.0, 10.0);
    EXPECT_DOUBLE_EQ(document().camera(camera_).focal, 1000.0);
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();

    const BLPoint edge = side().edgeAt(200.0);
    const newui::Point grip(float(edge.x), float(edge.y));
    ASSERT_EQ(side().grabAt(grip), Grab::Focal);
    const float middle = float(side().cameraPoint().y);
    drag(grip, newui::Point(grip.x, middle - (middle - grip.y) * 0.5f));
    EXPECT_NEAR(document().camera(camera_).focal, 2000.0, 25.0) << "half as wide a view";
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Focal Length");
}

TEST_F(SideViewTest, aDragKeysAnAnimatedDepth) {
    open();
    window().timeline().setFrame(0);
    document().setGraphKey(near_, "depth", -200.0f);
    EXPECT_EQ(panel().keyDiamond(near_, "depth")->state(), curvy::KeyState::OnKey);
    window().timeline().setFrame(12);
    EXPECT_EQ(panel().keyDiamond(near_, "depth")->state(), curvy::KeyState::Between);
    drag(onPlane(-200.0), onPlane(-400.0));
    EXPECT_EQ(document().node(near_).keyframes("depth").size(), 2u);
    const double there = depth(near_);
    EXPECT_NEAR(there, -400.0, 10.0);
    window().timeline().setFrame(6);
    EXPECT_NEAR(std::stod(panel().value(near_, "depth")), (there - 200.0) * 0.5, 0.01) << "the list follows the time";
    window().timeline().setFrame(0);
    EXPECT_NEAR(depth(near_), -200.0, 1e-3);
}

TEST_F(SideViewTest, whatCannotChangeSaysSo) {
    open();
    std::vector<std::string> said;
    panel().onMessage += [&said](curvy::SideViewPanel&, const std::string& message) {
        said.push_back(message);
        return newui::SyncReturn(newui::SyncReturn::Ignored);
    };
    const std::size_t steps = undo().depth();
    document().setObjectLocked(near_, true);
    drag(onPlane(-200.0), onPlane(-500.0));
    EXPECT_NEAR(depth(near_), -200.0, 1e-6);
    panel().setValue(near_, "depth", "-10");
    EXPECT_NEAR(depth(near_), -200.0, 1e-6);
    ASSERT_EQ(document().setGraphExpression(far_, "depth", "300 + 100"), "");
    drag(onPlane(400.0), onPlane(100.0));
    EXPECT_NEAR(depth(far_), 400.0, 1e-3);
    ASSERT_EQ(said.size(), 3u) << "once for each try";
    EXPECT_NE(said[0].find("is locked"), std::string::npos) << said[0];
    EXPECT_NE(said[1].find("is locked"), std::string::npos) << said[1];
    EXPECT_NE(said[2].find("expression"), std::string::npos) << said[2];
    EXPECT_EQ(undo().depth(), steps + 2) << "the lock and the expression";
}

TEST_F(SideViewTest, parallaxDrawsTheLayersWhereTheCameraSeesThem) {
    open();
    // At depth -200 the circle, 30 above the camera's centre, is seen 1000 / 800 as far from it.
    EXPECT_EQ(canvasPixel(100.0, 28.0), redPixel);
    EXPECT_NE(canvasPixel(100.0, 1.5), redPixel);
    window().runCommand("camera.parallax");
    ASSERT_TRUE(canvas().isParallax());
    EXPECT_TRUE(panel().parallaxButton().isChecked());
    EXPECT_EQ(canvasPixel(100.0, 1.5), redPixel);
    EXPECT_NE(canvasPixel(100.0, 28.0), redPixel);
    const jitnodes::GeometryHandle shown = canvas().shownArtwork();
    EXPECT_NE(shown, document().artwork());
    EXPECT_EQ(shown, canvas().shownArtwork()) << "the same picture is the same geometry, so it is not drawn again";
    document().setCameraLens(camera_, 400.0, 400.0);
    EXPECT_NE(shown, canvas().shownArtwork());
    window().runCommand("camera.parallax");
    EXPECT_FALSE(canvas().isParallax());
    EXPECT_FALSE(panel().parallaxButton().isChecked());
    EXPECT_EQ(canvasPixel(100.0, 28.0), redPixel);
}

TEST_F(SideViewTest, theButtonTurnsTheParallaxOnAndOff) {
    open();
    panel().parallaxButton().onClick(panel().parallaxButton());
    EXPECT_TRUE(canvas().isParallax());
    panel().parallaxButton().onClick(panel().parallaxButton());
    EXPECT_FALSE(canvas().isParallax());
}

TEST_F(SideViewTest, withTheParallaxArtworkIsNotPickedOrEdited) {
    open();
    selection().setTransformMode(TransformMode::Object);
    window().runCommand("camera.parallax");
    const std::size_t steps = undo().depth();
    EXPECT_FALSE(canvas().shapeAt(at(100.0, 20.0)).has_value());
    canvasDrag(at(100.0, 20.0), at(140.0, 40.0));
    canvasDrag(at(30.0, 60.0), at(170.0, 5.0));
    EXPECT_TRUE(selection().empty());
    selection().set(near_);
    EXPECT_FALSE(window().commands().enabled("edit.delete"));
    canvas().filterKey(0, newui::vkDelete);
    canvas().filterKey(0, newui::vkRightArrow);
    EXPECT_FALSE(component<curvy::CanvasInputController>().selectTool().handleBox().has_value());
    window().runCommand("tool.rect");
    canvasDrag(at(20.0, 20.0), at(60.0, 60.0));
    EXPECT_EQ(undo().depth(), steps);
    curvy::RingsController& rings = component<curvy::RingsController>();
    component<curvy::CanvasInputController>().mouseMoved(at(100.0, 20.0), 0, 0);
    rings.openRing(false);
    ASSERT_TRUE(rings.menu().isOpen());
    EXPECT_EQ(rings.menu().ring().id, "ring.document");
    rings.menu().handleEscape();
}

TEST_F(SideViewTest, withTheParallaxTheCameraIsStillDragged) {
    open();
    selection().setTransformMode(TransformMode::Object);
    window().runCommand("camera.parallax");
    const std::size_t steps = undo().depth();
    canvasDrag(at(60.0, 100.0), at(90.0, 100.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{camera_});
    EXPECT_NEAR(document().camera(camera_).centre.x, 130.0, 0.1);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_TRUE(window().commands().enabled("edit.delete")) << "the camera can be deleted";
    canvas().filterKey(0, newui::vkRightArrow);
    EXPECT_GT(document().camera(camera_).centre.x, 130.5);
}

TEST_F(SideViewTest, theParallaxEndsWithTheLastCameraOrTheDocument) {
    window().runCommand("camera.parallax");
    EXPECT_FALSE(canvas().parallaxAsked()) << "no camera";
    open();
    window().runCommand("camera.parallax");
    window().runCommand("camera.view");
    EXPECT_TRUE(canvas().isCameraView());
    EXPECT_FALSE(canvas().isParallax()) << "Camera view goes first";
    window().runCommand("camera.view");
    EXPECT_TRUE(canvas().isParallax());
    window().runCommand("camera.delete");
    EXPECT_FALSE(canvas().parallaxAsked());
    EXPECT_FALSE(panel().parallaxButton().isChecked());
    undo().undo();
    EXPECT_FALSE(canvas().parallaxAsked());
    window().runCommand("camera.parallax");
    canvas().setDocument(&document());
    EXPECT_FALSE(canvas().parallaxAsked());
}
