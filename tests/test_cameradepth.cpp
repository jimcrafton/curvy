#include "curvy/document/blendmodes.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/camerapicture.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/planecompositor.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"

#include <jitnodes/core/threadPool.h>
#include <jitnodes/geo/exrFile.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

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
    document_.setGraphParam(NodeRef(document_.rendererNode()), "renderer", 0.0f);   // a float picture is dithered on the screen only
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

namespace {

    using jitnodes::FloatImage;

    const float* at(const FloatImage& image, int x, int y) {
        return image.rgba.data() + (std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4u;
    }

    void expectLight(const FloatImage& image, int x, int y, float r, float g, float b, float alpha = 1.0f, float within = 2e-3f) {
        const float* px = at(image, x, y);
        EXPECT_NEAR(px[0], r, within) << x << ", " << y;
        EXPECT_NEAR(px[1], g, within) << x << ", " << y;
        EXPECT_NEAR(px[2], b, within) << x << ", " << y;
        EXPECT_NEAR(px[3], alpha, within) << x << ", " << y;
    }

    // One pixel, of straight sRGB values.
    jitnodes::ImageHandle dot(float r, float g, float b, float alpha) {
        FloatImage image;
        image.width = image.height = 1;
        image.rgba = {r * alpha, g * alpha, b * alpha, alpha};
        jitnodes::RenderView view;
        view.width = view.height = 1;
        return std::make_shared<jitnodes::FloatImageResult>(view, std::move(image));
    }

    curvy::RenderedPlane planeOf(jitnodes::ImageHandle picture, double depth = 0.0) {
        curvy::RenderedPlane plane;
        plane.picture = std::move(picture);
        plane.depth = depth;
        return plane;
    }

    // EX-30. A 40 x 40 white page seen one pixel per point, with the artwork on whole pixels, so only what a test asks for is see-through.
    class CameraPlanes : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Planes", 40.0f, 40.0f);
            camera_ = document_.addCamera(document_.activeArtboard());
        }

        NodeRef rect(const NodeRef& object, float x, float y, float width, float height, const newui::Color& fill) {
            SketchDocument::PathLook look;
            look.fill = fill;
            return document_.addShape(object, "rect", {{"x", x}, {"y", y}, {"width", width}, {"height", height}}, look);
        }
        // A layer with one rectangle.
        NodeRef layer(float x, float y, float width, float height, const newui::Color& fill) {
            const NodeRef added = document_.addLayer();
            rect(added, x, y, width, height, fill);
            return added;
        }
        void set(const NodeRef& node, const char* name, float value) { document_.setGraphParam(node, name, value); }
        void setHaze(double density, double start, bool fill = false, const newui::Color& colour = newui::Color(0.0f, 0.0f, 1.0f, 1.0f)) {
            curvy::CameraHaze haze;
            haze.on = true;
            haze.colour = colour;
            haze.density = density;
            haze.start = start;
            haze.fill = fill;
            document_.setCameraHaze(camera_, haze);
        }

        jitnodes::ImageHandle result(std::uint32_t isolated = 0) {
            auto& renderer = dynamic_cast<curvy::RenderNode&>(document_.network().node(document_.rendererNode()));
            return renderer.renderCamera(document_.artwork(), document_.camera(camera_), 40, 40, &document_.network(), isolated);
        }
        bool onePass() { return dynamic_cast<const curvy::BlendRenderResult*>(result().get()) != nullptr; }
        jitnodes::Image bytes(std::uint32_t isolated = 0) {
            jitnodes::Image image;
            EXPECT_TRUE(result(isolated)->readPixels(image));
            return image;
        }
        FloatImage light() {
            FloatImage image;
            EXPECT_TRUE(result()->readFloatPixels(image));
            image.convert(true);
            return image;
        }
        // Brightness too small to see, so that every one of these is a plane of its own.
        void separate(const std::vector<NodeRef>& objects) {
            float tiny = 1e-5f;
            for (const NodeRef& object : objects) {
                set(object, "brightness", tiny);
                tiny += 1e-6f;
            }
        }

        static int furthest(const jitnodes::Image& a, const jitnodes::Image& b) {
            int most = a.pixels.size() == b.pixels.size() ? 0 : 255;
            for (std::size_t i = 0; most < 255 && i < a.pixels.size(); ++i) {
                for (int shift = 0; shift < 32; shift += 8) {
                    most = (std::max)(most, std::abs(int((a.pixels[i] >> shift) & 255u) - int((b.pixels[i] >> shift) & 255u)));
                }
            }
            return most;
        }

        SketchDocument document_;
        NodeRef camera_;
    };

}

TEST(PlaneCompositor, plainPlanesGoOverEachOtherInLinearLight) {
    const FloatImage image = curvy::planecompositor::putTogether({planeOf(dot(0.0f, 0.0f, 0.0f, 1.0f)), planeOf(dot(1.0f, 1.0f, 1.0f, 0.5f))}, 1, 1, 1000.0, {});
    ASSERT_TRUE(image.linear);
    expectLight(image, 0, 0, 0.5f, 0.5f, 0.5f);
    EXPECT_EQ(image.toArgb8().pixels[0], 0xFFBCBCBCu);
}

