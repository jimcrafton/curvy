#include "curvy/document/cameranode.h"
#include "curvy/document/camerasession.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <functional>

using curvy::Camera;
using curvy::CameraOutside;
using curvy::NodeRef;
using curvy::SketchDocument;

namespace {

    const newui::Color red(1.0f, 0.0f, 0.0f, 1.0f);
    constexpr std::uint32_t redPixel = 0xFFFF0000u, whitePixel = 0xFFFFFFFFu;

    // A 100 x 80 page with a red circle of radius 10 at (30, 40).
    class Cameras : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Cameras", 100.0f, 80.0f);
            layer_ = document_.addLayer();
            circle_ = document_.addCircle(layer_, 30.0f, 40.0f, 10.0f, red);
            board_ = document_.activeArtboard();
        }

        curvy::RenderNode& renderNode() { return dynamic_cast<curvy::RenderNode&>(document_.network().node(document_.rendererNode())); }
        void setOutput(float width, float height) {
            document_.setGraphFloats(NodeRef(document_.rendererNode()), {{"outputWidth", width}, {"outputHeight", height}}, "Output Size");
        }
        jitnodes::Image render() {
            jitnodes::Image pixels;
            const jitnodes::ImageHandle result = document_.network().cookImage(document_.rendererNode());
            EXPECT_TRUE(result != nullptr && result->readPixels(pixels));
            return pixels;
        }
        static std::uint32_t at(const jitnodes::Image& image, int x, int y) {
            return image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)];
        }
        void expectFraming(const NodeRef& ref, double x, double y, double zoom, double rotation) const {
            const Camera camera = document_.camera(ref);
            EXPECT_NEAR(camera.centre.x, x, 1e-4);
            EXPECT_NEAR(camera.centre.y, y, 1e-4);
            EXPECT_NEAR(camera.zoom, zoom, 1e-6);
            EXPECT_NEAR(camera.rotation, rotation, 1e-4);
        }

        SketchDocument document_;
        NodeRef layer_, circle_, board_;
    };

}

TEST_F(Cameras, aDocumentHasNoneAndTheFirstFramesItsArtboardExactly) {
    EXPECT_TRUE(document_.cameras().empty());
    EXPECT_FALSE(document_.activeCamera().valid());
    const jitnodes::Image without = render();

    const NodeRef camera = document_.addCamera(board_);
    EXPECT_EQ(curvy::objectLabel(document_.node(camera)), "Camera 1");
    EXPECT_EQ(document_.activeCamera(), camera);
    expectFraming(camera, 50.0, 40.0, 1.0, 0.0);
    const jitnodes::Image with = render();
    ASSERT_EQ(with.width, 100);
    ASSERT_EQ(with.height, 80);
    EXPECT_EQ(with.pixels, without.pixels);

    const auto frame = document_.cameraFrame(camera);
    EXPECT_NEAR(frame[0].x, 0.0, 1e-6);
    EXPECT_NEAR(frame[0].y, 0.0, 1e-6);
    EXPECT_NEAR(frame[2].x, 100.0, 1e-6);
    EXPECT_NEAR(frame[2].y, 80.0, 1e-6);
    const Camera values = document_.camera(camera);
    EXPECT_EQ(curvy::cameras::view(values, 100.0, 80.0, 0.0), curvy::cameras::view(values, 100.0, 80.0));
    EXPECT_THROW(curvy::cameras::view(values, 100.0, 80.0, 10.0), std::invalid_argument) << "until EX-26";

    document_.removeCamera(camera);
    EXPECT_FALSE(document_.activeCamera().valid());
    EXPECT_EQ(render().pixels, without.pixels) << "back to the artboard";
}

TEST_F(Cameras, onePartOfAnArtboardFillsAPictureOfTheOutputSize) {
    setOutput(200.0f, 160.0f);
    const NodeRef camera = document_.addCamera(board_);
    document_.setCameraFraming(camera, BLPoint(30.0, 40.0), 2.0, 0.0);
    const jitnodes::Image image = render();
    ASSERT_EQ(image.width, 200);
    ASSERT_EQ(image.height, 160);
    // 4 pixels per point round the middle: the circle's radius is 40.
    EXPECT_EQ(at(image, 100, 80), redPixel);
    EXPECT_EQ(at(image, 137, 80), redPixel);
    EXPECT_EQ(at(image, 143, 80), whitePixel);
    EXPECT_EQ(at(image, 100, 43), redPixel);
    EXPECT_EQ(at(image, 100, 37), whitePixel);
}

