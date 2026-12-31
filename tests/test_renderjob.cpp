#include "testsupport.h"

#include "curvy/document/motionblur.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>
#include <jitnodes/graph/serialize.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

    class RenderJobTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Render", 40.0f, 30.0f);
            folder_ = std::filesystem::temp_directory_path() / "curvyRenderJobTest";
            std::filesystem::remove_all(folder_);
        }

        void TearDown() override {
            std::error_code ignored;
            std::filesystem::remove_all(folder_, ignored);
            WorkspaceTest::TearDown();
        }

        // A layer with a red circle whose layer moves 10 points a frame from frame 0 to frame 2.
        void animate() {
            curvy::SketchDocument& document = window().document();
            const curvy::NodeRef layer = document.addLayer();
            document.addCircle(layer, 8.0f, 15.0f, 6.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            const curvy::NodeRef xform = window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, layer);
            ASSERT_TRUE(xform.valid());
            document.setTime(0.0);
            document.setGraphKey(xform, "tx", 0.0f);
            document.setTime(2.0 / document.frameRate());
            document.setGraphKey(xform, "tx", 20.0f);
            document.setTime(0.0);
        }

        std::string pattern() const { return (folder_ / "shot.$F4.exr").u8string(); }
        std::string frameFile(int frame) const {
            char name[32];
            std::snprintf(name, sizeof(name), "shot.%04d.exr", frame);
            return (folder_ / name).u8string();
        }

        jitnodes::Node& renderNode() { return window().document().network().node(window().document().rendererNode()); }

        // What the document's own renderer draws at this frame, linear like the file.
        jitnodes::FloatImage onScreen(int frame, double scale) {
            curvy::SketchDocument& document = window().document();
            const double before = document.time();
            document.setTime(double(frame) / document.frameRate());
            auto& renderer = dynamic_cast<curvy::RenderNode&>(renderNode());
            const jitnodes::NodeId source = document.network().inputOf(document.rendererNode(), 0);
            jitnodes::RenderView view;
            view.transform = jitnodes::Matrix2D::scaling(scale);
            view.width = int(std::ceil(40.0 * scale));
            view.height = int(std::ceil(30.0 * scale));
            jitnodes::FloatImage pixels;
            EXPECT_TRUE(renderer.renderAt(document.cook(curvy::NodeRef(source)), view, &document.network(), 0, nullptr, renderer.pixels())
                            ->readFloatPixels(pixels));
            document.setTime(before);
            return pixels.asLinear();
        }

        std::filesystem::path folder_;
    };

}

TEST_F(RenderJobTest, theOutputNodeIsMadeOnceWiredFromTheRendererInOneUndoStep) {
    animate();
    curvy::SketchDocument& document = window().document();
    EXPECT_FALSE(document.outputNode().valid());
    const std::size_t depth = document.undoStack().depth();

    const curvy::NodeRef output = document.ensureOutputNode(pattern());
    ASSERT_TRUE(output.valid());
    EXPECT_EQ(document.undoStack().depth(), depth + 1);
    EXPECT_EQ(document.network().inputOf(output.id, 0), document.rendererNode());
    EXPECT_EQ(document.node(output).getString("path"), pattern());
    EXPECT_FLOAT_EQ(document.node(output).getFloat("start"), float(document.frameRange().first));
    EXPECT_FLOAT_EQ(document.node(output).getFloat("end"), float(document.frameRange().last));
    EXPECT_EQ(document.outputNode(), output);
    EXPECT_EQ(document.ensureOutputNode("elsewhere.exr"), output);
    EXPECT_EQ(document.undoStack().depth(), depth + 1) << "an existing output node: no step";

    window().undo();
    EXPECT_FALSE(document.outputNode().valid());
}

