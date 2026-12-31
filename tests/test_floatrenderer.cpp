#include "curvy/app/curvycli.h"
#include "curvy/document/appearancenode.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/camerapicture.h"
#include "curvy/document/effectnodes.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/motionblur.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/textnode.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/dialogs/settingsdialogsession.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/previewpanel.h"
#include "rendererpair.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/exrFile.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::RenderPixels;
using curvy::Settings;
using curvy::SketchDocument;

namespace {

    // A white 200 x 120 page: a grey rectangle at (20, 20), 60 x 60, on a layer of its own, and room for more.
    class FloatRenderer : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Float", 200.0f, 120.0f);
            grey_ = document_.addLayer();
            shape_ = rect(grey_, 20.0f, 20.0f, newui::Color(0.5f, 0.4f, 0.3f, 1.0f));
        }

        NodeRef rect(const NodeRef& layer, float x, float y, const newui::Color& fill) {
            SketchDocument::PathLook look;
            look.fill = fill;
            return document_.addShape(layer, "rect", {{"x", x}, {"y", y}, {"width", 60.0f}, {"height", 60.0f}}, look);
        }
        void intensity(float stops, SketchDocument::LookKind kind = SketchDocument::LookKind::Fill) {
            document_.setShapeLook(shape_, kind, {{"intensity", stops}});
        }
        static std::array<float, 3> at(const jitnodes::FloatImage& image, int x, int y) {
            const float* px = image.rgba.data() + (std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4u;
            return {px[0], px[1], px[2]};
        }
        static std::uint32_t at(const jitnodes::Image& image, int x, int y) { return image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)]; }

        std::string rendered(const std::string& name, std::optional<RenderPixels> renderer = std::nullopt) {
            std::filesystem::create_directories(folder_);
            const NodeRef output = document_.ensureOutputNode((folder_ / "f.$F4.exr").u8string());
            document_.node(output).setFloat("half", 0.0f);
            curvy::RenderOverrides overrides;
            overrides.start = overrides.end = 1;
            overrides.path = (folder_ / name).u8string();
            overrides.renderer = renderer;
            return curvy::RenderJob(document_, output.id, overrides).run().at(0);
        }
        void TearDown() override {
            std::error_code ignored;
            std::filesystem::remove_all(folder_, ignored);
        }

        // Rounded and flat pixels agree everywhere but on outlines, which each renderer covers in its own way.
        void agree(const char* what, double mean = 0.25) {
            const rendererpair::Difference d = rendererpair::difference(document_, document_.imageDisplay().id);
            std::printf("[pair] %-44s %8zu px: inside %zu (worst %d), edges %zu (worst %d), mean %.4f\n", what, d.pixels, d.inside, d.worst, d.edges, d.worstEdge, d.mean);
            EXPECT_EQ(d.inside, 0u) << what << ": the worst is " << d.worst << " levels off";
            EXPECT_LT(d.mean, mean) << what;
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        std::filesystem::path folder_ = std::filesystem::temp_directory_path() / "curvyFloatRendererTest";
        NodeRef grey_, shape_;
    };

    class FloatRendererWorkspace : public curvytest::WorkspaceTest {};

}

TEST_F(FloatRenderer, theIntensityIsAnUndoStepIsSavedAndClampedInEightBits) {
    const jitnodes::Image before = rendererpair::bytes(rendererpair::drawn(document_, RenderPixels::Bits8));
    intensity(1.0f);
    const jitnodes::Image doubled = rendererpair::bytes(rendererpair::drawn(document_, RenderPixels::Bits8));
    for (int c = 0; c < 3; ++c) {
        const float light = jitnodes::FloatImage::srgbToLinear(float(rendererpair::channel(at(before, 50, 50), c)) / 255.0f) * 2.0f;
        EXPECT_NEAR(rendererpair::channel(at(doubled, 50, 50), c), jitnodes::FloatImage::linearToSrgb(light) * 255.0f, 2.0f);
    }
    intensity(6.0f);
    EXPECT_EQ(at(rendererpair::bytes(rendererpair::drawn(document_, RenderPixels::Bits8)), 50, 50), 0xFFFFFFFFu);

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyIntensity.curvy";
    ASSERT_TRUE(document_.save(file.u8string()));
    SketchDocument& loaded = *owner_.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file.u8string()));
    std::filesystem::remove(file);
    const NodeRef again = loaded.itemsOf(loaded.childrenOf().at(0)).at(0);
    EXPECT_FLOAT_EQ(loaded.shapeLook(again, SketchDocument::LookKind::Fill)->at("intensity"), 6.0f);

    document_.undoStack().undo();
    EXPECT_FLOAT_EQ(document_.shapeLook(shape_, SketchDocument::LookKind::Fill)->at("intensity"), 1.0f);
}