TEST_F(Cameras, aCameraTurnedClockwiseTurnsThePictureTheOtherWay) {
    const NodeRef camera = document_.addCamera(board_);
    document_.setCameraFraming(camera, BLPoint(50.0, 40.0), 1.0, 90.0);
    const jitnodes::Image image = render();
    // The circle is 20 points left of the centre; with the camera's top to the right, left is down.
    EXPECT_EQ(at(image, 50, 60), redPixel);
    EXPECT_EQ(at(image, 30, 40), whitePixel);
    EXPECT_EQ(at(image, 50, 20), whitePixel);
    const auto frame = document_.cameraFrame(camera);
    EXPECT_NEAR(frame[0].x, 90.0, 1e-6);
    EXPECT_NEAR(frame[0].y, -10.0, 1e-6);
}

TEST_F(Cameras, whatLiesOffTheArtboardIsTheCamerasSetting) {
    const NodeRef camera = document_.addCamera(board_);
    document_.setCameraFraming(camera, BLPoint(0.0, 40.0), 1.0, 0.0);
    EXPECT_EQ(at(render(), 10, 40), whitePixel);
    document_.setCameraOutside(camera, CameraOutside::Transparent);
    EXPECT_EQ(at(render(), 10, 40), 0u);
    EXPECT_EQ(at(render(), 60, 10), whitePixel) << "the artboard keeps its background";
    document_.setCameraOutside(camera, CameraOutside::Pasteboard);
    const std::uint32_t grey = at(render(), 10, 40);
    EXPECT_EQ(grey >> 24, 0xFFu);
    EXPECT_NE(grey, whitePixel);
    document_.addCircle(layer_, -20.0f, 40.0f, 8.0f, red);
    EXPECT_EQ(at(render(), 30, 40), redPixel) << "artwork past the edge is seen";
}

TEST_F(Cameras, oneOutputSideFollowsFromTheOther) {
    const NodeRef camera = document_.addCamera(board_);
    setOutput(50.0f, 0.0f);
    EXPECT_EQ(document_.outputSize(camera).h, 40);
    setOutput(0.0f, 160.0f);
    EXPECT_EQ(document_.outputSize(camera).w, 200);
    // A wide picture: the whole artboard still fits at zoom 1.
    setOutput(200.0f, 80.0f);
    const auto frame = document_.cameraFrame(camera);
    EXPECT_NEAR(frame[0].x, -50.0, 1e-6);
    EXPECT_NEAR(frame[2].x, 150.0, 1e-6);
    EXPECT_NEAR(frame[2].y - frame[0].y, 80.0, 1e-6);
}

TEST_F(Cameras, keyedFramingMovesOverTheFramesOfARenderJob) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyCamerasRender";
    std::filesystem::remove_all(folder);
    const NodeRef camera = document_.addCamera(board_, "Shot");
    const double last = 2.0 / document_.frameRate();
    document_.setTime(0.0);
    document_.setGraphKey(camera, "x", 50.0f);
    document_.setGraphKey(camera, "zoom", 1.0f);
    document_.setGraphKey(camera, "rotation", 0.0f);
    document_.setTime(last);
    document_.setGraphKey(camera, "x", 30.0f);
    document_.setGraphKey(camera, "zoom", 3.0f);
    document_.setGraphKey(camera, "rotation", 45.0f);
    expectFraming(camera, 30.0, 40.0, 3.0, 45.0);
    document_.setTime(0.0);
    const NodeRef output = document_.ensureOutputNode((folder / "shot.$F4.exr").u8string());
    document_.node(output).setFloat("start", 0.0f);
    document_.node(output).setFloat("end", 2.0f);

    const std::vector<std::string> written = curvy::RenderJob(document_, output.id).run(nullptr);
    ASSERT_EQ(written.size(), 3u);
    const auto green = [](const jitnodes::FloatImage& image, int x, int y) { return image.rgba[(std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4 + 1]; };
    const jitnodes::FloatImage first = jitnodes::ExrImage::read(written.front()).toFloatImage();
    const jitnodes::FloatImage end = jitnodes::ExrImage::read(written.back()).toFloatImage();
    EXPECT_LT(green(first, 30, 40), 0.1f);
    EXPECT_GT(green(first, 50, 40), 0.9f);
    EXPECT_LT(green(end, 50, 40), 0.1f);
    EXPECT_LT(green(end, 75, 40), 0.1f) << "3 times as big";
    EXPECT_GT(green(end, 85, 40), 0.9f);

    curvy::RenderOverrides overrides;
    overrides.artboard = "Artboard 1";
    const jitnodes::FloatImage still = jitnodes::ExrImage::read(curvy::RenderJob(document_, output.id, overrides).run(nullptr).back()).toFloatImage();
    EXPECT_LT(green(still, 30, 40), 0.1f);
    EXPECT_GT(green(still, 50, 40), 0.9f) << "the artboard, not the camera";
    overrides.camera = "Shot";
    EXPECT_THROW(curvy::RenderJob(document_, output.id, overrides), std::runtime_error) << "both";
    overrides.artboard.reset();
    EXPECT_NO_THROW(curvy::RenderJob(document_, output.id, overrides));
    overrides.camera = "Nowhere";
    try {
        curvy::RenderJob refused(document_, output.id, overrides);
        ADD_FAILURE() << "a camera that is not there is refused";
    } catch (const std::exception& problem) {
        EXPECT_EQ(std::string(problem.what()), "there is no camera named \"Nowhere\"");
    }
    std::filesystem::remove_all(folder);
}