TEST(PlaneCompositor, blendModesMixAsBlend2dDoes) {
    const newui::Color below(0.8f, 0.3f, 0.6f, 1.0f), above(0.4f, 0.9f, 0.7f, 1.0f);
    for (int mode = 1; mode < int(curvy::blendmodes::names().size()); ++mode) {
        for (const float behind : {1.0f, 0.6f, 0.0f}) {
            for (const float alpha : {1.0f, 0.5f}) {
                const auto coloured = [](const newui::Color& c, float a) {
                    BLImage image(1, 1, BL_FORMAT_PRGB32);
                    BLContext ctx(image);
                    ctx.clear_all();
                    ctx.fill_all(BLRgba(c.r, c.g, c.b, a));
                    ctx.end();
                    return image;
                };
                BLImage expected = coloured(below, behind);
                const BLImage source = coloured(above, alpha);
                const curvy::BlendRenderResult first({}, BLImage(expected)), second({}, BLImage(source));
                std::vector<curvy::RenderedPlane> planes;
                for (const curvy::BlendRenderResult* each : {&first, &second}) {
                    jitnodes::Image pixels;
                    ASSERT_TRUE(each->readPixels(pixels));
                    jitnodes::RenderView view;
                    view.width = view.height = 1;
                    planes.push_back(planeOf(std::make_shared<jitnodes::ImageResult>(view, pixels)));
                }
                planes[1].blend = mode;
                planes[1].opacity = 0.8f;
                const std::uint32_t got = curvy::planecompositor::putTogether(planes, 1, 1, 1000.0, {}).toArgb8().pixels[0];

                BLImage mixed(1, 1, BL_FORMAT_PRGB32);
                BLContext ctx(mixed);
                ctx.clear_all();
                ctx.blit_image(BLPointI(0, 0), expected);
                ctx.set_comp_op(curvy::blendmodes::compOp(mode));
                ctx.set_global_alpha(0.8);
                ctx.blit_image(BLPointI(0, 0), source);
                ctx.end();
                jitnodes::Image wanted;
                ASSERT_TRUE(curvy::BlendRenderResult({}, mixed).readPixels(wanted));
                for (int shift = 0; shift < 32; shift += 8) {
                    EXPECT_NEAR(int((got >> shift) & 255u), int((wanted.pixels[0] >> shift) & 255u), 2)
                        << curvy::blendmodes::names()[std::size_t(mode)] << " over " << behind << " with " << alpha << ", bits " << shift;
                }
            }
        }
    }
}

TEST(PlaneCompositor, hazeFollowsItsFormulaAndLeavesTheAlphaAlone) {
    curvy::CameraHaze haze;
    haze.on = true;
    haze.colour = newui::Color(0.0f, 0.0f, 1.0f, 1.0f);
    haze.density = 0.001;
    haze.start = 1200.0;
    EXPECT_EQ(haze.amountAt(1200.0), 0.0);
    EXPECT_EQ(haze.amountAt(300.0), 0.0);
    const float amount = float(1.0 - std::exp(-0.8));
    EXPECT_NEAR(haze.amountAt(2000.0), amount, 1e-6);

    curvy::RenderedPlane plane = planeOf(dot(1.0f, 0.0f, 0.0f, 0.5f), 1000.0);
    const auto shown = [&] { return curvy::planecompositor::putTogether({plane}, 1, 1, 1000.0, haze); };
    expectLight(shown(), 0, 0, 0.5f * (1.0f - amount), 0.0f, 0.5f * amount, 0.5f);
    plane.brightness = 1.0f;
    expectLight(shown(), 0, 0, 1.0f - amount, 0.0f, 0.5f * amount, 0.5f);
    plane.brightness = 0.0f;
    plane.additive = true;
    EXPECT_NEAR(at(shown(), 0, 0)[2], 0.0f, 1e-6f) << "haze takes from added light, it adds none";

    plane = planeOf(dot(0.0f, 0.0f, 0.0f, 0.0f), 1000.0);
    plane.background = true;
    expectLight(shown(), 0, 0, 0.0f, 0.0f, 0.0f, 0.0f);
    haze.fill = true;
    expectLight(shown(), 0, 0, 0.0f, 0.0f, amount, amount);
    haze.on = false;
    expectLight(shown(), 0, 0, 0.0f, 0.0f, 0.0f, 0.0f);
}

TEST(PlaneCompositor, aPoolGivesTheSamePixels) {
    FloatImage picture;
    picture.width = picture.height = 32;
    for (int i = 0; i < 32 * 32; ++i) {
        const float alpha = float(i % 7) / 6.0f;
        for (const float channel : {float(i % 5) / 4.0f, float(i % 11) / 10.0f, 0.3f}) {
            picture.rgba.push_back(channel * alpha);
        }
        picture.rgba.push_back(alpha);
    }
    jitnodes::RenderView view;
    view.width = view.height = 32;
    curvy::RenderedPlane plane = planeOf(std::make_shared<jitnodes::FloatImageResult>(view, picture), 500.0);
    curvy::RenderedPlane moved = plane;
    moved.x = -5;
    moved.y = 9;
    moved.blend = 3;
    curvy::CameraHaze haze;
    haze.on = true;
    jitnodes::ThreadPool pool(3);
    EXPECT_EQ(curvy::planecompositor::putTogether({plane, moved}, 40, 30, 1000.0, haze, &pool).rgba,
              curvy::planecompositor::putTogether({plane, moved}, 40, 30, 1000.0, haze).rgba);
}

TEST_F(CameraPlanes, withoutHazeOrBrightnessACameraDrawsInOnePass) {
    const NodeRef distant = layer(5.0f, 5.0f, 20.0f, 20.0f, red);
    set(distant, "depth", 300.0f);
    EXPECT_TRUE(onePass());
    const jitnodes::Image plain = bytes();
    setHaze(0.001, 5000.0);
    EXPECT_TRUE(onePass()) << "nothing is as far as the haze starts";
    setHaze(0.0, 0.0, true);
    EXPECT_TRUE(onePass()) << "no density";
    EXPECT_EQ(bytes().pixels, plain.pixels);
    setHaze(0.001, 0.0);
    EXPECT_FALSE(onePass());
    document_.setCameraHaze(camera_, curvy::CameraHaze());
    set(distant, "brightness", 1.0f);
    EXPECT_FALSE(onePass());
    set(distant, "brightness", 0.0f);
    EXPECT_TRUE(onePass());
    EXPECT_EQ(bytes().pixels, plain.pixels);
    set(distant, "brightness", 1.0f);
    document_.setRendererProxy(true);
    EXPECT_TRUE(onePass()) << "the proxy renderer always does";
}

