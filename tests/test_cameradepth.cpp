#include "curvy/document/cameranode.h"
#include "curvy/document/camerapicture.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <optional>

using curvy::Camera;
using curvy::NodeRef;
using curvy::SketchDocument;

namespace {

    const newui::Color red(1.0f, 0.0f, 0.0f, 1.0f), blue(0.0f, 0.0f, 1.0f, 1.0f);
    constexpr std::uint32_t redPixel = 0xFFFF0000u, bluePixel = 0xFF0000FFu;

    // EX-26. A 400 x 200 page with a red circle of radius 10 at (200, 60) in one layer and a blue one at (200, 140) in another, and a camera
    // in the middle, 1000 points away.
    class CameraDepth : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Depth", 400.0f, 200.0f);
            redLayer_ = document_.addLayer();
            blueLayer_ = document_.addLayer();
            document_.addCircle(redLayer_, 200.0f, 60.0f, 10.0f, red);
            document_.addCircle(blueLayer_, 200.0f, 140.0f, 10.0f, blue);
            camera_ = document_.addCamera(document_.activeArtboard());
        }

        void setDepth(const NodeRef& object, float depth) { document_.setGraphParam(object, "depth", depth); }
        jitnodes::Image render() {
            jitnodes::Image pixels;
            const jitnodes::ImageHandle result = document_.network().cookImage(document_.rendererNode());
            EXPECT_TRUE(result != nullptr && result->readPixels(pixels));
            return pixels;
        }

        struct Blob {
            double x = 0.0, y = 0.0, width = 0.0;
        };
        // The box of the pixels of one colour: its middle and its width; nothing when there are none.
        static std::optional<Blob> blobOf(const jitnodes::Image& image, std::uint32_t colour) {
            int x0 = image.width, x1 = -1, y0 = image.height, y1 = -1;
            for (int y = 0; y < image.height; ++y) {
                for (int x = 0; x < image.width; ++x) {
                    if (image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)] == colour) {
                        x0 = (std::min)(x0, x);
                        x1 = (std::max)(x1, x);
                        y0 = (std::min)(y0, y);
                        y1 = (std::max)(y1, y);
                    }
                }
            }
            if (x1 < 0) {
                return std::nullopt;
            }
            return Blob{(x0 + x1 + 1) * 0.5, (y0 + y1 + 1) * 0.5, double(x1 - x0 + 1)};
        }
        Blob seen(std::uint32_t colour) {
            const std::optional<Blob> blob = blobOf(render(), colour);
            EXPECT_TRUE(blob.has_value());
            return blob.value_or(Blob());
        }

        SketchDocument document_;
        NodeRef redLayer_, blueLayer_, camera_;
    };

}

TEST_F(CameraDepth, atDepth0ItIsTheCameraWithoutDepth) {
    document_.setCameraFraming(camera_, BLPoint(170.0, 90.0), 1.7, 20.0);
    const Camera camera = document_.camera(camera_);
    const BLPoint at = camera.centreInDocument();
    const jitnodes::Matrix2D flat = jitnodes::Matrix2D::translation(-at.x, -at.y)
                                        .then(jitnodes::Matrix2D::rotation(-camera.rotation * (3.14159265358979323846 / 180.0)))
                                        .then(jitnodes::Matrix2D::scaling(1.0 * camera.zoom))
                                        .then(jitnodes::Matrix2D::translation(200.0, 100.0));
    EXPECT_EQ(curvy::cameras::view(camera, 400.0, 200.0), flat) << "to the last bit";
    const jitnodes::GeometryHandle artwork = document_.artwork();
    EXPECT_FALSE(artwork->hasPointAttrib(curvy::planeDepthAttrib));
    EXPECT_EQ(curvy::cameras::parallax(artwork, camera), artwork) << "not even copied";

    const jitnodes::Image before = render();
    setDepth(redLayer_, 300.0f);
    EXPECT_NE(render().pixels, before.pixels);
    setDepth(redLayer_, 0.0f);
    EXPECT_EQ(render().pixels, before.pixels);
}

TEST_F(CameraDepth, aPanMovesNearLayersMoreThanFarOnes) {
    setDepth(redLayer_, 1000.0f);
    setDepth(blueLayer_, -500.0f);
    EXPECT_NEAR(seen(redPixel).x, 200.0, 1.0);
    EXPECT_NEAR(seen(redPixel).y, 80.0, 1.0) << "half as far from the middle";
    EXPECT_NEAR(seen(bluePixel).y, 180.0, 1.0) << "twice as far";
    document_.setCameraFraming(camera_, BLPoint(240.0, 100.0), 1.0, 0.0);
    EXPECT_NEAR(seen(redPixel).x, 180.0, 1.0);
    EXPECT_NEAR(seen(bluePixel).x, 120.0, 1.0);
    document_.setCameraFraming(camera_, BLPoint(200.0, 100.0), 1.0, 90.0);
    EXPECT_NEAR(seen(redPixel).x, 180.0, 1.0) << "turned with the rest of the picture";
    EXPECT_NEAR(seen(bluePixel).x, 280.0, 1.0);
}

