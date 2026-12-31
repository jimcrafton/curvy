#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/timelinerows.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/panels/previewpanel.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using curvy::TransformMode;

    // EX-25. A 200 x 100 artboard at the origin with a circle (radius 20) in its middle, seen at zoom 1 with room around it.
    class CameraToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Cameras", 200.0f, 100.0f);
            frame_.rootView().updateLayout();
            canvas().setZoom(1.0f);
            canvas().setPan(150.0f, 150.0f);
            layer_ = document().addLayer();
            circle_ = document().addCircle(layer_, 100.0f, 50.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            selection().setTransformMode(TransformMode::Object);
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
        curvy::SelectTool& tool() { return component<curvy::CanvasInputController>().selectTool(); }
        newui::Button& timelineButton() { return window().timeline().view().cameraButton(); }

        NodeRef addCamera() {
            window().runCommand("camera.add");
            return document().activeCamera();
        }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        // Presses with no key; `keys` are held for the drag itself.
        void drag(const newui::Point& from, const newui::Point& to, std::uint32_t keys = newui::kmCtrl) {
            press(from);
            moveTo(newui::Point((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f), keys);
            moveTo(to, keys);
            release(to, keys);
        }
        void press(const newui::Point& p) { window().pressed(pen_, p, newui::mbmLeftButton, 0); }
        void moveTo(const newui::Point& p, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), p, newui::mbmLeftButton, keys); }
        void release(const newui::Point& p, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), p, newui::mbmLeftButton, keys); }
        void click(const newui::Point& p) {
            press(p);
            release(p);
        }
        void rest(const newui::Point& p) { component<curvy::CanvasInputController>().mouseMoved(p, 0, 0); }
        void expectFraming(const NodeRef& ref, double x, double y, double zoom, double rotation) {
            const curvy::Camera camera = document().camera(ref);
            EXPECT_NEAR(camera.centre.x, x, 0.05);
            EXPECT_NEAR(camera.centre.y, y, 0.05);
            EXPECT_NEAR(camera.zoom, zoom, 0.005);
            EXPECT_NEAR(camera.rotation, rotation, 0.05);
        }
        BLImage paintCanvas() {
            const newui::Rect client = canvas().getClientBounds();
            BLImage image(int(client.width()), int(client.height()), BL_FORMAT_PRGB32);
            BLContext ctx(image);
            canvas().paint(ctx);
            ctx.end();
            return image;
        }
        static std::uint32_t pixel(const BLImage& image, int x, int y) {
            BLImageData data;
            image.get_data(&data);
            return *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + data.stride * y + x * 4);
        }

        newui::PenState pen_;
        NodeRef layer_, circle_;
    };

}

TEST_F(CameraToolTest, newCameraFramesTheActiveArtboardAndIsSelected) {
    EXPECT_FALSE(document().activeCamera().valid());
    EXPECT_FALSE(timelineButton().isVisible());
    EXPECT_TRUE(canvas().cameraFrames().empty());
    const std::size_t depth = undo().depth();
    const NodeRef camera = addCamera();
    ASSERT_TRUE(camera.valid());
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{camera});
    EXPECT_EQ(undo().depth(), depth + 1);
    EXPECT_TRUE(timelineButton().isVisible());

    const NodeRef second = document().addArtboard(BLRect(300.0, 0.0, 60.0, 40.0), "Second");
    document().setActiveArtboard(second);
    const NodeRef other = addCamera();
    EXPECT_NE(other, camera);
    EXPECT_EQ(document().camera(other).artboard.node, second.id);
    window().runCommand("camera.delete");
    EXPECT_EQ(document().cameras(), std::vector<NodeRef>{camera});
    EXPECT_TRUE(selection().empty());
}

TEST_F(CameraToolTest, aClickOnTheEdgeOrNameSelectsItAndInsideStillPicksArtwork) {
    const NodeRef camera = addCamera();
    document().setCameraFraming(camera, BLPoint(100.0, 50.0), 2.0, 0.0);   // 50,25 .. 150,75
    selection().clear();
    click(at(50.0, 40.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{camera});
    click(at(100.0, 50.0));
    EXPECT_FALSE(selection().empty());
    EXPECT_FALSE(selection().contains(camera));
    const newui::Point corner = at(50.0, 25.0);
    click(newui::Point(corner.x + 5.0f, corner.y - 8.0f));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{camera});
}