// The regression test that matters most: planes that nothing visibly changes look as they do in one pass.
TEST_F(CameraPlanes, planeByPlaneLooksLikeOnePass) {
    const NodeRef first = layer(2.0f, 2.0f, 30.0f, 30.0f, newui::Color(0.2f, 0.5f, 0.8f, 1.0f));
    const NodeRef second = layer(10.0f, 6.0f, 20.0f, 25.0f, newui::Color(0.9f, 0.7f, 0.1f, 1.0f));
    const NodeRef multiply = layer(5.0f, 15.0f, 30.0f, 10.0f, newui::Color(0.6f, 0.8f, 0.4f, 1.0f));
    set(multiply, "blend", 1.0f);
    const NodeRef group = document_.addGroup(second);
    rect(group, 12.0f, 20.0f, 10.0f, 15.0f, newui::Color(0.3f, 0.1f, 0.5f, 1.0f));
    const NodeRef screen = document_.addGroup(second);
    rect(screen, 14.0f, 8.0f, 12.0f, 18.0f, newui::Color(0.2f, 0.3f, 0.2f, 1.0f));
    set(screen, "blend", 2.0f);
    const NodeRef top = layer(20.0f, 20.0f, 15.0f, 15.0f, newui::Color(0.1f, 0.6f, 0.3f, 1.0f));
    ASSERT_TRUE(onePass());
    const jitnodes::Image together = bytes();

    separate({first, second, multiply, group, screen, top});
    ASSERT_FALSE(onePass());
    EXPECT_LE(furthest(bytes(), together), 1);
    set(top, "brightness", 0.0f);
    set(first, "brightness", 0.0f);
    ASSERT_FALSE(onePass());
    EXPECT_LE(furthest(bytes(), together), 1) << "with neighbours that share a picture";

    document_.setCameraFraming(camera_, BLPoint(25.0, 15.0), 2.0, 90.0);
    const jitnodes::Image turned = bytes();
    for (const NodeRef& each : {second, multiply, group, screen}) {
        set(each, "brightness", 0.0f);
    }
    ASSERT_TRUE(onePass());
    EXPECT_LE(furthest(turned, bytes()), 1) << "through a camera that moved, zoomed and turned";
}

TEST_F(CameraPlanes, everyBlendModeLooksTheSamePlaneByPlaneAndOnTheCanvas) {
    const NodeRef below = layer(0.0f, 0.0f, 40.0f, 25.0f, newui::Color(0.7f, 0.4f, 0.2f, 1.0f));
    const NodeRef above = layer(10.0f, 5.0f, 20.0f, 30.0f, newui::Color(0.5f, 0.8f, 0.3f, 1.0f));
    set(above, "opacity", 0.7f);
    for (std::size_t mode = 1; mode < curvy::blendmodes::names().size(); ++mode) {
        set(above, "blend", float(mode));
        separate({below, above});
        ASSERT_FALSE(onePass());
        const jitnodes::Image apart = bytes();
        set(below, "brightness", 0.0f);
        set(above, "brightness", 0.0f);
        ASSERT_TRUE(onePass());
        EXPECT_LE(furthest(apart, bytes()), 1) << curvy::blendmodes::names()[mode];

        auto& renderer = dynamic_cast<curvy::RenderNode&>(document_.network().node(document_.rendererNode()));
        jitnodes::RenderView view;
        view.width = view.height = 40;
        jitnodes::Image canvas;
        ASSERT_TRUE(renderer.renderAt(document_.artwork(), view, &document_.network())->readPixels(canvas));
        EXPECT_LE(furthest(apart, canvas), 1) << curvy::blendmodes::names()[mode];
    }
}

TEST_F(CameraPlanes, brightnessDoublesTheLightPerStopAndIsKeptAboveWhite) {
    const NodeRef lamp = layer(5.0f, 5.0f, 10.0f, 10.0f, newui::Color(1.0f, 0.5f, 0.0f, 1.0f));
    const NodeRef group = document_.addGroup(lamp);
    rect(group, 20.0f, 5.0f, 10.0f, 10.0f, newui::Color(1.0f, 1.0f, 1.0f, 1.0f));
    const float half = at(light(), 10, 10)[1];
    set(lamp, "brightness", 1.0f);
    expectLight(light(), 10, 10, 2.0f, 2.0f * half, 0.0f);
    expectLight(light(), 25, 10, 2.0f, 2.0f, 2.0f);
    expectLight(light(), 35, 35, 1.0f, 1.0f, 1.0f);
    set(group, "brightness", 2.0f);
    expectLight(light(), 25, 10, 8.0f, 8.0f, 8.0f);
    expectLight(light(), 10, 10, 2.0f, 2.0f * half, 0.0f);

    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyCameraPlanes";
    std::filesystem::create_directories(folder);
    const NodeRef output = document_.ensureOutputNode((folder / "lamp.$F4.exr").u8string());
    curvy::RenderOverrides overrides;
    overrides.start = overrides.end = 1;
    curvy::RenderJob job(document_, output.id, overrides);
    const std::vector<std::string> written = job.run(nullptr);
    ASSERT_EQ(written.size(), 1u);
    expectLight(jitnodes::ExrImage::read(written.front()).toFloatImage(), 25, 10, 8.0f, 8.0f, 8.0f, 1.0f, 0.01f);
    std::filesystem::remove_all(folder);

    document_.setTime(0.0);
    document_.setGraphKey(group, "brightness", 0.0f);
    document_.setTime(1.0);
    document_.setGraphKey(group, "brightness", 1.0f);
    expectLight(light(), 25, 10, 4.0f, 4.0f, 4.0f);
    document_.setTime(0.0);
    expectLight(light(), 25, 10, 2.0f, 2.0f, 2.0f);
}