TEST_F(CameraDepth, aPushInScalesNearLayersMore) {
    setDepth(redLayer_, 1000.0f);
    const double farBefore = seen(redPixel).width, nearBefore = seen(bluePixel).width;
    document_.setCameraLens(camera_, 500.0, 1000.0);
    // 2000 to 1500 points away against 1000 to 500.
    EXPECT_NEAR(seen(redPixel).width, farBefore * 4.0 / 3.0, 2.0);
    EXPECT_NEAR(seen(bluePixel).width, nearBefore * 2.0, 2.0);
    // A longer lens enlarges both alike.
    document_.setCameraLens(camera_, 1000.0, 2000.0);
    EXPECT_NEAR(seen(redPixel).width, farBefore * 2.0, 2.0);
    EXPECT_NEAR(seen(bluePixel).width, nearBefore * 2.0, 2.0);
    const auto frame = document_.cameraFrame(camera_);
    EXPECT_NEAR(frame[2].x - frame[0].x, 200.0, 1e-6) << "the frame is what it sees of the artboard's plane";
    EXPECT_THROW(document_.setCameraLens(camera_, 0.0, 1000.0), std::runtime_error);
    EXPECT_THROW(document_.setCameraLens(camera_, 1000.0, std::nan("")), std::runtime_error);
}

TEST_F(CameraDepth, aPlaneAtOrBehindTheCameraIsNotDrawn) {
    const Camera camera = document_.camera(camera_);
    EXPECT_TRUE(curvy::cameras::sees(camera, -999.0));
    EXPECT_FALSE(curvy::cameras::sees(camera, -1000.0));
    EXPECT_THROW(curvy::cameras::view(camera, 400.0, 200.0, -1200.0), std::invalid_argument);
    for (const float depth : {-1000.0f, -1500.0f}) {
        setDepth(redLayer_, depth);
        const jitnodes::Image image = render();
        EXPECT_FALSE(blobOf(image, redPixel).has_value()) << depth;
        EXPECT_NEAR(blobOf(image, bluePixel).value().x, 200.0, 1.0) << "the other layer keeps its looks";
        const jitnodes::GeometryHandle left = curvy::cameras::parallax(document_.artwork(), camera);
        ASSERT_EQ(left->shapes().size(), 1u);
        EXPECT_TRUE(curvy::ShapeGeometry(*left).hitAt(200.0f, 140.0f, 1.0f).has_value());
        EXPECT_FALSE(curvy::ShapeGeometry(*left).hitAt(200.0f, 60.0f, 1.0f).has_value());
    }
    document_.setRendererProxy(true);
    EXPECT_FALSE(blobOf(render(), redPixel).has_value()) << "nor by the proxy renderer";
}