TEST_F(CameraToolTest, theNameIsLiftedOverTheArtboardsName) {
    addCamera();
    const std::vector<curvy::CameraFrame> frames = canvas().cameraFrames();
    ASSERT_EQ(frames.size(), 1u);
    EXPECT_DOUBLE_EQ(frames[0].lift, curvy::cameraframe::kNameHeight);
    const newui::Point corner = at(0.0, 0.0);
    EXPECT_TRUE(canvas().artboardNameAt(newui::Point(corner.x + 5.0f, corner.y - 8.0f)).has_value());
    EXPECT_FALSE(canvas().cameraAt(newui::Point(corner.x + 5.0f, corner.y - 8.0f)).has_value());
    EXPECT_TRUE(canvas().cameraAt(newui::Point(corner.x + 5.0f, corner.y - 24.0f)).has_value());
}

TEST_F(CameraToolTest, dragsPanZoomAndTurnEachAsOneStep) {
    const NodeRef camera = addCamera();
    std::size_t depth = undo().depth();
    drag(at(200.0, 60.0), at(230.0, 80.0));
    expectFraming(camera, 130.0, 70.0, 1.0, 0.0);
    EXPECT_EQ(undo().depth(), depth + 1);
    EXPECT_EQ(undo().undoDescription(), "Move Camera");
    undo().undo();
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);

    depth = undo().depth();
    drag(at(200.0, 100.0), at(150.0, 75.0));
    expectFraming(camera, 100.0, 50.0, 2.0, 0.0);
    EXPECT_EQ(undo().depth(), depth + 1);
    EXPECT_EQ(undo().undoDescription(), "Zoom Camera");
    undo().undo();

    const newui::Point top = at(100.0, 0.0);
    const newui::Point knob(top.x, top.y - 28.0f);
    drag(knob, at(178.0, 50.0));
    expectFraming(camera, 100.0, 50.0, 1.0, 90.0);
    EXPECT_EQ(undo().undoDescription(), "Turn Camera");
    undo().undo();
    drag(knob, at(178.0, 56.0), newui::kmShift);
    expectFraming(camera, 100.0, 50.0, 1.0, 90.0);
    undo().undo();

    press(at(200.0, 60.0));
    moveTo(at(230.0, 80.0), newui::kmCtrl);
    expectFraming(camera, 130.0, 70.0, 1.0, 0.0);
    EXPECT_TRUE(tool().busy());
    depth = undo().depth();
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);
    EXPECT_EQ(undo().depth(), depth);
    EXPECT_FALSE(tool().busy());
}

TEST_F(CameraToolTest, aPanSnapsToTheArtboard) {
    const NodeRef camera = addCamera();
    window().settings().snap.artwork = false;   // the circle's corners are in reach too
    document().setCameraFraming(camera, BLPoint(100.0, 50.0), 2.0, 0.0);
    drag(at(50.0, 40.0), at(2.0, 40.0), 0);  // the left edge comes within reach of the artboard's
    expectFraming(camera, 50.0, 50.0, 2.0, 0.0);
}

TEST_F(CameraToolTest, inLocalModeItIsSelectedButNotMoved) {
    const NodeRef camera = addCamera();
    selection().clear();
    selection().setTransformMode(TransformMode::Local);
    const std::size_t depth = undo().depth();
    drag(at(200.0, 60.0), at(230.0, 80.0));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{camera});
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);
    canvas().filterKey(0, newui::vkRightArrow);
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);
    EXPECT_EQ(undo().depth(), depth);
}

TEST_F(CameraToolTest, theArrowKeysMoveIt) {
    const NodeRef camera = addCamera();
    canvas().filterKey(0, newui::vkRightArrow);
    expectFraming(camera, 100.0 + window().settings().nudgeDistance, 50.0, 1.0, 0.0);
}