TEST_F(CameraPlanes, hazeThickensWithTheDistanceFromTheCamera) {
    layer(0.0f, 0.0f, 10.0f, 40.0f, red);
    const NodeRef distant = layer(15.0f, 15.0f, 10.0f, 10.0f, red);
    set(distant, "depth", 1000.0f);   // seen half as big, in the middle: 17.5 to 22.5
    setHaze(0.001, 1000.0);
    const float amount = float(1.0 - std::exp(-1.0));
    expectLight(light(), 5, 20, 1.0f, 0.0f, 0.0f);
    expectLight(light(), 20, 20, 1.0f - amount, 0.0f, amount);
    expectLight(light(), 35, 5, 1.0f, 1.0f, 1.0f);
    document_.setCameraLens(camera_, 2000.0, 2000.0);
    expectLight(light(), 5, 20, 1.0f - amount, 0.0f, amount);
    expectLight(light(), 35, 5, 1.0f, 1.0f, 1.0f);

    document_.setCameraLens(camera_, 1000.0, 1000.0);
    setHaze(0.001, 1000.0, true);
    expectLight(light(), 35, 5, 1.0f - amount, 1.0f - amount, 1.0f);
    expectLight(light(), 5, 20, 1.0f, 0.0f, 0.0f);

    document_.setArtboardBackground(document_.activeArtboard(), newui::Color(1.0f, 1.0f, 1.0f, 0.0f));
    expectLight(light(), 35, 5, 0.0f, 0.0f, amount, amount);
    setHaze(0.001, 1000.0, false);
    expectLight(light(), 35, 5, 0.0f, 0.0f, 0.0f, 0.0f);
    expectLight(light(), 20, 20, 1.0f - amount, 0.0f, amount);
}