TEST_F(RenderJobTest, aNewOutputWritesHalfFloatsAndOneSavedWithoutThemStaysAsItWas) {
    animate();
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef output = document.ensureOutputNode(pattern());
    const curvy::NodeRef scripted = document.addGraphNode(curvy::imageOutNodeType);
    const curvy::NodeRef dropped = document.addGraphNodeAt(curvy::imageOutNodeType, 0, 10.0f, 20.0f);
    for (const curvy::NodeRef& made : {output, scripted, dropped}) {
        EXPECT_FLOAT_EQ(document.node(made).getFloat("half"), 1.0f);
    }

    document.node(scripted).setFloat("half", 0.0f);
    std::filesystem::create_directories(folder_);
    const std::string file = (folder_ / "outputs.curvy").u8string();
    ASSERT_TRUE(document.save(file)) << document.lastError();
    curvy::SketchDocument opened;
    ASSERT_TRUE(opened.load(file)) << opened.lastError();
    EXPECT_FLOAT_EQ(opened.node(output).getFloat("half"), 1.0f);
    EXPECT_FLOAT_EQ(opened.node(scripted).getFloat("half"), 0.0f);
}

TEST_F(RenderJobTest, threeFramesMatchTheOnScreenRenderAndLeaveThePlayheadAlone) {
    animate();
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef output = document.ensureOutputNode(pattern());
    document.node(output).setFloat("half", 0.0f);   // compared to 1e-5, finer than 16-bit floats
    document.node(output).setFloat("start", 0.0f);
    document.node(output).setFloat("end", 2.0f);
    renderNode().setFloat("outputScale", 2.0f);
    document.setTime(5.0 / document.frameRate());

    curvy::RenderJob job(document, output.id);
    ASSERT_EQ(job.frames().size(), 3u);
    curvy::TaskProgress progress;
    const std::vector<std::string> written = job.run(&progress);
    ASSERT_EQ(written.size(), 3u);
    EXPECT_FLOAT_EQ(progress.fraction(), 1.0f);
    EXPECT_DOUBLE_EQ(document.time(), 5.0 / document.frameRate()) << "the render works on a copy";

    for (int frame = 0; frame < 3; ++frame) {
        EXPECT_EQ(written[std::size_t(frame)], frameFile(frame));
        const jitnodes::FloatImage file = jitnodes::ExrImage::read(frameFile(frame)).toFloatImage();
        const jitnodes::FloatImage screen = onScreen(frame, 2.0);
        ASSERT_EQ(file.width, 80);
        ASSERT_EQ(file.height, 60);
        ASSERT_EQ(file.rgba.size(), screen.rgba.size());
        float worst = 0.0f;
        for (std::size_t i = 0; i < file.rgba.size(); ++i) {
            worst = (std::max)(worst, std::fabs(file.rgba[i] - screen.rgba[i]));
        }
        EXPECT_LT(worst, 1e-5f) << "frame " << frame;
    }
    const jitnodes::FloatImage first = jitnodes::ExrImage::read(frameFile(0)).toFloatImage();
    const jitnodes::FloatImage last = jitnodes::ExrImage::read(frameFile(2)).toFloatImage();
    // Green tells the red circle (0) from the white page (1): the circle starts at x 16 px and is 40 px further on two frames later.
    const std::size_t start = (std::size_t(30) * 80 + 16) * 4 + 1, end = (std::size_t(30) * 80 + 56) * 4 + 1;
    EXPECT_LT(first.rgba[start], 0.1f);
    EXPECT_GT(first.rgba[end], 0.9f);
    EXPECT_GT(last.rgba[start], 0.9f);
    EXPECT_LT(last.rgba[end], 0.1f);
}