TEST_F(FloatRenderer, onlyLooksWithAnIntensityPutItOnTheGeometry) {
    const auto stamped = [&] { return document_.artwork()->hasAttrib(jitnodes::AttribClass::primitive, "fill.intensity"); };
    EXPECT_FALSE(stamped());
    intensity(2.0f);
    EXPECT_TRUE(stamped());
}

TEST_F(FloatRenderer, anExportedColourIsAsBrightAsTheEightBitPicture) {
    const auto svg = [&] {
        curvy::TaskProgress progress;
        std::string text;
        document_.runLocked([&](const SketchDocument& locked) {
            const curvy::IoResult result = curvy::SvgFormat().write(locked, curvy::FormatOptions(), text, progress);
            EXPECT_TRUE(result.ok) << result.problem;
        });
        return text;
    };
    EXPECT_NE(svg().find("#80664d"), std::string::npos);
    intensity(6.0f);
    EXPECT_NE(svg().find("fill=\"#ffffff\""), std::string::npos);
}

TEST_F(FloatRenderer, theChoiceIsSavedAndGoesWithTheProxyRenderer) {
    const NodeRef render(document_.rendererNode());
    EXPECT_FLOAT_EQ(document_.node(render).getFloat("renderer"), 1.0f);
    document_.setGraphParam(render, "renderer", 0.0f);
    EXPECT_EQ(rendererpair::renderNodeOf(document_).pixels(), RenderPixels::Bits8);
    document_.setRendererProxy(true);
    EXPECT_FLOAT_EQ(document_.node(NodeRef(document_.rendererNode())).getFloat("renderer"), 0.0f);
}

#ifdef NEWUI_BLEND2D_FLOAT

TEST_F(FloatRenderer, twoStopsAreFourTimesTheLightInAnExrAndClampInAPng) {
    const jitnodes::FloatImage plain = jitnodes::ExrImage::read(rendered("plain.exr")).toFloatImage();
    intensity(2.0f);
    const jitnodes::FloatImage lit = jitnodes::ExrImage::read(rendered("lit.exr")).toFloatImage();
    const std::array<float, 3> before = at(plain, 50, 50), after = at(lit, 50, 50), page = at(lit, 150, 50);
    const std::array<float, 3> encoded = {0.5f, 0.4f, 0.3f};
    for (std::size_t c = 0; c < 3; ++c) {
        EXPECT_NEAR(before[c], jitnodes::FloatImage::srgbToLinear(encoded[c]), 1e-5f) << "not rounded to 8 bits";
        EXPECT_NEAR(after[c], before[c] * 4.0f, 1e-4f);
        EXPECT_NEAR(page[c], 1.0f, 1e-5f);
    }
    intensity(4.0f);
    EXPECT_GT(at(jitnodes::ExrImage::read(rendered("bright.exr")).toFloatImage(), 50, 50)[0], 3.0f);
    EXPECT_LE(at(jitnodes::ExrImage::read(rendered("eight.exr", RenderPixels::Bits8)).toFloatImage(), 50, 50)[0], 1.0f);
    BLImage png;
    ASSERT_EQ(png.read_from_file(rendered("bright.png").c_str()), BL_SUCCESS);
    BLImageData data;
    ASSERT_EQ(png.get_data(&data), BL_SUCCESS);
    const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + 50 * data.stride);
    EXPECT_EQ(row[50] & 0xFFFFFFu, 0xFFFFFFu);
}

TEST_F(FloatRenderer, theCliDrawsWithTheRendererItIsTold) {
    intensity(4.0f);
    std::filesystem::create_directories(folder_);
    const std::string file = (folder_ / "lit.curvy").u8string();
    ASSERT_TRUE(document_.save(file)) << document_.lastError();
    for (const std::string& renderer : {"", "8bit", "float"}) {
        const std::string out = (folder_ / ("cli" + renderer + ".exr")).u8string();
        std::vector<std::string> arguments = {file, "--range", "1", "--out", out, "--quiet"};
        if (!renderer.empty()) {
            arguments.insert(arguments.end(), {"--renderer", renderer});
        }
        curvy::CliOptions options;
        std::string error;
        ASSERT_TRUE(curvy::parseCliOptions(arguments, options, error)) << error;
        std::ostringstream said, problems;
        ASSERT_EQ(curvy::runCli(options, said, problems), curvy::CliExit::ok) << problems.str();
        const float red = at(jitnodes::ExrImage::read(out).toFloatImage(), 50, 50)[0];
        if (renderer == "8bit") {
            EXPECT_LE(red, 1.0f);
        } else {
            EXPECT_GT(red, 3.0f) << renderer;
        }
    }
}