TEST_F(CameraToolTest, aDragOfAKeyedCameraSetsKeys) {
    const NodeRef camera = addCamera();
    window().timeline().setFrame(0);
    window().runCommand("timeline.key");
    for (const std::string& name : curvy::cameras::framingParams()) {
        EXPECT_TRUE(document().hasKeyAtTime(camera, name)) << name;
    }
    window().timeline().setFrame(10);
    drag(at(200.0, 60.0), at(240.0, 60.0));
    expectFraming(camera, 140.0, 50.0, 1.0, 0.0);
    EXPECT_TRUE(document().hasKeyAtTime(camera, "x"));
    window().timeline().setFrame(0);
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);
    window().timeline().setFrame(5);
    const double between = document().camera(camera).centre.x;
    EXPECT_GT(between, 101.0);
    EXPECT_LT(between, 139.0);
}

TEST_F(CameraToolTest, theScrubChipOffersItsFraming) {
    const NodeRef camera = addCamera();
    curvy::SelectScrub& scrub = tool().scrub();
    rest(at(200.0, 60.0));
    scrub.settle();
    ASSERT_TRUE(scrub.chipShown());
    EXPECT_EQ(scrub.sheet(), camera);
    std::string keys;
    for (const curvy::ScrubEntry& entry : scrub.entries()) {
        keys += entry.key;
    }
    EXPECT_EQ(keys, "ZRXY");
    ASSERT_TRUE(canvas().filterKey(0, newui::vkLetterX));
    rest(at(230.0, 60.0));
    component<curvy::CanvasInputController>().keyUp(newui::vkLetterX);
    expectFraming(camera, 130.0, 50.0, 1.0, 0.0);
    undo().undo();
    expectFraming(camera, 100.0, 50.0, 1.0, 0.0);
}

TEST_F(CameraToolTest, cameraViewShowsWhatTheRenderDoes) {
    ASSERT_NE(document().rendererNode(), jitnodes::invalidNodeId);
    const NodeRef camera = addCamera();
    document().setCameraFraming(camera, BLPoint(90.0, 45.0), 1.6, 20.0);
    document().setGraphParam(NodeRef(document().rendererNode()), "renderer", 0.0f);   // compared bit by bit
    window().runCommand("camera.view");
    ASSERT_TRUE(canvas().isCameraView());
    EXPECT_TRUE(timelineButton().isChecked());
    const BLRectI box = canvas().cameraViewBox();
    const BLImage shown = paintCanvas();
    auto& renderer = dynamic_cast<curvy::RenderNode&>(document().network().node(document().rendererNode()));
    const jitnodes::ImageHandle result = renderer.renderCamera(document().artwork(), document().camera(camera), box.w, box.h, &document().network());
    const auto* onePass = dynamic_cast<const curvy::BlendRenderResult*>(result.get());
    ASSERT_NE(onePass, nullptr);
    const BLImage drawn = onePass->image();
    ASSERT_EQ(drawn.width(), box.w);
    int different = 0;
    for (int y = 0; y < box.h; ++y) {
        for (int x = 0; x < box.w; ++x) {
            different += pixel(shown, box.x + x, box.y + y) != pixel(drawn, x, y) ? 1 : 0;
        }
    }
    EXPECT_EQ(different, 0) << "nothing is drawn over the picture, the selected camera's handles neither";
    window().runCommand("camera.view");
    EXPECT_FALSE(canvas().isCameraView());
    EXPECT_FALSE(timelineButton().isChecked());
}