TEST_F(Cameras, anExpressionFollowsAShape) {
    const NodeRef camera = document_.addCamera(board_);
    document_.setObjectTransform(layer_, {{"tx", 5.0f}});
    const std::string path = "/" + document_.node(layer_).name();
    ASSERT_EQ(document_.setGraphExpression(camera, "x", "worldx(\"" + path + "\")"), "");
    const double before = document_.camera(camera).centre.x;
    // The camera goes with the circle, so the circle stays where it is in the picture.
    const int x = int(std::lround(50.0 + 35.0 - before));
    EXPECT_EQ(at(render(), x, 40), redPixel);
    document_.setObjectTransform(layer_, {{"tx", 25.0f}});
    EXPECT_NEAR(document_.camera(camera).centre.x, before + 20.0, 1e-3);
    EXPECT_EQ(at(render(), x, 40), redPixel);
    EXPECT_NE(document_.refuseCameraFraming(camera, BLPoint(0.0, 40.0), 1.0, 0.0), "") << "the expression drives it";
}

TEST_F(Cameras, theSourceIsAutoACameraOrAnArtboardAndFollowsRenames) {
    const NodeRef second = document_.addArtboard(BLRect(200.0, 0.0, 40.0, 30.0), "Second");
    const NodeRef one = document_.addCamera(board_, "One");
    const NodeRef two = document_.addCamera(second, "Two");
    EXPECT_EQ(document_.activeCamera(), one);
    EXPECT_FALSE(document_.renderSource().valid());
    EXPECT_EQ(render().width, 100);
    document_.setActiveCamera(two);
    EXPECT_EQ(render().width, 40);
    document_.setRenderSource(one);
    EXPECT_EQ(render().width, 100);
    document_.renameCamera(one, "Opening shot");
    EXPECT_EQ(document_.renderSource(), one);
    EXPECT_EQ(render().width, 100);
    document_.setRenderSource(second);
    EXPECT_EQ(render().width, 40);
    document_.renameArtboard(second, "Detail");
    EXPECT_EQ(document_.camera(two).artboard.node, second.id) << "a camera follows its artboard's name";
    document_.setRenderSource(NodeRef());
    EXPECT_EQ(renderNode().getString("source"), "");
    EXPECT_THROW(document_.setRenderSource(layer_), std::runtime_error);
}

TEST_F(Cameras, eachChangeIsOneUndoStep) {
    const NodeRef second = document_.addArtboard(BLRect(200.0, 0.0, 40.0, 30.0), "Second");
    const auto step = [&](const std::function<void()>& change) {
        const std::string before = document_.graphToText();
        const std::size_t depth = document_.undoStack().depth();
        change();
        EXPECT_EQ(document_.undoStack().depth(), depth + 1);
        const std::string after = document_.graphToText();
        EXPECT_NE(before, after);
        document_.undoStack().undo();
        EXPECT_EQ(document_.graphToText(), before);
        document_.undoStack().redo();
        EXPECT_EQ(document_.graphToText(), after);
    };
    step([&] { document_.addCamera(board_, "Shot"); });
    const NodeRef camera = document_.cameras().front();
    step([&] { document_.setCameraFraming(camera, BLPoint(10.0, 20.0), 1.5, 30.0); });
    step([&] { document_.setCameraOutside(camera, CameraOutside::Pasteboard); });
    step([&] { document_.setCameraArtboard(camera, second); });
    step([&] { document_.renameCamera(camera, "Other"); });
    step([&] { document_.setRenderSource(camera); });
    document_.setRenderSource(NodeRef());
    step([&] { document_.removeCamera(camera); });
    const std::size_t depth = document_.undoStack().depth();
    const NodeRef again = document_.addCamera(board_);
    document_.setCameraFraming(again, document_.camera(again).centre, 1.0, 0.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1) << "nothing changed, no step";
    EXPECT_THROW(document_.setCameraFraming(again, BLPoint(0.0, 0.0), 0.0, 0.0), std::runtime_error);
}