TEST_F(FloatRenderer, aStrokesIntensityAndAKeyedOneFollow) {
    document_.setShapeLook(shape_, SketchDocument::LookKind::Stroke, {{"r", 0.5f}, {"g", 0.5f}, {"b", 0.5f}, {"width", 8.0f}, {"intensity", 3.0f}});
    const float grey = jitnodes::FloatImage::srgbToLinear(0.5f);
    EXPECT_NEAR(at(rendererpair::light(rendererpair::drawn(document_, RenderPixels::Float)), 20, 50)[0], grey * 8.0f, 0.01f);
    NodeRef look;
    for (const jitnodes::NodeId id : document_.networkOf(shape_.scope).nodeIds()) {
        if (document_.networkOf(shape_.scope).node(id).typeName() == curvy::strokeNodeType) {
            look = NodeRef(shape_.scope, id);
        }
    }
    ASSERT_TRUE(look.valid());
    document_.setTime(0.0);
    document_.setGraphKey(look, "intensity", 0.0f);
    document_.setTime(1.0);
    document_.setGraphKey(look, "intensity", 2.0f);
    EXPECT_NEAR(at(rendererpair::light(rendererpair::drawn(document_, RenderPixels::Float)), 20, 50)[0], grey * 4.0f, 0.01f);
    document_.setTime(0.0);
    EXPECT_NEAR(at(rendererpair::light(rendererpair::drawn(document_, RenderPixels::Float)), 20, 50)[0], grey, 0.01f);
}

TEST_F(FloatRenderer, fadingAndBlendingObjectsLookTheSameInBoth) {
    const NodeRef over = document_.addLayer();
    rect(over, 50.0f, 40.0f, newui::Color(0.9f, 0.6f, 0.2f, 0.8f));
    document_.setGraphParam(over, "opacity", 0.6f);
    agree("opacity");
    for (int blend = 1; blend < int(curvy::blendmodes::names().size()); ++blend) {
        document_.setGraphParam(over, "blend", float(blend));
        agree(curvy::blendmodes::names()[std::size_t(blend)].c_str());
    }
}

TEST_F(FloatRenderer, aCamerasPlanesBlendAndBlurTheSameInBoth) {
    const NodeRef front = document_.addLayer(), back = document_.addLayer();
    rect(front, 50.0f, 40.0f, newui::Color(0.9f, 0.6f, 0.2f, 1.0f));
    rect(back, 110.0f, 10.0f, newui::Color(0.2f, 0.7f, 0.9f, 1.0f));
    document_.setGraphParam(front, "depth", -100.0f);
    document_.setGraphParam(back, "depth", 400.0f);
    document_.setGraphParam(front, "blend", float(int(std::find(curvy::blendmodes::names().begin(), curvy::blendmodes::names().end(), "Multiply") - curvy::blendmodes::names().begin())));
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    agree("camera");
    curvy::CameraHaze haze;
    haze.on = true;
    haze.start = 0.0;
    haze.density = 0.0004;
    document_.setCameraHaze(camera, haze);
    ASSERT_EQ(dynamic_cast<const curvy::BlendRenderResult*>(rendererpair::drawn(document_, RenderPixels::Float).get()), nullptr) << "plane by plane";
    agree("haze, Multiply on a plane");
    curvy::CameraFocus focus;
    focus.aperture = 20.0;
    document_.setCameraFocus(camera, focus);
    agree("out of focus");
    document_.setCameraFraming(camera, BLPoint(100.0, 60.0), 1.2, 15.0);
    agree("turned camera", 0.6);
}

TEST_F(FloatRenderer, aPlanesBrightnessTimesTheIntensityStaysAboveWhite) {
    document_.addCamera(document_.activeArtboard());
    document_.setGraphParam(grey_, "brightness", 1.0f);
    intensity(2.0f);
    const std::array<float, 3> lit = at(rendererpair::light(rendererpair::drawn(document_, RenderPixels::Float)), 50, 50);
    EXPECT_NEAR(lit[0], jitnodes::FloatImage::srgbToLinear(0.5f) * 8.0f, 0.01f);
}