TEST_F(CameraToolTest, inCameraViewNothingIsPickedOrEdited) {
    addCamera();
    selection().clear();
    timelineButton().onClick(timelineButton());
    ASSERT_TRUE(canvas().isCameraView());
    const std::size_t depth = undo().depth();
    const BLRectI box = canvas().cameraViewBox();
    const newui::Point middle(float(box.x + box.w / 2), float(box.y + box.h / 2));
    drag(middle, newui::Point(middle.x + 40.0f, middle.y));
    click(at(100.0, 50.0));
    EXPECT_TRUE(selection().empty());
    selection().set(document().itemOf(circle_));
    EXPECT_FALSE(window().commands().enabled("edit.delete"));
    canvas().filterKey(0, newui::vkDelete);
    canvas().filterKey(0, newui::vkRightArrow);
    EXPECT_EQ(undo().depth(), depth);
    curvy::RingsController& rings = component<curvy::RingsController>();
    rest(at(100.0, 50.0));
    rings.openRing(false);
    ASSERT_TRUE(rings.menu().isOpen());
    EXPECT_EQ(rings.menu().ring().id, "ring.document");
    rings.menu().handleEscape();
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(canvas().isCameraView());
    click(at(100.0, 50.0));
    EXPECT_FALSE(selection().empty());
}

TEST_F(CameraToolTest, cameraViewEndsWithTheLastCameraOrTheDocument) {
    window().runCommand("camera.view");
    EXPECT_FALSE(canvas().isCameraView()) << "no camera";
    addCamera();
    window().runCommand("camera.view");
    ASSERT_TRUE(canvas().isCameraView());
    undo().undo();
    EXPECT_FALSE(canvas().isCameraView());
    EXPECT_FALSE(timelineButton().isVisible());
    undo().redo();
    EXPECT_FALSE(canvas().isCameraView()) << "it does not come back by itself";
    window().runCommand("camera.view");
    ASSERT_TRUE(canvas().isCameraView());
    canvas().setDocument(&document());   // what New, Open and a recovery end with
    EXPECT_FALSE(canvas().cameraViewAsked());
}

TEST_F(CameraToolTest, deleteTakesItAndCopyCutAndDuplicateLeaveIt) {
    const NodeRef camera = addCamera();
    const std::size_t depth = undo().depth();
    for (const char* command : {"edit.copy", "edit.cut", "edit.duplicate", "object.group", "arrange.bringToFront"}) {
        window().runCommand(command);
        EXPECT_EQ(document().cameras(), std::vector<NodeRef>{camera}) << command;
        EXPECT_EQ(undo().depth(), depth) << command;
        selection().set(camera);
    }
    window().runCommand("edit.delete");
    EXPECT_TRUE(document().cameras().empty());
    EXPECT_EQ(undo().depth(), depth + 1);
}

TEST_F(CameraToolTest, thePreviewPanelLooksThroughTheCamera) {
    curvy::PreviewView& preview = window().previewPanel().view();
    preview.setBounds(newui::Rect(0.0f, 0.0f, 216.0f, 116.0f));
    const auto [plainX, plainY] = preview.toView().apply(100.0, 50.0);
    const NodeRef camera = addCamera();
    const auto [framedX, framedY] = preview.toView().apply(100.0, 50.0);
    EXPECT_NEAR(framedX, plainX, 0.6);
    EXPECT_NEAR(framedY, plainY, 0.6);
    document().setCameraFraming(camera, BLPoint(80.0, 50.0), 2.0, 0.0);
    const auto [x, y] = preview.toView().apply(100.0, 50.0);
    EXPECT_NEAR(x, plainX + 40.0, 0.6);
    EXPECT_NEAR(y, plainY, 0.6);
    EXPECT_TRUE(preview.shapeKeyAt(newui::Point(float(x), float(y))).has_value());
    EXPECT_FALSE(preview.shapeKeyAt(newui::Point(float(x) - 60.0f, float(y))).has_value());
}