TEST_F(RenderJobTest, aNamedArtboardIsRenderedAndItsKeysMoveTheCamera) {
    curvy::SketchDocument& document = window().document();
    document.addCircle(document.addLayer(), 108.0f, 15.0f, 6.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const curvy::NodeRef camera = document.addArtboard(BLRect(100.0, 0.0, 32.0, 24.0), "Shot B");
    document.setTime(0.0);
    document.setGraphKey(camera, "x", 100.0f);
    document.setTime(2.0 / document.frameRate());
    document.setGraphKey(camera, "x", 80.0f);
    document.setTime(0.0);
    const curvy::NodeRef output = document.ensureOutputNode(pattern());
    document.node(output).setFloat("start", 0.0f);
    document.node(output).setFloat("end", 2.0f);
    const std::string own = renderNode().getString("source");

    curvy::RenderOverrides overrides;
    overrides.artboard = "Shot B";
    ASSERT_EQ(curvy::RenderJob(document, output.id, overrides).run().size(), 3u);
    EXPECT_EQ(renderNode().getString("source"), own) << "the override is the copy's";
    const jitnodes::FloatImage first = jitnodes::ExrImage::read(frameFile(0)).toFloatImage();
    const jitnodes::FloatImage last = jitnodes::ExrImage::read(frameFile(2)).toFloatImage();
    ASSERT_EQ(first.width, 32);
    ASSERT_EQ(first.height, 24);
    ASSERT_EQ(last.width, 32);
    // The camera goes 20 points left, so the still circle goes from x 8 to x 28 of the picture; green tells red (0) from white (1).
    const std::size_t left = (std::size_t(15) * 32 + 8) * 4 + 1, right = (std::size_t(15) * 32 + 28) * 4 + 1;
    EXPECT_LT(first.rgba[left], 0.1f);
    EXPECT_GT(first.rgba[right], 0.9f);
    EXPECT_GT(last.rgba[left], 0.9f);
    EXPECT_LT(last.rgba[right], 0.1f);

    overrides.artboard = "Nowhere";
    try {
        curvy::RenderJob refused(document, output.id, overrides);
        ADD_FAILURE() << "an artboard that is not there is refused";
    } catch (const std::exception& problem) {
        EXPECT_EQ(std::string(problem.what()), "there is no artboard named \"Nowhere\"");
    }
}

TEST_F(RenderJobTest, aCancelStopsBetweenFramesAndLeavesNoPartialFile) {
    animate();
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef output = document.ensureOutputNode(pattern());
    curvy::RenderJob job(document, output.id);
    curvy::TaskProgress progress;
    progress.cancel();
    EXPECT_TRUE(job.run(&progress).empty());
    EXPECT_FALSE(std::filesystem::exists(folder_) && !std::filesystem::is_empty(folder_));
}

TEST_F(RenderJobTest, aJobIsRefusedForANodeThatIsNotAnOutputOrABadRange) {
    animate();
    curvy::SketchDocument& document = window().document();
    EXPECT_THROW(curvy::RenderJob(document, document.rendererNode()), std::runtime_error);
    const curvy::NodeRef output = document.ensureOutputNode(pattern());
    document.node(output).setFloat("end", -1.0f);
    EXPECT_THROW(curvy::RenderJob(document, output.id), std::runtime_error);
    document.node(output).setFloat("end", 4.0f);
    document.node(output).setString("path", "");
    EXPECT_THROW(curvy::RenderJob(document, output.id), std::runtime_error);
}

TEST_F(RenderJobTest, theRendererDrawsThePageAtItsOutputScaleWithoutAView) {
    animate();
    renderNode().setFloat("outputScale", 1.5f);
    jitnodes::Network network(1);
    jitnodes::loadNetwork(network, window().document().graphToText());
    const jitnodes::ImageHandle picture = network.cookImage(window().document().rendererNode());
    ASSERT_TRUE(picture != nullptr);
    EXPECT_EQ(picture->drawnAt().width, 60);
    EXPECT_EQ(picture->drawnAt().height, 45);
}

namespace {

    // EX-33. A white 200 x 100 page seen by a camera at a pixel per point, with a black square at x 60 to 100, y 30 to 70 on a layer that is
    // there at frame 5 and moves 48 points a frame.
    class MotionBlurTest : public RenderJobTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Blur", 200.0f, 100.0f);
            folder_ = std::filesystem::temp_directory_path() / "curvyMotionBlurTest";
            std::filesystem::remove_all(folder_);
            moving_ = squareLayer(60.0f, 30.0f, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
            camera_ = document().addCamera(document().activeArtboard());
            output_ = document().ensureOutputNode(pattern());
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::NodeRef squareLayer(float x, float y, const newui::Color& fill) {
            curvy::SketchDocument::PathLook look;
            look.fill = fill;
            const curvy::NodeRef layer = document().addLayer();
            document().addShape(layer, "rect", {{"x", x}, {"y", y}, {"width", 40.0f}, {"height", 40.0f}}, look);
            return layer;
        }
        void drive(const curvy::NodeRef& layer, const std::string& expression) {
            const curvy::NodeRef xform = window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, layer);
            ASSERT_TRUE(xform.valid());
            ASSERT_EQ(document().setGraphExpression(xform, "tx", expression), "");
        }
        void shutter(double angle, double phase = 0.0, int samples = 8, bool on = true) {
            curvy::CameraShutter shutter;
            shutter.on = on;
            shutter.angle = angle;
            shutter.phase = phase;
            shutter.samples = samples;
            document().setCameraShutter(camera_, shutter);
        }
        jitnodes::FloatImage frame(int number, curvy::RenderOverrides overrides = {}) {
            overrides.start = number;
            overrides.end = number;
            EXPECT_EQ(curvy::RenderJob(document(), output_.id, overrides).run().size(), 1u);
            return jitnodes::ExrImage::read(frameFile(number)).toFloatImage().asLinear();
        }
        static float at(const jitnodes::FloatImage& image, int x, int y) {
            return image.rgba[(std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4u + 1u];
        }
        // The pixels of a row that are not the page's white: the first, the one after the last, and how much black there is in all.
        struct Dark {
            int from = 1000, to = -1;
            double total = 0.0;
        };
        static Dark darkOf(const jitnodes::FloatImage& image, int y) {
            Dark dark;
            for (int x = 0; x < image.width; ++x) {
                const float black = 1.0f - at(image, x, y);
                if (black > 0.01f) {
                    dark.from = (std::min)(dark.from, x);
                    dark.to = x + 1;
                    dark.total += double(black);
                }
            }
            return dark;
        }
        static float furthest(const jitnodes::FloatImage& a, const jitnodes::FloatImage& b) {
            float most = a.rgba.size() == b.rgba.size() ? 0.0f : 1000.0f;
            for (std::size_t i = 0; most < 1000.0f && i < a.rgba.size(); ++i) {
                most = (std::max)(most, std::fabs(a.rgba[i] - b.rgba[i]));
            }
            return most;
        }
        curvy::motionblur::Exposure expose(int number, const curvy::motionblur::Progress& progress = {}) {
            const std::unique_ptr<jitnodes::Network> copy = curvy::copyGraphOf(document());
            const double time = double(number) / copy->fps();
            copy->setTime(time);
            curvy::motionblur::Shot shot;
            shot.render = document().rendererNode();
            shot.camera = camera_.id;
            shot.width = 200;
            shot.height = 100;
            const curvy::motionblur::Exposure made = curvy::motionblur::expose(*copy, shot, document().camera(camera_).shutter, progress);
            EXPECT_DOUBLE_EQ(copy->time(), time);
            return made;
        }

        curvy::NodeRef moving_, camera_, output_;
    };

    const char* const kMove = "(frame - 5) * 48";

}

TEST_F(MotionBlurTest, theTimesAreSpreadEvenlyOverTheOpenShutter) {
    curvy::CameraShutter shutter;
    shutter.samples = 4;
    const std::vector<double> centred = curvy::motionblur::timesOf(shutter, 1.0, 10.0);   // open for a twentieth of a second
    ASSERT_EQ(centred.size(), 4u);
    EXPECT_NEAR(centred.front(), 1.0 - 0.01875, 1e-12);
    EXPECT_NEAR(centred.back(), 1.0 + 0.01875, 1e-12);
    shutter.phase = 0.5;
    EXPECT_NEAR(curvy::motionblur::timesOf(shutter, 1.0, 10.0).front(), 1.0 + 0.00625, 1e-12);
    shutter.phase = 0.0;
    shutter.angle = 360.0;
    const double last = curvy::motionblur::timesOf(shutter, 1.0, 10.0).back(), next = curvy::motionblur::timesOf(shutter, 1.1, 10.0).front();
    EXPECT_NEAR(next - last, 0.025, 1e-12) << "a whole frame joins the next one without a gap or an overlap";
}

TEST_F(MotionBlurTest, aSquareSmearsByItsSpeedTimesTheOpenShutterAndThePhaseMovesIt) {
    drive(moving_, kMove);
    const Dark sharp = darkOf(frame(5), 50);
    EXPECT_EQ(sharp.from, 60);
    EXPECT_EQ(sharp.to, 100);

    // Half a frame open: 24 points. The 8 samples stand 3 points apart, so the first and the last lie 21 apart, a step less than the smear.
    shutter(180.0);
    const Dark half = darkOf(frame(5), 50);
    EXPECT_NEAR(half.to - half.from - 40 + 3, 24, 1);
    EXPECT_NEAR(half.from, 49, 1);
    EXPECT_NEAR(half.total, 40.0, 0.6) << "spread out, not more or less of it; a pixel half covered by an edge is drawn in sRGB";
    shutter(360.0);
    const Dark whole = darkOf(frame(5), 50);
    EXPECT_NEAR(whole.to - whole.from - 40 + 6, 48, 1);
    shutter(90.0);
    const Dark quarter = darkOf(frame(5), 50);
    EXPECT_NEAR(quarter.to - quarter.from - 40 + 1.5, 12, 1.5);

    shutter(180.0, 0.5);
    const Dark later = darkOf(frame(5), 50);
    EXPECT_NEAR(later.from, half.from + 12, 1) << "opens at the frame";
    EXPECT_NEAR(later.to, half.to + 12, 1);
    shutter(180.0, -0.5);
    EXPECT_NEAR(darkOf(frame(5), 50).from, half.from - 12, 1) << "closes at the frame";
}

TEST_F(MotionBlurTest, theSamplesAreAveragedInLinearLightAndLightAboveWhiteStays) {
    drive(moving_, kMove);
    shutter(180.0);
    const jitnodes::FloatImage blurred = frame(5);
    // Left edges of the samples: 49.5, 52.5, 55.5, 58.5, 61.5 ...
    EXPECT_NEAR(at(blurred, 50, 50), 7.0f / 8.0f, 2e-3f);
    EXPECT_NEAR(at(blurred, 59, 50), 0.5f, 2e-3f) << "four white and four black: half the light";
    EXPECT_NEAR(at(blurred, 80, 50), 0.0f, 2e-3f);

    const curvy::NodeRef bright = squareLayer(60.0f, 30.0f, newui::Color(1.0f, 1.0f, 1.0f, 1.0f));
    document().setGraphParam(bright, "brightness", 2.0f);
    drive(bright, kMove);
    const jitnodes::FloatImage above = frame(5);
    EXPECT_NEAR(at(above, 80, 50), 4.0f, 0.01f);
    EXPECT_NEAR(at(above, 59, 50), 2.5f, 0.01f);
}

TEST_F(MotionBlurTest, whatDoesNotMoveIsDrawnOnceAndIsTheSamePicture) {
    const jitnodes::FloatImage plain = frame(5);
    shutter(180.0);
    EXPECT_LE(furthest(frame(5), plain), 1.0f / 255.0f);
    EXPECT_EQ(expose(5).drawn, 1);

    // It moves until frame 3 and stands still from then on, though its keys still make it follow the time.
    const curvy::NodeRef xform = window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, moving_);
    document().setTime(0.0);
    document().setGraphKey(xform, "tx", -40.0f);
    document().setTime(3.0 / document().frameRate());
    document().setGraphKey(xform, "tx", 0.0f);
    EXPECT_EQ(expose(5).drawn, 1);
    EXPECT_LE(furthest(frame(5), plain), 1.0f / 255.0f);
    EXPECT_EQ(expose(3).drawn, 5) << "four samples before it stops, and one for the rest";
    EXPECT_EQ(expose(1).drawn, 8);

    ASSERT_EQ(document().setGraphExpression(moving_, "opacity", "clamp((frame - 5) + 0.5, 0, 1)"), "");
    EXPECT_EQ(expose(5).drawn, 8) << "a fade is seen too";
}