TEST_F(FloatRenderer, theEffectsGetTheSamePictureFromBoth) {
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(grade, "exposure", -0.5f);
    document_.setGraphParam(document_.addImageEffect(curvy::vignetteNodeType), "amount", 0.5f);
    document_.addImageEffect(curvy::bloomNodeType);
    agree("effects");
}

TEST_F(FloatRenderer, motionBlurAveragesTheFloatPictures) {
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    intensity(2.0f);
    curvy::motionblur::Shot shot;
    shot.render = document_.rendererNode();
    shot.camera = camera.id;
    shot.width = 200;
    shot.height = 120;
    curvy::CameraShutter shutter;
    shutter.on = true;
    shutter.angle = 360.0;
    shutter.samples = 4;
    document_.setTime(0.0);
    document_.setGraphKey(camera, "zoom", 1.0f);
    document_.setTime(1.0);
    document_.setGraphKey(camera, "zoom", 2.0f);
    document_.setTime(0.5);
    const auto light = [&](RenderPixels pixels) {
        shot.pixels = pixels;
        const curvy::motionblur::Exposure exposure = curvy::motionblur::expose(document_.network(), shot, shutter);
        EXPECT_GT(exposure.drawn, 1);
        return at(rendererpair::light(exposure.picture), 50, 60)[0];
    };
    EXPECT_NEAR(light(RenderPixels::Float), jitnodes::FloatImage::srgbToLinear(0.5f) * 4.0f, 0.01f);
    EXPECT_NEAR(light(RenderPixels::Bits8), jitnodes::FloatImage::srgbToLinear(0.5f) * 4.0f, 0.02f);
}

TEST_F(FloatRenderer, theInstancesOfASymbolLookTheSameInBoth) {
    const NodeRef first = document_.makeSymbol({grey_.valid() ? document_.itemsOf(grey_).at(0) : NodeRef()}, "Square");
    const NodeRef symbol = document_.definitionOf(first);
    const NodeRef more = document_.addInstance(symbol, grey_, 90.0f, 10.0f);
    document_.setGraphParam(more, "opacity", 0.5f);
    agree("instances");
    document_.setShapeLook(document_.itemsOf(symbol).at(0), SketchDocument::LookKind::Fill, {{"intensity", 2.0f}});
    const jitnodes::FloatImage lit = rendererpair::light(rendererpair::drawn(document_, RenderPixels::Float));
    EXPECT_GT(*std::max_element(lit.rgba.begin(), lit.rgba.end()), 1.0f - 1e-4f);
    EXPECT_NEAR(at(lit, 50, 50)[0], jitnodes::FloatImage::srgbToLinear(0.5f) * 4.0f, 0.01f);
}

TEST_F(FloatRenderer, lettersOfATextLookTheSameInBoth) {
    SketchDocument::PathLook look;
    look.fill = newui::Color(0.1f, 0.2f, 0.6f, 1.0f);
    document_.addText(grey_, "Float 128", 10.0f, 100.0f, "", 30.0f, look, "");
    agree("text", 0.6);
}

TEST_F(FloatRenderer, theLightsAreCoveredAlike) {
    document_.addCamera(document_.activeArtboard());
    curvy::Light light;
    light.x = 80.0;   // on the edge of the rectangle: half covered
    light.y = 50.0;
    light.depth = 100.0;
    document_.addLight(document_.addLayer(), light);
    const auto cover = [&](RenderPixels pixels) { return rendererpair::drawn(document_, pixels)->lights().at(0).cover; };
    EXPECT_NEAR(cover(RenderPixels::Float), cover(RenderPixels::Bits8), 0.02f);
}

TEST_F(FloatRenderer, theCanvasStaysInEightBitsAndAPictureTooBigForFloatsSaysWhatToDo) {
    curvy::RenderNode& render = rendererpair::renderNodeOf(document_);
    jitnodes::RenderView view;
    view.width = 200;
    view.height = 120;
    render.setView(view);
    const auto canvas = std::dynamic_pointer_cast<const curvy::BlendRenderResult>(document_.network().cookImage(document_.rendererNode()));
    ASSERT_NE(canvas, nullptr);
    EXPECT_EQ(canvas->pixels(), RenderPixels::Bits8);
    view.width = view.height = 16384;
    try {
        render.renderAt(document_.artwork(), view, &document_.network(), 0, nullptr, RenderPixels::Float);
        FAIL() << "a 4 GB picture";
    } catch (const std::runtime_error& problem) {
        EXPECT_NE(std::string(problem.what()).find("choose the 8-bit renderer"), std::string::npos) << problem.what();
    }
}