TEST_F(CameraToolTest, theTimelineHasARowForACameraAndForAnAnimatedArtboard) {
    using Kind = curvy::TimelineRowKind;
    curvy::TimelineRowModel& model = window().timeline().rows();
    const auto rowOf = [&model](Kind kind) -> const curvy::TimelineRow* {
        for (const curvy::TimelineRow& row : model.rows()) {
            if (row.kind == kind) {
                return &row;
            }
        }
        return nullptr;
    };
    EXPECT_EQ(rowOf(Kind::Camera), nullptr);
    EXPECT_EQ(rowOf(Kind::Artboard), nullptr);
    const NodeRef camera = addCamera();
    selection().clear();
    ASSERT_NE(rowOf(Kind::Camera), nullptr);
    EXPECT_EQ(rowOf(Kind::Camera)->object, camera);
    window().timeline().setFrame(0);
    document().setGraphKey(camera, "x", 100.0f);
    window().timeline().setFrame(12);
    document().setGraphKey(camera, "x", 150.0f);
    EXPECT_EQ(rowOf(Kind::Camera)->keyFrames.size(), 2u);
    EXPECT_TRUE(std::any_of(model.rows().begin(), model.rows().end(),
                            [&](const curvy::TimelineRow& row) { return row.node == camera && row.param == "x" && row.label == "Centre X"; }));
    const NodeRef board = document().activeArtboard();
    document().setGraphKey(board, "width", 200.0f);
    ASSERT_NE(rowOf(Kind::Artboard), nullptr);
    EXPECT_EQ(rowOf(Kind::Artboard)->object, board);
    undo().undo();
    EXPECT_EQ(rowOf(Kind::Artboard), nullptr);
}

TEST_F(CameraToolTest, theFocusToolFocusesOnTheLayerClickedInCameraView) {
    window().runCommand("tool.focus");
    EXPECT_FALSE(canvas().isCameraView()) << "no camera";
    const NodeRef camera = addCamera();
    document().setGraphParam(layer_, "depth", 500.0f);
    window().runCommand("tool.focus");
    EXPECT_TRUE(canvas().isCameraView()) << "it opens Camera view";
    EXPECT_EQ(window().tools().current()->id(), "focus");
    const BLRectI box = canvas().cameraViewBox();
    const newui::Point middle(float(box.x + box.w / 2), float(box.y + box.h / 2));
    const newui::Point beside(float(box.x + 10), float(box.y + 10));
    const std::size_t depth = undo().depth();
    click(middle);
    EXPECT_NEAR(document().camera(camera).focus.distance, 1500.0, 1e-3);
    EXPECT_EQ(undo().depth(), depth + 1);
    click(beside);
    EXPECT_NEAR(document().camera(camera).focus.distance, 1000.0, 1e-3) << "the artboard's plane";
    click(newui::Point(float(box.x) - 10.0f, middle.y));
    EXPECT_EQ(undo().depth(), depth + 2) << "beside the picture";
    undo().undo();
    EXPECT_NEAR(document().camera(camera).focus.distance, 1500.0, 1e-3);

    document().setAutoKey(true);
    window().timeline().setFrame(0);
    click(beside);
    window().timeline().setFrame(10);
    click(middle);
    EXPECT_EQ(document().node(camera).keyframes("focus").size(), 2u) << "a rack focus by clicking";
    document().setAutoKey(false);

    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(canvas().isCameraView());
    EXPECT_EQ(window().tools().current()->id(), "select") << "the tool goes with Camera view";
}

namespace {

    class LightToolTest : public CameraToolTest {
    protected:
        NodeRef addLight(double x, double y, double depth = 0.0) {
            curvy::Light light;
            light.x = x;
            light.y = y;
            light.depth = depth;
            const NodeRef made = document().addLight(layer_, light);
            selection().clear();
            return made;
        }
        newui::Point shownAt() {
            const std::vector<curvy::ShownLight> shown = canvas().shownLights();
            EXPECT_EQ(shown.size(), 1u);
            return shown.empty() ? newui::Point() : newui::Point(float(shown.front().at.x), float(shown.front().at.y));
        }
    };

}

TEST_F(LightToolTest, theCommandAddsOneInTheMiddleOfTheViewAndSelectsIt) {
    const std::size_t steps = undo().depth();
    window().runCommand("object.addLight");
    EXPECT_EQ(undo().depth(), steps + 1);
    ASSERT_EQ(document().lights().size(), 1u);
    const NodeRef light = document().lights().front();
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{document().lightNodeOf(light)});
    const BLRect seen = canvas().visibleRect();
    EXPECT_NEAR(shownAt().x, canvas().toView(BLPoint(seen.x + seen.w * 0.5, 0.0)).x, 0.5);
    undo().undo();
    EXPECT_TRUE(document().lights().empty());
}