TEST_F(MotionBlurTest, aClosedShutterIsNoMotionBlur) {
    drive(moving_, kMove);
    const jitnodes::FloatImage off = frame(5);
    shutter(0.0);
    EXPECT_EQ(furthest(frame(5), off), 0.0f);
    shutter(180.0, 0.0, 8, false);
    EXPECT_EQ(furthest(frame(5), off), 0.0f);
}

TEST_F(MotionBlurTest, aPanBlursEverythingAndAMovingObjectOnlyItself) {
    squareLayer(60.0f, -20.0f, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));   // a still one, seen in the rows 0 to 20
    drive(moving_, kMove);
    shutter(180.0);
    const jitnodes::FloatImage object = frame(5);
    const Dark still = darkOf(object, 10);
    EXPECT_EQ(still.from, 60);
    EXPECT_EQ(still.to, 100);
    EXPECT_NEAR(darkOf(object, 50).to - darkOf(object, 50).from, 61, 1);

    drive(moving_, "");
    ASSERT_EQ(document().setGraphExpression(camera_, "x", "100 + (frame - 5) * 48"), "");
    const jitnodes::FloatImage pan = frame(5);
    for (const int row : {10, 50}) {
        EXPECT_NEAR(darkOf(pan, row).to - darkOf(pan, row).from, 61, 1) << "row " << row;
    }
}