TEST_F(CameraPlanes, planesKeepTheLayerOrderAndFadeWithTheObjectAroundThem) {
    const NodeRef low = layer(0.0f, 0.0f, 40.0f, 40.0f, blue);
    const NodeRef group = document_.addGroup(low);
    rect(group, 0.0f, 0.0f, 40.0f, 20.0f, red);
    set(group, "depth", 200.0f);
    const NodeRef top = layer(0.0f, 0.0f, 20.0f, 40.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    set(top, "depth", 100.0f);
    set(low, "depth", -100.0f);
    setHaze(1e-9, 0.0);
    ASSERT_FALSE(onePass());
    expectLight(light(), 10, 10, 0.0f, 1.0f, 0.0f);
    expectLight(light(), 30, 10, 1.0f, 0.0f, 0.0f);   // the group over what is under it in its layer, though it is farther
    expectLight(light(), 30, 30, 0.0f, 0.0f, 1.0f);

    set(low, "opacity", 0.5f);
    expectLight(light(), 30, 10, 1.0f, 0.5f, 0.5f, 1.0f, 5e-3f);
    expectLight(light(), 30, 30, 0.5f, 0.5f, 1.0f, 1.0f, 5e-3f);
}

TEST_F(CameraPlanes, isolationFadesTheOtherPlanes) {
    const NodeRef left = layer(0.0f, 0.0f, 10.0f, 40.0f, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
    const NodeRef right = layer(20.0f, 0.0f, 10.0f, 40.0f, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
    separate({left, right});
    ASSERT_FALSE(onePass());
    const jitnodes::Image image = bytes(document_.node(right).uid());
    EXPECT_EQ(image.pixels[20u * 40u + 25u], 0xFF000000u);
    const int faded = int(image.pixels[20u * 40u + 5u] & 255u);
    EXPECT_NEAR(faded, 218, 1) << "30% black over white in linear light";
}

TEST_F(CameraPlanes, aPlaneOutsideThePictureChangesNothing) {
    layer(5.0f, 5.0f, 20.0f, 20.0f, red);
    const jitnodes::Image alone = bytes();
    const NodeRef away = layer(500.0f, 5.0f, 20.0f, 20.0f, blue);
    set(away, "brightness", 3.0f);
    ASSERT_FALSE(onePass());
    EXPECT_EQ(furthest(bytes(), alone), 0);
    document_.addLayer();
    EXPECT_EQ(furthest(bytes(), alone), 0);
}

TEST_F(CameraPlanes, theCameraPictureFollowsHazeAndBrightnessWithTheEffectsOffToo) {
    const NodeRef box = layer(0.0f, 0.0f, 20.0f, 40.0f, newui::Color(0.5f, 0.5f, 0.5f, 1.0f));
    curvy::CameraPicture picture;
    const auto grey = [&](bool effects) {
        jitnodes::Image shown;
        EXPECT_TRUE(curvy::BlendRenderResult(jitnodes::RenderView(), picture.at(document_, camera_, 40, 40, 0, effects)).readPixels(shown));
        return int(shown.pixels[20u * 40u + 10u] & 255u);
    };
    EXPECT_EQ(grey(true), 128);
    set(box, "brightness", 1.0f);
    for (const bool effects : {true, false}) {
        EXPECT_FALSE(picture.holds(document_, camera_, 40, 40, 0, effects));
        EXPECT_NEAR(grey(effects), 176, 1);
        EXPECT_TRUE(picture.holds(document_, camera_, 40, 40, 0, effects) || effects != true);
    }
    set(NodeRef(document_.rendererNode()), "highlightThreshold", 0.0f);
    set(NodeRef(document_.rendererNode()), "highlightGain", 1.0f);
    EXPECT_GT(grey(true), 180);
    EXPECT_NEAR(grey(false), 176, 1) << "without the highlight boost";
    set(box, "brightness", 0.0f);
    setHaze(1.0, 0.0);
    EXPECT_EQ(grey(false), 255) << "blue, the haze's colour";
}

TEST_F(CameraPlanes, splatsAreHazedAndBrightenedByTheirPlane) {
    document_.addLayer();
    document_.setArtboardBackground(document_.activeArtboard(), newui::Color(1.0f, 1.0f, 1.0f, 0.0f));
    jitnodes::Geometry sprites;
    sprites.resizePoints(2);
    sprites.x()[0] = 10.0f;
    sprites.x()[1] = 30.0f;
    sprites.y()[0] = sprites.y()[1] = 20.0f;
    for (std::size_t i = 0; i < 2; ++i) {
        sprites.pointAttrib("radius")[i] = 6.0f;
        sprites.pointAttrib("alpha")[i] = 1.0f;
        sprites.pointAttrib("Cd.x")[i] = 0.5f;
        sprites.pointAttrib("Cd.y")[i] = 0.5f;
        sprites.pointAttrib("Cd.z")[i] = 0.5f;
    }
    sprites.setDetail("render.enabled", 1.0f);
    sprites.setDetail("render.additive", 0.0f);
    sprites.setDetail("render.exposure", 1.0f);
    sprites.setDetail("render.gamma", 1.0f);
    auto& renderer = dynamic_cast<curvy::RenderNode&>(document_.network().node(document_.rendererNode()));
    const auto shown = [&] {
        FloatImage image;
        const auto handle = std::make_shared<const jitnodes::Geometry>(sprites);
        EXPECT_TRUE(renderer.renderCamera(handle, document_.camera(camera_), 40, 40, &document_.network())->readFloatPixels(image));
        image.convert(true);
        return image;
    };
    const float plain = at(shown(), 30, 20)[0];
    ASSERT_GT(plain, 0.05f);
    ASSERT_LT(plain, 0.9f);
    sprites.pointAttrib(curvy::planeBrightnessAttrib)[1] = 2.0f;
    const FloatImage lit = shown();
    EXPECT_NEAR(at(lit, 30, 20)[0], plain * 4.0f, 0.05f);
    EXPECT_NEAR(at(lit, 10, 20)[0], plain, 0.02f) << "the other one stays";
}

TEST_F(CameraPlanes, hazeAndBrightnessAreUndoStepsAndSaved) {
    const NodeRef box = layer(0.0f, 0.0f, 20.0f, 40.0f, red);
    const std::size_t depth = document_.undoStack().depth();
    setHaze(0.002, 300.0, true);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    setHaze(0.002, 300.0, true);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1) << "nothing changed, no step";
    curvy::CameraHaze bad = document_.camera(camera_).haze;
    bad.density = -1.0;
    EXPECT_THROW(document_.setCameraHaze(camera_, bad), std::runtime_error);
    set(box, "brightness", 1.5f);
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_FALSE(document_.camera(camera_).haze.on);
    document_.undoStack().redo();
    document_.undoStack().redo();

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyCameraPlanes.curvy";
    ASSERT_TRUE(document_.save(file.u8string()));
    SketchDocument loaded;
    ASSERT_TRUE(loaded.load(file.u8string())) << loaded.lastError();
    std::filesystem::remove(file);
    EXPECT_EQ(loaded.camera(loaded.activeCamera()), document_.camera(camera_));
    EXPECT_TRUE(loaded.camera(loaded.activeCamera()).haze.fill);
    EXPECT_FLOAT_EQ(loaded.node(loaded.childrenOf(curvy::kNoNode)[0]).getFloat("brightness"), 1.5f);
}

namespace {

    // EX-31, on the same page: 1000 points from the artboard, where it is sharp, a pixel per point.
    class CameraFocusTest : public CameraPlanes {
    protected:
        void open(double aperture, double distance = 1000.0, int blades = 0, double level = 100.0) {
            curvy::CameraFocus focus;
            focus.aperture = aperture;
            focus.distance = distance;
            focus.blades = blades;
            focus.level = level;
            document_.setCameraFocus(camera_, focus);
        }
        // A layer 1000 points behind the artboard that covers the picture and more, left of x = 20.
        NodeRef farHalf(const newui::Color& fill) {
            const NodeRef added = layer(-200.0f, -200.0f, 220.0f, 440.0f, fill);
            set(added, "depth", 1000.0f);
            return added;
        }
    };

}

TEST(CameraFocus, theBlurFollowsTheThinLens) {
    curvy::CameraFocus focus;
    EXPECT_FALSE(focus.on());
    EXPECT_EQ(focus.blurAt(5000.0), 0.0);
    focus.aperture = 40.0;
    EXPECT_EQ(focus.blurAt(1000.0), 0.0);
    EXPECT_DOUBLE_EQ(focus.blurAt(2000.0), 10.0);
    EXPECT_DOUBLE_EQ(focus.blurAt(500.0), 20.0);
    const std::array<double, 2> sharp = focus.sharpRange(0.5);
    EXPECT_NEAR(focus.blurAt(sharp[0]), 0.5, 1e-9);
    EXPECT_NEAR(focus.blurAt(sharp[1]), 0.5, 1e-9);
    EXPECT_LT(sharp[0], 1000.0);
    EXPECT_GT(sharp[1], 1000.0);
    focus.level = 50.0;
    EXPECT_DOUBLE_EQ(focus.blurAt(2000.0), 5.0);
    EXPECT_TRUE(std::isinf(focus.sharpRange(10.0)[1])) << "never that far out of focus behind it";
    focus.level = 0.0;
    EXPECT_FALSE(focus.on());
}

TEST_F(CameraFocusTest, whatIsInFocusDrawsInOnePass) {
    const NodeRef box = layer(5.0f, 5.0f, 20.0f, 20.0f, red);
    const jitnodes::Image plain = bytes();
    open(100.0);
    EXPECT_TRUE(onePass()) << "the artboard's plane is what is sharp";
    set(box, "depth", 2.0f);
    EXPECT_TRUE(onePass()) << "under half a pixel";
    set(box, "depth", 0.0f);
    EXPECT_EQ(bytes().pixels, plain.pixels);
    open(100.0, 700.0);
    EXPECT_FALSE(onePass());
    open(100.0, 700.0, 0, 0.0);
    EXPECT_TRUE(onePass()) << "no blur at a level of 0";
    open(0.0, 700.0);
    EXPECT_TRUE(onePass());
    open(100.0, 700.0);
    document_.setRendererProxy(true);
    EXPECT_TRUE(onePass()) << "the proxy renderer always does";
}

TEST_F(CameraFocusTest, aFarLayerIsBlurredAndTheOneInFocusStaysSharp) {
    farHalf(red);
    layer(5.0f, 25.0f, 30.0f, 10.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    expectLight(light(), 19, 10, 1.0f, 0.0f, 0.0f);
    expectLight(light(), 20, 10, 1.0f, 1.0f, 1.0f);
    open(20.0);   // a radius of 5
    const FloatImage image = light();
    expectLight(image, 0, 0, 1.0f, 0.0f, 0.0f);   // what lies beyond the picture's edge is blurred into it
    expectLight(image, 14, 10, 1.0f, 0.0f, 0.0f);
    expectLight(image, 26, 10, 1.0f, 1.0f, 1.0f);
    EXPECT_NEAR(at(image, 19, 10)[1] + at(image, 20, 10)[1], 1.0f, 2e-3f) << "as much on either side of the edge";
    EXPECT_GT(at(image, 17, 10)[1], 0.05f);
    EXPECT_LT(at(image, 22, 10)[1], 0.95f);
    for (const int x : {5, 19, 20, 34}) {
        expectLight(image, x, 30, 0.0f, 1.0f, 0.0f);
    }
    expectLight(image, 4, 30, 1.0f, 0.0f, 0.0f);
    open(20.0, 1000.0, 0, 50.0);
    expectLight(light(), 23, 10, 1.0f, 1.0f, 1.0f);
}

TEST_F(CameraFocusTest, aNearLayerOutOfFocusHasSoftEdgesOverTheSharpOneBehind) {
    layer(0.0f, 0.0f, 40.0f, 40.0f, red);
    const NodeRef front = layer(20.0f, -40.0f, 60.0f, 120.0f, blue);
    set(front, "depth", -500.0f);
    open(10.0);   // a radius of 5 at half the distance
    const FloatImage image = light();
    expectLight(image, 13, 20, 1.0f, 0.0f, 0.0f);
    expectLight(image, 27, 20, 0.0f, 0.0f, 1.0f);
    for (int x = 14; x < 27; ++x) {
        EXPECT_NEAR(at(image, x, 20)[0] + at(image, x, 20)[2], 1.0f, 2e-3f) << "blue going over red, " << x;
    }
    EXPECT_NEAR(at(image, 19, 20)[2] + at(image, 20, 20)[2], 1.0f, 2e-3f);
}

TEST_F(CameraFocusTest, aBrightPointBecomesTheOpening) {
    const NodeRef point = layer(19.0f, 19.0f, 2.0f, 2.0f, newui::Color(1.0f, 1.0f, 1.0f, 1.0f));
    document_.setArtboardBackground(document_.activeArtboard(), newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
    set(point, "depth", 1000.0f);   // a pixel in the picture, at (19.5 to 20.5)
    set(point, "brightness", 8.0f);
    open(48.0);   // a radius of 12
    const FloatImage round = light();
    const float level = at(round, 20, 20)[0];
    EXPECT_NEAR(level, 256.0f / (3.14159f * 144.0f), 0.03f * level);
    for (const auto& [x, y] : {std::pair(11, 20), std::pair(28, 20), std::pair(20, 11), std::pair(20, 28)}) {
        EXPECT_NEAR(at(round, x, y)[0], level, 0.01f * level) << x << ", " << y;
    }
    EXPECT_NEAR(at(round, 5, 20)[0], 0.0f, 1e-3f);
    open(48.0, 1000.0, 3);
    const FloatImage corner = light();
    EXPECT_GT(at(corner, 20, 11)[0], level) << "a triangle, a corner up";
    EXPECT_NEAR(at(corner, 20, 29)[0], 0.0f, 1e-3f);
    document_.setGraphParam(camera_, "bladeRotation", 180.0f);
    EXPECT_NEAR(at(light(), 20, 11)[0], 0.0f, 1e-3f);
}

TEST_F(CameraFocusTest, theArtboardsEdgeIsOnItsPlaneAndABackgroundWithoutOneIsLeftAlone) {
    document_.addLayer();
    document_.setCameraFraming(camera_, BLPoint(20.0, 20.0), 0.5, 0.0);   // the sheet from 10 to 30
    open(20.0, 500.0);                                                     // it is 5 points out of focus: 2.5 pixels
    EXPECT_TRUE(onePass()) << "the background goes on past the sheet";
    document_.setCameraOutside(camera_, curvy::CameraOutside::Transparent);
    ASSERT_FALSE(onePass());
    const FloatImage image = light();
    EXPECT_NEAR(at(image, 9, 20)[3] + at(image, 10, 20)[3], 1.0f, 2e-3f);
    EXPECT_GT(at(image, 8, 20)[3], 0.05f);
    expectLight(image, 20, 20, 1.0f, 1.0f, 1.0f);
    expectLight(image, 5, 20, 0.0f, 0.0f, 0.0f, 0.0f);
}

TEST_F(CameraFocusTest, aBlurredGroupInAFadingLayerSpreadsPastItself) {
    const NodeRef outer = layer(0.0f, 30.0f, 40.0f, 10.0f, red);
    const NodeRef group = document_.addGroup(outer);
    rect(group, 0.0f, 0.0f, 40.0f, 40.0f, blue);
    set(group, "depth", 1000.0f);   // seen from 10 to 30
    set(outer, "opacity", 0.5f);
    open(20.0);
    const FloatImage image = light();
    EXPECT_LT(at(image, 7, 20)[0], 0.99f);
    EXPECT_GT(at(image, 7, 20)[0], 0.5f);
    expectLight(image, 20, 20, 0.5f, 0.5f, 1.0f, 1.0f, 5e-3f);
    expectLight(image, 2, 20, 1.0f, 1.0f, 1.0f);
}

TEST_F(CameraFocusTest, aPlaneAtTheCameraIsBlurredNoMoreThanHalfThePicture) {
    const NodeRef close = layer(0.0f, 0.0f, 40.0f, 40.0f, red);
    set(close, "depth", -999.9f);
    open(500.0);
    EXPECT_EQ(light().width, 40);
}

TEST_F(CameraFocusTest, theLayerUnderAPointIsWhatItFocusesOn) {
    layer(0.0f, 0.0f, 20.0f, 20.0f, red);
    const NodeRef distant = layer(30.0f, 30.0f, 10.0f, 10.0f, blue);
    set(distant, "depth", 1000.0f);   // seen from 25 to 30
    EXPECT_EQ(document_.depthSeenAt(camera_, BLPoint(10.0, 10.0), 0.5), 0.0);
    EXPECT_EQ(document_.depthSeenAt(camera_, BLPoint(27.0, 27.0), 0.5), 1000.0);
    EXPECT_FALSE(document_.depthSeenAt(camera_, BLPoint(35.0, 35.0), 0.5)) << "where it is without the camera";

    const std::size_t depth = document_.undoStack().depth();
    document_.focusCameraAt(camera_, 2000.0);
    EXPECT_EQ(document_.camera(camera_).focus.distance, 2000.0);
    EXPECT_FALSE(document_.node(camera_).isAnimated("focus"));
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    document_.undoStack().undo();
    EXPECT_EQ(document_.camera(camera_).focus.distance, 1000.0);

    document_.setAutoKey(true);
    document_.setTime(0.0);
    document_.focusCameraAt(camera_, 1000.0);
    EXPECT_EQ(document_.node(camera_).keyframes("focus").size(), 1u) << "a key though the distance stays";
    document_.setTime(2.0);
    document_.focusCameraAt(camera_, 2000.0);
    document_.setAutoKey(false);
    document_.setTime(1.0);
    const double between = document_.camera(camera_).focus.distance;
    EXPECT_GT(between, 1100.0);
    EXPECT_LT(between, 1900.0);
    document_.focusCameraAt(camera_, 1200.0);
    EXPECT_EQ(document_.node(camera_).keyframes("focus").size(), 3u) << "a keyed focus gets a key without auto-key too";
}

TEST_F(CameraFocusTest, theFocusIsAnUndoStepIsSavedAndRefusesWhatMakesNoSense) {
    const std::size_t depth = document_.undoStack().depth();
    curvy::CameraPicture picture;
    picture.at(document_, camera_, 40, 40, 0, true);
    open(30.0, 1500.0, 6, 80.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    EXPECT_FALSE(picture.holds(document_, camera_, 40, 40, 0, true)) << "Camera view draws it again";
    open(30.0, 1500.0, 6, 80.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    const curvy::CameraFocus good = document_.camera(camera_).focus;
    const auto refused = [&](auto change) {
        curvy::CameraFocus bad = good;
        change(bad);
        EXPECT_THROW(document_.setCameraFocus(camera_, bad), std::runtime_error);
    };
    refused([](curvy::CameraFocus& f) { f.aperture = -1.0; });
    refused([](curvy::CameraFocus& f) { f.distance = std::nan(""); });
    refused([](curvy::CameraFocus& f) { f.blades = 2; });
    refused([](curvy::CameraFocus& f) { f.blades = 13; });
    refused([](curvy::CameraFocus& f) { f.level = -5.0; });
    refused([](curvy::CameraFocus& f) { f.bladeRotation = std::nan(""); });

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyCameraFocus.curvy";
    ASSERT_TRUE(document_.save(file.u8string()));
    SketchDocument loaded;
    ASSERT_TRUE(loaded.load(file.u8string())) << loaded.lastError();
    std::filesystem::remove(file);
    EXPECT_EQ(loaded.camera(loaded.activeCamera()).focus, good);
    document_.undoStack().undo();
    EXPECT_FALSE(document_.camera(camera_).focus.on());
}

namespace {

    // EX-32: the page of CameraDepth with a light.
    class SceneLightsTest : public CameraDepth {
    protected:
        NodeRef addLight(double x, double y, double depth = 0.0, const NodeRef& parent = curvy::kNoNode) {
            curvy::Light light;
            light.x = x;
            light.y = y;
            light.depth = depth;
            return document_.addLight(parent.valid() ? parent : blueLayer_, light);
        }
        std::vector<jitnodes::SceneLight> lights() {
            const jitnodes::ImageHandle result = document_.network().cookImage(document_.rendererNode());
            EXPECT_NE(result, nullptr);
            planeByPlane_ = dynamic_cast<const jitnodes::FloatImageResult*>(result.get()) != nullptr;
            return result != nullptr ? result->lights() : std::vector<jitnodes::SceneLight>();
        }
        jitnodes::SceneLight only() {
            const std::vector<jitnodes::SceneLight> all = lights();
            EXPECT_EQ(all.size(), 1u);
            return all.empty() ? jitnodes::SceneLight() : all.front();
        }
        // Something that is not drawn in one pass, off the picture's middle and behind it all.
        void drawPlaneByPlane() {
            const NodeRef behind = document_.addLayer();
            document_.addCircle(behind, 20.0f, 20.0f, 5.0f, blue);
            setDepth(behind, 900.0f);
            document_.setGraphParam(behind, "brightness", 1.0f);
        }

        bool planeByPlane_ = false;
    };

}

TEST_F(SceneLightsTest, isWhereTheCameraSeesItsPlane) {
    document_.setCameraFraming(camera_, BLPoint(170.0, 90.0), 1.7, 20.0);
    const NodeRef light = addLight(230.0, 120.0, 250.0);
    document_.setGraphParam(blueLayer_, "tx", 12.0f);
    setDepth(blueLayer_, 100.0f);
    const auto at = curvy::cameras::view(document_.camera(camera_), 400.0, 200.0, 350.0).apply(242.0, 120.0);
    jitnodes::SceneLight seen = only();
    EXPECT_NEAR(seen.x * 400.0f, float(at.first), 0.01f);
    EXPECT_NEAR(seen.y * 200.0f, float(at.second), 0.01f);
    EXPECT_FLOAT_EQ(seen.outside, 0.0f);
    EXPECT_EQ(seen.name, "Light_1");
    EXPECT_EQ(seen.label, "Light 1");

    const NodeRef inner = document_.lightNodeOf(light);
    document_.setGraphFloats(inner, {{"r", 0.5f}, {"g", 1.0f}, {"b", 0.0f}, {"brightness", 2.0f}}, "Colour");
    document_.setGraphParam(blueLayer_, "brightness", 1.0f);
    seen = only();
    EXPECT_NEAR(seen.r, 0.214f, 0.001f) << "linear";
    EXPECT_FLOAT_EQ(seen.g, 1.0f);
    EXPECT_FLOAT_EQ(seen.b, 0.0f);
    EXPECT_FLOAT_EQ(seen.brightness, 3.0f);
    document_.setGraphFloats(inner, {{"x", -400.0f}}, "Out");
    seen = only();
    EXPECT_LT(seen.x, 0.0f);
    EXPECT_GT(seen.outside, 0.0f);
}

TEST_F(SceneLightsTest, theCoverIsWhatLiesInFrontOfIt) {
    const NodeRef light = addLight(200.0, 60.0, 0.0, redLayer_);   // on the red circle's plane, drawn after it
    const NodeRef inner = document_.lightNodeOf(light);
    const auto coverAt = [&](float x, float depth) {
        document_.setGraphFloats(inner, {{"x", x}}, "Move");
        setDepth(light, depth);
        return only().cover;
    };
    for (const bool planes : {false, true}) {
        SCOPED_TRACE(planes);
        if (planes) {
            drawPlaneByPlane();
        }
        EXPECT_FLOAT_EQ(coverAt(300.0f, 100.0f), 0.0f) << "in the open";
        EXPECT_EQ(planeByPlane_, planes) << "a light does not change how it is drawn";
        EXPECT_FLOAT_EQ(coverAt(200.0f, 100.0f), 1.0f) << "behind the circle";
        EXPECT_FLOAT_EQ(coverAt(200.0f, 0.0f), 0.0f) << "drawn after it on the same plane";
        EXPECT_FLOAT_EQ(coverAt(200.0f, -100.0f), 0.0f) << "in front of it";
        const float edge = coverAt(210.0f, 0.5f);
        EXPECT_GT(edge, 0.2f);
        EXPECT_LT(edge, 0.8f);
    }
}

TEST_F(SceneLightsTest, bothWaysOfDrawingCoverAlike) {
    const NodeRef light = addLight(200.0, 60.0, 50.0);
    document_.setGraphParam(redLayer_, "opacity", 0.6f);
    document_.addCircle(redLayer_, 206.0f, 60.0f, 6.0f, blue);
    std::vector<float> covers;
    for (const bool planes : {false, true}) {
        if (planes) {
            drawPlaneByPlane();
        }
        for (const float x : {200.0f, 208.0f, 210.0f, 213.0f}) {
            document_.setGraphFloats(document_.lightNodeOf(light), {{"x", x}}, "Move");
            covers.push_back(only().cover);
        }
        EXPECT_EQ(planeByPlane_, planes);
    }
    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_NEAR(covers[i], covers[i + 4], 0.03f) << i;
    }
    EXPECT_NEAR(covers[0], 0.6f, 0.02f);
}

TEST_F(SceneLightsTest, aHiddenLightGivesNothing) {
    const NodeRef light = addLight(300.0, 60.0);
    EXPECT_EQ(lights().size(), 1u);
    document_.setNodeBypassed(light, true);
    EXPECT_TRUE(lights().empty());
    document_.setNodeBypassed(light, false);
    document_.setObjectVisible(blueLayer_, false);
    EXPECT_TRUE(lights().empty());
}

TEST_F(SceneLightsTest, drawsNothing) {
    const jitnodes::Image before = render();
    const std::size_t steps = document_.undoStack().depth();
    addLight(300.0, 60.0);
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(render().pixels, before.pixels);
}

TEST_F(SceneLightsTest, exportsLeaveItOut) {
    const auto written = [&](curvy::Exporter& format) {
        std::string text;
        curvy::TaskProgress progress;
        format.write(document_, {}, text, progress);
        return text;
    };
    curvy::SvgFormat svg;
    curvy::PdfFormat pdf;
    const std::string plainSvg = written(svg), plainPdf = written(pdf);
    addLight(300.0, 60.0);
    EXPECT_EQ(written(svg), plainSvg);
    EXPECT_EQ(written(pdf), plainPdf);
}

TEST_F(SceneLightsTest, aKeyedLightMovesItsFlare) {
    const NodeRef light = addLight(100.0, 150.5);
    const NodeRef inner = document_.lightNodeOf(light);
    document_.setGraphKey(inner, "x", 100.0f);
    document_.setTime(1.0);
    document_.setGraphKey(inner, "x", 300.0f);
    const NodeRef flare = document_.addImageEffect("curvyFlare");
    document_.setGraphParam(flare, "ghosts", 0.0f);
    document_.setGraphParam(flare, "halo", 0.0f);
    const auto brightestColumn = [&](double time) {
        document_.setTime(time);
        jitnodes::FloatImage image;
        const jitnodes::ImageHandle result = document_.network().cookImage(flare.id);
        EXPECT_TRUE(result != nullptr && result->readFloatPixels(image));
        const float* row = image.rgba.data() + std::size_t(150) * std::size_t(image.width) * 4;   // clear of the circles
        int best = 0;
        for (int x = 0; x < image.width; ++x) {
            best = row[x * 4 + 2] > row[best * 4 + 2] ? x : best;
        }
        return best;
    };
    EXPECT_NEAR(brightestColumn(0.0), 100, 1);
    const int halfway = brightestColumn(0.5);
    EXPECT_GT(halfway, 150);
    EXPECT_LT(halfway, 250);
    EXPECT_NEAR(brightestColumn(1.0), 300, 1);
}

TEST_F(SceneLightsTest, copiesGroupsAndFilesKeepIt) {
    const NodeRef light = addLight(300.0, 60.0);
    const NodeRef group = document_.groupItems({light});
    ASSERT_TRUE(group.valid());
    ASSERT_EQ(document_.lights().size(), 1u);
    document_.duplicateItems({group}, 10.0f, 10.0f);
    EXPECT_EQ(document_.lights().size(), 2u);
    EXPECT_EQ(lights().size(), 2u);
    EXPECT_EQ(curvy::objectLabel(document_.node(addLight(20.0, 20.0))), "Light 2") << "a new one gets a name no other has";
}