TEST_F(LightToolTest, theCanvasShowsItAsASunThatIsPickedAndDragged) {
    const BLImage before = paintCanvas();
    const NodeRef light = addLight(160.0, 20.0);
    const newui::Point sun = shownAt();
    EXPECT_NEAR(sun.x, at(160.0, 20.0).x, 0.01f);
    const BLImage after = paintCanvas();
    EXPECT_NE(pixel(after, int(sun.x), int(sun.y)), pixel(before, int(sun.x), int(sun.y)));
    click(newui::Point(sun.x + 6.0f, sun.y));
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{document().lightNodeOf(light)});
    EXPECT_FALSE(tool().handleBox().has_value());
    paintCanvas();

    const std::size_t steps = undo().depth();
    drag(sun, newui::Point(sun.x - 30.0f, sun.y + 25.0f));
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_NEAR(shownAt().x, sun.x - 30.0f, 0.1f);
    EXPECT_NEAR(shownAt().y, sun.y + 25.0f, 0.1f);
    EXPECT_NEAR(document().light(light).x, 130.0, 0.1) << "its own x, no transform made for it";
    undo().undo();
    EXPECT_NEAR(shownAt().x, sun.x, 0.1f);
}

TEST_F(LightToolTest, aMarqueeTakesIt) {
    const NodeRef light = addLight(160.0, 20.0);
    drag(at(140.0, 5.0), at(180.0, 35.0), 0);
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{document().lightNodeOf(light)});
}

TEST_F(LightToolTest, inCameraViewItStaysUnderThePointerWhateverItsDepth) {
    const NodeRef camera = addCamera();
    document().setCameraFraming(camera, BLPoint(90.0, 45.0), 1.3, 15.0);
    const NodeRef light = addLight(120.0, 40.0, 300.0);
    window().runCommand("camera.view");
    ASSERT_TRUE(canvas().isCameraView());
    newui::Point sun = shownAt();
    const std::size_t steps = undo().depth();
    const BLRectI box = canvas().cameraViewBox();
    press(sun);
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{document().lightNodeOf(light)});
    EXPECT_EQ(canvas().cameraViewBox().w, box.w) << "the picture stays as it is while the button is down";
    release(sun);
    sun = shownAt();
    EXPECT_EQ(undo().depth(), steps) << "a click moves nothing";
    drag(sun, newui::Point(sun.x + 50.0f, sun.y - 20.0f), 0);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_NEAR(shownAt().x, sun.x + 50.0f, 0.1f);
    EXPECT_NEAR(shownAt().y, sun.y - 20.0f, 0.1f);
    EXPECT_TRUE(canvas().isCameraView());
    undo().undo();
    EXPECT_NEAR(shownAt().x, sun.x, 0.1f);

    press(sun);
    moveTo(newui::Point(sun.x + 40.0f, sun.y));
    EXPECT_NEAR(shownAt().x, sun.x + 40.0f, 0.1f);
    tool().cancel();
    EXPECT_NEAR(shownAt().x, sun.x, 0.1f);
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(LightToolTest, inCameraViewAPressElsewhereSelectsNothing) {
    addCamera();
    addLight(120.0, 40.0);
    window().runCommand("camera.view");
    const newui::Point sun = shownAt();
    click(newui::Point(sun.x + 60.0f, sun.y));
    EXPECT_TRUE(selection().items().empty());
}

namespace {