TEST_F(MotionBlurTest, theLightsAreThoseOfTheMiddleSample) {
    curvy::Light light;
    light.x = 100.0;
    light.y = 50.0;
    document().addLight(moving_, light);
    drive(moving_, kMove);
    shutter(180.0);
    const jitnodes::ImageHandle picture = expose(5).picture;
    ASSERT_NE(picture, nullptr);
    ASSERT_EQ(picture->lights().size(), 1u);
    EXPECT_NEAR(picture->lights().front().x, 101.5f / 200.0f, 1e-4f) << "the fifth of eight, 1.5 points past the frame's place";
}

TEST_F(MotionBlurTest, theDocumentIsLeftAloneAndItStopsBetweenSamples) {
    drive(moving_, kMove);
    shutter(180.0);
    document().setTime(7.0 / document().frameRate());
    const std::size_t depth = document().undoStack().depth();
    const std::uint64_t edits = document().editCount();
    frame(5);
    EXPECT_DOUBLE_EQ(document().time(), 7.0 / document().frameRate());
    EXPECT_EQ(document().undoStack().depth(), depth);
    EXPECT_EQ(document().editCount(), edits);

    int asked = 0;
    const curvy::motionblur::Exposure stopped = expose(5, [&asked](int, int total) {
        EXPECT_EQ(total, 8);
        return ++asked < 4;
    });
    EXPECT_EQ(stopped.picture, nullptr);
    EXPECT_EQ(asked, 4);
}

