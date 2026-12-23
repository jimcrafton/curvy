#include "testsupport.h"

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
            EXPECT_TRUE(renderer.renderAt(document.cook(curvy::NodeRef(source)), view, &document.network())->readFloatPixels(pixels));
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

TEST_F(RenderJobTest, threeFramesMatchTheOnScreenRenderAndLeaveThePlayheadAlone) {
    animate();
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef output = document.ensureOutputNode(pattern());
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
    const std::string own = renderNode().getString("artboard");

    curvy::RenderOverrides overrides;
    overrides.artboard = "Shot B";
    ASSERT_EQ(curvy::RenderJob(document, output.id, overrides).run().size(), 3u);
    EXPECT_EQ(renderNode().getString("artboard"), own) << "the override is the copy's";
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