    // EX-33: the circle moves 40 points a frame and is in the middle at frame 5.
    class MotionBlurPreviewTest : public CameraToolTest {
    protected:
        void SetUp() override {
            CameraToolTest::SetUp();
            camera_ = addCamera();
            selection().clear();
            const NodeRef xform = selection().find(curvy::SelectionModel::Role::ObjectXform, layer_);
            ASSERT_EQ(document().setGraphExpression(xform, "tx", "(frame - 5) * 40"), "");
            document().setTime(5.0 / document().frameRate());
            window().runCommand("camera.view");
            ASSERT_TRUE(canvas().isCameraView());
        }
        void shutter(double angle) {
            curvy::CameraShutter shutter;
            shutter.on = true;
            shutter.angle = angle;
            document().setCameraShutter(camera_, shutter);
        }
        newui::Button& button() { return *dynamic_cast<newui::Button*>(frame_.rootView().findView("timelineMotionBlur")); }
        curvy::TaskCenter& tasks() { return window().activity().tasks(); }
        // Runs `start` in the run loop until no task is left.
        void runTasks(const std::function<void()>& start) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &start]() {
                start();
                loop.postDelayed(std::chrono::milliseconds(10), [this, &loop]() {
                    if (tasks().pending() > 0) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }
        void preview() {
            runTasks([this]() { window().runCommand("view.previewMotionBlur"); });
        }
        // Beside the circle in the middle of the picture, where it is only while the shutter is open.
        std::uint32_t besideTheCircle() {
            const BLRectI box = canvas().cameraViewBox();
            const double scale = double(box.w) / 200.0;
            return pixel(paintCanvas(), int(double(box.x) + 126.0 * scale), int(double(box.y) + 50.0 * scale));
        }

        NodeRef camera_;
    };

}

TEST_F(MotionBlurPreviewTest, theCommandShowsTheFrameWithItUntilTheTimeOrTheDocumentChanges) {
    shutter(180.0);
    const std::uint32_t plain = besideTheCircle();
    EXPECT_EQ(plain, 0xFFFFFFFFu);
    const double time = document().time();
    const std::size_t depth = undo().depth();
    preview();
    ASSERT_NE(canvas().exposure(), nullptr);
    EXPECT_TRUE(button().isVisible());
    EXPECT_TRUE(button().isChecked());
    EXPECT_NE(besideTheCircle(), plain);
    EXPECT_EQ(document().time(), time);
    EXPECT_EQ(undo().depth(), depth);

    document().setTime(6.0 / document().frameRate());
    EXPECT_EQ(canvas().exposure(), nullptr);
    EXPECT_FALSE(button().isChecked());
    document().setTime(time);
    EXPECT_EQ(besideTheCircle(), plain);

    preview();
    ASSERT_NE(canvas().exposure(), nullptr);
    document().addCircle(layer_, 10.0f, 10.0f, 5.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_EQ(canvas().exposure(), nullptr);

    preview();
    window().runCommand("view.previewMotionBlur");
    EXPECT_EQ(canvas().exposure(), nullptr) << "again: the plain picture";
    preview();
    window().runCommand("camera.view");
    EXPECT_EQ(canvas().exposure(), nullptr);
    EXPECT_FALSE(button().isEnabled());
}

TEST_F(MotionBlurPreviewTest, theEffectsWorkOnTheAveragedPicture) {
    shutter(180.0);
    const NodeRef grade = document().addImageEffect("curvyGrade");
    document().setGraphParam(grade, "exposure", -1.0f);
    preview();
    ASSERT_NE(canvas().exposure(), nullptr);
    const std::uint32_t graded = besideTheCircle();
    window().runCommand("view.cameraEffects");
    ASSERT_NE(canvas().exposure(), nullptr) << "a view setting";
    const std::uint32_t without = besideTheCircle();
    EXPECT_LT((graded >> 16) & 255u, (without >> 16) & 255u);
    EXPECT_NE(without, 0xFFFFFFFFu);
}

TEST_F(MotionBlurPreviewTest, aPictureThatComesTooLateIsNotShown) {
    shutter(180.0);
    runTasks([this]() {
        window().runCommand("view.previewMotionBlur");
        EXPECT_EQ(tasks().pending(), 1u);
        document().setTime(6.0 / document().frameRate());
    });
    EXPECT_EQ(canvas().exposure(), nullptr);
}

TEST_F(MotionBlurPreviewTest, withMotionBlurOffItSaysSo) {
    window().runCommand("view.previewMotionBlur");
    EXPECT_EQ(tasks().pending(), 0u);
    EXPECT_NE(window().workspace().hintKeys().find("motion blur is off"), std::string::npos);
}