TEST_F(MotionBlurTest, theShutterIsAnUndoStepIsSavedAndRefusesWhatMakesNoSense) {
    const std::size_t depth = document().undoStack().depth();
    shutter(270.0, 0.25, 12);
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    shutter(270.0, 0.25, 12);
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    const curvy::CameraShutter good = document().camera(camera_).shutter;
    EXPECT_TRUE(good.blurs());
    EXPECT_EQ(good.samples, 12);
    EXPECT_THROW(shutter(361.0), std::runtime_error);
    EXPECT_THROW(shutter(-1.0), std::runtime_error);
    EXPECT_THROW(shutter(180.0, 0.6), std::runtime_error);
    EXPECT_THROW(shutter(180.0, std::nan("")), std::runtime_error);
    EXPECT_THROW(shutter(180.0, 0.0, 1), std::runtime_error);
    EXPECT_THROW(shutter(180.0, 0.0, 65), std::runtime_error);

    std::filesystem::create_directories(folder_);
    const std::string file = (folder_ / "shutter.curvy").u8string();
    ASSERT_TRUE(document().save(file));
    curvy::SketchDocument loaded;
    ASSERT_TRUE(loaded.load(file)) << loaded.lastError();
    EXPECT_EQ(loaded.camera(loaded.activeCamera()).shutter, good);
    document().undoStack().undo();
    EXPECT_FALSE(document().camera(camera_).shutter.on);
}