TEST_F(CameraDepth, aGroupsDepthCountsFromItsLayers) {
    const NodeRef group = document_.addGroup(redLayer_);
    document_.addCircle(group, 100.0f, 100.0f, 10.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    setDepth(redLayer_, 1500.0f);
    setDepth(group, -500.0f);
    EXPECT_NEAR(seen(0xFF00FF00u).x, 150.0, 1.0) << "1000 behind the artboard";
    EXPECT_NEAR(seen(redPixel).y, 84.0, 1.0) << "1500";
}

TEST_F(CameraDepth, strokesAndFadedLayersGoWithTheirPlane) {
    document_.setGraphParam(redLayer_, "opacity", 0.5f);
    setDepth(redLayer_, -500.0f);
    const jitnodes::Image image = render();
    const std::uint32_t half = image.pixels[std::size_t(20) * 400u + 200u];
    EXPECT_EQ(half & 0x00FF0000u, 0x00FF0000u);
    EXPECT_NEAR(double(half & 0xFFu), 128.0, 2.0);

    jitnodes::Geometry line;
    line.resizePoints(2);
    line.x()[0] = 180.0f;
    line.x()[1] = 220.0f;
    line.y()[0] = line.y()[1] = 100.0f;
    line.addPrimitive({0, 2, false});
    line.attrib(jitnodes::AttribClass::primitive, "stroke.width").floats()[0] = 3.0f;
    line.pointAttrib("radius")[0] = line.pointAttrib("radius")[1] = 4.0f;
    line.pointAttrib(curvy::planeDepthAttrib)[0] = line.pointAttrib(curvy::planeDepthAttrib)[1] = 1000.0f;
    const auto handle = std::make_shared<const jitnodes::Geometry>(line);
    const jitnodes::GeometryHandle placed = curvy::cameras::parallax(handle, document_.camera(camera_));
    EXPECT_FLOAT_EQ(placed->x()[0], 190.0f);
    EXPECT_FLOAT_EQ(placed->x()[1], 210.0f);
    EXPECT_FLOAT_EQ(placed->findPointAttrib("radius")->data()[0], 2.0f);
    EXPECT_FLOAT_EQ(placed->findAttrib(jitnodes::AttribClass::primitive, "stroke.width")->floats()[0], 1.5f);
    EXPECT_EQ(curvy::cameras::parallax(placed, document_.camera(camera_)), placed) << "placed once";
}

TEST_F(CameraDepth, keyedDepthAndDistanceMoveOverTime) {
    document_.setTime(0.0);
    document_.setGraphKey(redLayer_, "depth", 0.0f);
    document_.setGraphKey(camera_, "distance", 1000.0f);
    document_.setTime(1.0);
    document_.setGraphKey(redLayer_, "depth", 1000.0f);
    EXPECT_NEAR(seen(redPixel).y, 80.0, 1.0);
    document_.setTime(0.0);
    EXPECT_NEAR(seen(redPixel).y, 60.0, 1.0);
    document_.setTime(1.0);
    document_.setGraphKey(camera_, "distance", 3000.0f);
    EXPECT_NEAR(document_.camera(camera_).distance, 3000.0, 1e-3);
    // Seen at a third of its size, and the red plane at three quarters of that.
    EXPECT_NEAR(seen(redPixel).y, 90.0, 1.0);
    ASSERT_EQ(document_.setGraphExpression(blueLayer_, "depth", "1000 * time"), "");
    EXPECT_NEAR(seen(bluePixel).y, 110.0, 1.0);
}

TEST_F(CameraDepth, theCamerasPictureMatchesARenderAndFollowsEachChange) {
    curvy::CameraPicture picture;
    const auto matches = [&] {
        jitnodes::Image shown;
        EXPECT_TRUE(curvy::BlendRenderResult(jitnodes::RenderView(), picture.at(document_, camera_, 400, 200)).readPixels(shown));
        return shown.pixels == render().pixels;
    };
    EXPECT_TRUE(matches());
    setDepth(redLayer_, 700.0f);
    EXPECT_TRUE(matches());
    document_.setCameraLens(camera_, 600.0, 900.0);
    EXPECT_TRUE(matches());
    document_.setCameraFraming(camera_, BLPoint(230.0, 90.0), 1.2, 15.0);
    EXPECT_TRUE(matches());
}

TEST_F(CameraDepth, exportsAndArtboardRendersStayFlat) {
    const auto written = [&](curvy::Exporter& format) {
        std::string text;
        curvy::TaskProgress progress;
        format.write(document_, {}, text, progress);
        EXPECT_FALSE(text.empty());
        return text;
    };
    curvy::SvgFormat svg;
    curvy::PdfFormat pdf;
    document_.setRenderSource(document_.activeArtboard());
    const std::string flatSvg = written(svg), flatPdf = written(pdf);
    const jitnodes::Image image = render();
    setDepth(redLayer_, 700.0f);
    setDepth(blueLayer_, -2000.0f);
    EXPECT_EQ(written(svg), flatSvg);
    EXPECT_EQ(written(pdf), flatPdf);
    EXPECT_EQ(render().pixels, image.pixels);
}

TEST_F(CameraDepth, eachChangeIsOneUndoStepAndTheFileKeepsThem) {
    const std::size_t depth = document_.undoStack().depth();
    setDepth(redLayer_, 250.0f);
    document_.setCameraLens(camera_, 800.0, 1200.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 2);
    document_.setCameraLens(camera_, 800.0, 1200.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 2) << "nothing changed, no step";
    document_.undoStack().undo();
    EXPECT_EQ(document_.camera(camera_).distance, 1000.0);
    document_.undoStack().redo();

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyCameraDepth.curvy";
    ASSERT_TRUE(document_.save(file.u8string()));
    SketchDocument loaded;
    ASSERT_TRUE(loaded.load(file.u8string())) << loaded.lastError();
    std::filesystem::remove(file);
    EXPECT_EQ(loaded.camera(loaded.activeCamera()), document_.camera(camera_));
    EXPECT_FLOAT_EQ(loaded.node(loaded.childrenOf(curvy::kNoNode)[0]).getFloat("depth"), 250.0f);
}