TEST_F(FloatRenderer, theCameraPictureFollowsTheChoice) {
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    curvy::CameraPicture picture;
    picture.at(document_, camera, 200, 120, 0, true, RenderPixels::Float);
    EXPECT_TRUE(picture.holds(document_, camera, 200, 120, 0, true, RenderPixels::Float));
    EXPECT_FALSE(picture.holds(document_, camera, 200, 120));
}

class FloatRendererFiles : public ::testing::TestWithParam<const char*> {};

TEST_P(FloatRendererFiles, lookTheSameInBothRenderers) {
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path();
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    ASSERT_TRUE(document.load((root / GetParam()).u8string())) << document.lastError();
    const rendererpair::Difference d = rendererpair::difference(document);
    EXPECT_EQ(d.inside, 0u) << "the worst is " << d.worst << " levels off";
    EXPECT_LT(d.mean, 0.5);

    // Curves are flattened 20 times and strokes simplified 50 times finer in floats, which moves the pixels of an outline by up to a fifth of
    // their coverage. With both told to do it alike the outlines agree too.
    const auto painted = [&](BLFormat format) {
        BLImage image(int(document.pageWidth()), int(document.pageHeight()), format);
        BLContext ctx(image);
        BLApproximationOptions alike = bl_default_approximation_options;
        alike.flatten_tolerance = 0.01;
        ctx.set_approximation_options(alike);
        ctx.fill_all(BLRgba32(0xFFFFFFFFu));
        curvy::ArtworkPainter::paint(ctx, *document.artwork(), document.pageRect(), 0.0, 0.0, 1.0, curvy::ArtworkPainter::effectsOf(document.network()));
        ctx.end();
        return rendererpair::bytes(std::make_shared<curvy::BlendRenderResult>(jitnodes::RenderView(), image));
    };
    const jitnodes::Image floats = painted(BL_FORMAT_PRGB128F);
    const rendererpair::Difference same = rendererpair::compare(floats, painted(BL_FORMAT_PRGB32));
    std::printf("[pair] %-40s inside %zu, edges %zu (worst %d), mean %.4f; flattened alike: edges %zu (worst %d) of %zu\n", GetParam(), d.inside, d.edges,
                d.worstEdge, d.mean, same.edges, same.worstEdge, same.pixels);
    EXPECT_EQ(same.inside, 0u);
    EXPECT_LE(same.worstEdge, 5);
    EXPECT_LT(same.edges, same.pixels / 1000u);
}

INSTANTIATE_TEST_SUITE_P(Documents, FloatRendererFiles,
                         ::testing::Values("tests/data/largeDocument.curvy", "Resources/samples/1-strokecurvy.curvy", "Resources/samples/dnaWave.curvy",
                                           "Resources/samples/layersAndGroups.curvy", "Resources/samples/lots-o-shapes.curvy", "Resources/samples/nebula.curvy",
                                           "Resources/samples/perf1.curvy", "Resources/samples/perf2.curvy", "Resources/samples/randomjunk.curvy",
                                           "Resources/samples/timelineDemo.curvy"));

#else

TEST_F(FloatRenderer, withoutAFloatBlend2dEverythingIsDrawnInEightBits) {
    EXPECT_FALSE(curvy::RenderNode::drawsFloat());
    const auto drawn = std::dynamic_pointer_cast<const curvy::BlendRenderResult>(rendererpair::drawn(document_, RenderPixels::Float));
    ASSERT_NE(drawn, nullptr);
    EXPECT_EQ(drawn->pixels(), RenderPixels::Bits8);
    EXPECT_FALSE(drawn->holdsFloat());
    EXPECT_THROW(rendered("no.exr", RenderPixels::Float), std::runtime_error);
}

#endif

TEST_F(FloatRendererWorkspace, theSettingShowsOnlyWithAFloatRenderer) {
    newui::Dialog dialog;
    dialog.setName("settings");
    ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog));
    Settings working;
    curvy::settingsdialog::Session session(dialog.rootView(), working, [](const Settings&) {});
    session.wire([](newui::DialogResult) {});
    session.start();
    auto* list = dynamic_cast<newui::DropDownList*>(dialog.rootView().findView("viewRenderer"));
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(list->parent()->isVisible(), curvy::RenderNode::drawsFloat());
    EXPECT_EQ(list->selectedIndex(), std::optional<std::size_t>(1));
    list->setSelectedIndex(std::size_t(0));
    EXPECT_EQ(working.viewRenderer, Settings::ViewRenderer::Bits8);
}