TEST_F(Cameras, aSessionPreviewsAndIsOneStep) {
    const NodeRef camera = document_.addCamera(board_);
    const std::size_t depth = document_.undoStack().depth();
    curvy::CameraSession session(document_);
    ASSERT_TRUE(session.begin(camera)) << session.message();
    EXPECT_TRUE(session.preview({BLPoint(20.0, 30.0), 2.0, 10.0}));
    EXPECT_TRUE(session.preview({BLPoint(25.0, 35.0), 3.0, 15.0}));
    expectFraming(camera, 25.0, 35.0, 3.0, 15.0);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    EXPECT_TRUE(session.commit("Move Camera"));
    EXPECT_FALSE(session.active());
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    document_.undoStack().undo();
    expectFraming(camera, 50.0, 40.0, 1.0, 0.0);

    ASSERT_TRUE(session.begin(camera));
    session.preview({BLPoint(1.0, 2.0), 2.0, 0.0});
    session.cancel();
    expectFraming(camera, 50.0, 40.0, 1.0, 0.0);
    ASSERT_TRUE(session.begin(camera));
    EXPECT_FALSE(session.commit("Move Camera")) << "nothing changed";

    ASSERT_EQ(document_.setGraphExpression(camera, "x", "12"), "");
    EXPECT_TRUE(!session.begin(camera) || !session.preview({BLPoint(1.0, 40.0), 1.0, 0.0})) << "an expression drives it";
    EXPECT_FALSE(session.message().empty());
    session.cancel();
    expectFraming(camera, 12.0, 40.0, 1.0, 0.0);
}

TEST_F(Cameras, keyingOneKeysItsFraming) {
    const NodeRef camera = document_.addCamera(board_);
    const std::size_t depth = document_.undoStack().depth();
    EXPECT_EQ(document_.keyTransforms({camera}, curvy::TransformMode::Object), 1u);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    for (const std::string& name : curvy::cameras::framingParams()) {
        EXPECT_TRUE(document_.hasKeyAtTime(camera, name)) << name;
    }
    EXPECT_EQ(document_.unkeyTransforms({camera}, curvy::TransformMode::Object), 1u);
    EXPECT_FALSE(document_.hasKeyAtTime(camera, "zoom"));
}

TEST_F(Cameras, anArtboardACameraLooksAtIsKeptAndCamerasStayInTheRoot) {
    const NodeRef second = document_.addArtboard(BLRect(200.0, 0.0, 40.0, 30.0), "Second");
    const NodeRef camera = document_.addCamera(second);
    try {
        document_.removeArtboard(second);
        ADD_FAILURE() << "refused";
    } catch (const std::runtime_error& problem) {
        EXPECT_EQ(std::string(problem.what()), "Camera 1 looks at Second: point it at another artboard or remove it first");
    }
    document_.setCameraArtboard(camera, board_);
    EXPECT_NO_THROW(document_.removeArtboard(second));
    EXPECT_THROW(document_.addGraphNodeAt(curvy::cameraNodeType, document_.scopeOfSubnet(layer_), 0.0f, 0.0f), std::runtime_error);
}

TEST_F(Cameras, theFileKeepsThemAndWhichIsActive) {
    document_.addCamera(board_, "One");
    const NodeRef two = document_.addCamera(board_, "Two");
    document_.setCameraFraming(two, BLPoint(12.0, 34.0), 2.5, -15.0);
    document_.setCameraOutside(two, CameraOutside::Transparent);
    document_.setActiveCamera(two);
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyCameras.curvy";
    ASSERT_TRUE(document_.save(file.u8string()));
    SketchDocument loaded;
    ASSERT_TRUE(loaded.load(file.u8string())) << loaded.lastError();
    std::filesystem::remove(file);
    ASSERT_EQ(loaded.cameras().size(), 2u);
    EXPECT_EQ(curvy::objectLabel(loaded.node(loaded.activeCamera())), "Two");
    EXPECT_EQ(loaded.camera(loaded.activeCamera()), document_.camera(two));
}