TEST_F(FloatRendererWorkspace, theNodePanelShowsTheChoiceOnlyWithAFloatRenderer) {
    window().newDocument("Panel", 100.0f, 80.0f);
    SketchDocument& document = window().document();
    document.addCircle(document.addLayer(), 30.0f, 30.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    window().graph().selectionModel().set(NodeRef(document.rendererNode()));
    curvy::NodePanel& panel = window().nodePanel();
    bool shown = false;
    for (std::size_t i = 0; i < panel.paramCount(); ++i) {
        shown = shown || panel.paramCaption(i) == "renderer";
    }
    EXPECT_EQ(shown, curvy::RenderNode::drawsFloat());
}

TEST_F(FloatRendererWorkspace, theViewsAreInFloatOnlyWhenBothTheSettingAndTheRenderNodeSaySo) {
    const RenderPixels best = curvy::RenderNode::drawsFloat() ? RenderPixels::Float : RenderPixels::Bits8;
    window().newDocument("Views", 100.0f, 80.0f);
    SketchDocument& document = window().document();
    document.addCircle(document.addLayer(), 30.0f, 30.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const auto both = [&](RenderPixels wanted) {
        return window().canvas().cameraPixels() == wanted && window().previewPanel().view().pixels() == wanted;
    };
    EXPECT_TRUE(both(best)) << "no loop runs, so nothing is waited for";
    document.setGraphParam(NodeRef(document.rendererNode()), "renderer", 0.0f);
    EXPECT_TRUE(both(RenderPixels::Bits8));
    window().undo();
    EXPECT_TRUE(both(best));
}

#ifdef NEWUI_BLEND2D_FLOAT
TEST_F(FloatRendererWorkspace, theViewsAreInEightBitsWhileSomethingMovesAndInFloatOnceItStopped) {
    window().newDocument("Moving", 100.0f, 80.0f);
    SketchDocument& document = window().document();
    const NodeRef layer = document.addLayer();
    document.addCircle(layer, 30.0f, 30.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const auto pixels = [&] { return window().canvas().cameraPixels(); };
    RenderPixels scrubbing = RenderPixels::Float, still = RenderPixels::Bits8, drawing = RenderPixels::Float, drawn = RenderPixels::Bits8;
    curvytest::settleRunLoop();
    newui::RunLoop& loop = newui::RunLoop::current();
    const auto waitFor = [&](RenderPixels& got, const std::function<void()>& next) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        loop.postDelayed(std::chrono::milliseconds(20), [&, until, next] {
            if (pixels() != RenderPixels::Float && std::chrono::steady_clock::now() < until) {
                return false;
            }
            got = pixels();
            next();
            return true;
        });
    };
    loop.post([&] {
        document.setTime(0.5);
        scrubbing = pixels();
        waitFor(still, [&] {
            document.addCircle(layer, 60.0f, 30.0f, 10.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
            drawing = pixels();
            waitFor(drawn, [&] { loop.quit(); });
        });
    });
    loop.run();
    EXPECT_EQ(scrubbing, RenderPixels::Bits8);
    EXPECT_EQ(still, RenderPixels::Float);
    EXPECT_EQ(drawing, RenderPixels::Bits8);
    EXPECT_EQ(drawn, RenderPixels::Float);
}
#endif

TEST(CurvyCliRenderer, isEightBitOrFloatWhereThereIsOne) {
    curvy::CliOptions options;
    std::string error;
    ASSERT_TRUE(curvy::parseCliOptions({"a.curvy", "--renderer", "8bit"}, options, error)) << error;
    EXPECT_EQ(options.overrides.renderer, RenderPixels::Bits8);
    curvy::CliOptions floats;
    EXPECT_EQ(curvy::parseCliOptions({"a.curvy", "--renderer", "float"}, floats, error), curvy::RenderNode::drawsFloat());
    for (const std::vector<std::string>& bad : std::vector<std::vector<std::string>>{{"a.curvy", "--renderer"}, {"a.curvy", "--renderer", "16bit"},
                                                                                     {"a.curvy", "--export", "a.svg", "--renderer", "8bit"}}) {
        curvy::CliOptions refused;
        EXPECT_FALSE(curvy::parseCliOptions(bad, refused, error));
    }
}
