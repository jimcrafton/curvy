#include "testsupport.h"

#include "curvy/app/curvycli.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

    std::string fileText(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    class CurvyCliTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Shot", 40.0f, 30.0f);
            folder_ = std::filesystem::temp_directory_path() / "curvyCliTest";
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
        }

        void TearDown() override {
            std::error_code ignored;
            std::filesystem::remove_all(folder_, ignored);
            WorkspaceTest::TearDown();
        }

        // A red circle on a layer, the layer keyed to move 10 points a frame from frame 0 to frame 2, saved as shot.curvy.
        std::string saveAnimated(bool withOutput) {
            curvy::SketchDocument& document = window().document();
            const curvy::NodeRef layer = document.addLayer();
            document.addCircle(layer, 8.0f, 15.0f, 6.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            const curvy::NodeRef xform = window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, layer);
            EXPECT_TRUE(xform.valid());
            document.setTime(0.0);
            document.setGraphKey(xform, "tx", 0.0f);
            document.setTime(2.0 / document.frameRate());
            document.setGraphKey(xform, "tx", 20.0f);
            document.setTime(0.0);
            if (withOutput) {
                const curvy::NodeRef output = document.ensureOutputNode(path("own.$F4.exr"));
                document.node(output).setFloat("start", 0.0f);
                document.node(output).setFloat("end", 1.0f);
            }
            const std::string file = path("shot.curvy");
            EXPECT_TRUE(document.save(file));
            return file;
        }

        std::string path(const std::string& name) const { return (folder_ / name).u8string(); }

        static std::string frameName(const std::string& stem, int frame) {
            char name[64];
            std::snprintf(name, sizeof(name), "%s.%04d.exr", stem.c_str(), frame);
            return name;
        }

        curvy::CliExit run(const std::vector<std::string>& args) {
            curvy::CliOptions options;
            std::string error;
            if (!curvy::parseCliOptions(args, options, error)) {
                ADD_FAILURE() << error;
                return curvy::CliExit::usage;
            }
            out_.str({});
            err_.str({});
            return curvy::runCli(options, out_, err_);
        }

        std::filesystem::path folder_;
        std::ostringstream out_;
        std::ostringstream err_;
    };

}

TEST(CurvyCliOptions, aRangeIsStartEndAndStepOrOneFrame) {
    curvy::RenderOverrides overrides;
    ASSERT_TRUE(curvy::parseFrameRange("3:10:2", overrides));
    EXPECT_EQ(*overrides.start, 3);
    EXPECT_EQ(*overrides.end, 10);
    EXPECT_EQ(*overrides.step, 2);
    ASSERT_TRUE(curvy::parseFrameRange("7", overrides));
    EXPECT_EQ(*overrides.start, 7);
    EXPECT_EQ(*overrides.end, 7);
    EXPECT_EQ(*overrides.step, 1);
    for (const char* bad : {"", "a:b", "5:2", "0:4:0", "1:2:3:4", "1:", "1.5:3"}) {
        EXPECT_FALSE(curvy::parseFrameRange(bad, overrides)) << bad;
    }
}

TEST(CurvyCliOptions, theCommandLineIsParsedAndMistakesAreRefused) {
    curvy::CliOptions options;
    std::string error;
    ASSERT_TRUE(curvy::parseCliOptions({"doc.curvy", "--node", "beauty", "--range", "0:48", "--out", "x.$F4.exr", "--quiet"}, options, error));
    EXPECT_EQ(options.documentPath, "doc.curvy");
    EXPECT_EQ(options.nodeName, "beauty");
    EXPECT_EQ(*options.overrides.end, 48);
    EXPECT_EQ(*options.overrides.path, "x.$F4.exr");
    EXPECT_TRUE(options.quiet);

    const std::vector<std::vector<std::string>> bad = {{}, {"a.curvy", "b.curvy"}, {"a.curvy", "--range"}, {"a.curvy", "--range", "9:1"},
                                                       {"a.curvy", "--frobnicate"}, {"a.curvy", "--out", ""},
                                                       {"a.curvy", "--open", "b.curvy"}, {"a.curvy", "--export", ""},
                                                       {"a.curvy", "--export", "a.svg", "--range", "1"}, {"a.curvy", "--format", "svg"}, {"a.curvy", "--strict"},
                                                       {"a.curvy", "--artboard", ""}, {"a.curvy", "--export", "a.svg", "--artboard", "Back"},
                                                       {"a.curvy", "--camera", ""}, {"a.curvy", "--export", "a.svg", "--camera", "Shot"},
                                                       {"a.curvy", "--camera", "Shot", "--artboard", "Back"},
                                                       {"a.curvy", "--export", "a.svg", "--option", "precision"},
                                                       {"a.curvy", "--samples", "1"}, {"a.curvy", "--samples", "65"}, {"a.curvy", "--samples", "few"},
                                                       {"a.curvy", "--samples"}, {"a.curvy", "--samples", "4", "--no-motion-blur"},
                                                       {"a.curvy", "--export", "a.svg", "--samples", "4"},
                                                       {"a.curvy", "--export", "a.svg", "--no-motion-blur"}};
    for (const auto& args : bad) {
        curvy::CliOptions refused;
        error.clear();
        EXPECT_FALSE(curvy::parseCliOptions(args, refused, error));
        EXPECT_FALSE(error.empty());
    }
    curvy::CliOptions help;
    EXPECT_TRUE(curvy::parseCliOptions({"--help"}, help, error));
    EXPECT_TRUE(help.help);
}

TEST(CurvyCliOptions, anExportNamesItsFormatAndOptionsAndHelpListsThem) {
    curvy::CliOptions options;
    std::string error;
    ASSERT_TRUE(curvy::parseCliOptions({"--open", "a.curvy", "--export", "b.svg", "--format", "svg", "--option", "precision=1", "--option", "x=a=b"},
                                       options, error)) << error;
    EXPECT_EQ(options.documentPath, "a.curvy");
    EXPECT_EQ(options.exportPath, "b.svg");
    EXPECT_EQ(options.exportFormat, "svg");
    ASSERT_EQ(options.exportOptions.size(), 2u);
    EXPECT_EQ(options.exportOptions[1], (std::pair<std::string, std::string>("x", "a=b")));
    const std::string usage = curvy::cliUsage();
    EXPECT_NE(usage.find("svg (SVG): read, export"), std::string::npos) << usage;
    EXPECT_NE(usage.find("precision=3"), std::string::npos) << usage;
}

TEST_F(CurvyCliTest, aDocumentIsExportedWithOptionsAndTheSvgOpensAgain) {
    const std::string file = saveAnimated(false);
    const std::string before = fileText(file);
    EXPECT_EQ(run({file, "--export", path("a.svg"), "--option", "frame=2", "--option", "structure=flat"}), curvy::CliExit::ok) << err_.str();
    EXPECT_NE(out_.str().find("exported "), std::string::npos);
    const std::string svg = fileText(folder_ / "a.svg");
    EXPECT_NE(svg.find("<path"), std::string::npos);
    EXPECT_EQ(svg.find("inkscape:groupmode"), std::string::npos) << "flat";
    EXPECT_EQ(fileText(file), before) << "the document file is left alone";

    EXPECT_EQ(run({path("a.svg"), "--export", path("b.out"), "--format", "svg", "--quiet"}), curvy::CliExit::ok) << err_.str();
    EXPECT_EQ(out_.str(), "");
    EXPECT_NE(fileText(folder_ / "b.out").find("<path"), std::string::npos);
}

TEST_F(CurvyCliTest, aStrictExportFailsWhenSomethingWouldBeAPicture) {
    const std::string sample = (std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "dnaWave.curvy").u8string();
    EXPECT_EQ(run({sample, "--export", path("a.svg"), "--strict"}), curvy::CliExit::renderFailed);
    EXPECT_NE(err_.str().find("splats, drawn as a picture"), std::string::npos) << err_.str();
    EXPECT_FALSE(std::filesystem::exists(folder_ / "a.svg"));
    EXPECT_EQ(run({sample, "--export", path("a.svg"), "--strict", "--option", "effects=omit"}), curvy::CliExit::ok) << err_.str();
    EXPECT_TRUE(std::filesystem::exists(folder_ / "a.svg"));
}

TEST_F(CurvyCliTest, aWrongExportIsRefusedBeforeAnythingIsWritten) {
    const std::string file = saveAnimated(false);
    EXPECT_EQ(run({file, "--export", path("a.xyz")}), curvy::CliExit::usage);
    EXPECT_EQ(run({file, "--export", path("a.svg"), "--format", "nope"}), curvy::CliExit::usage);
    EXPECT_EQ(run({file, "--export", path("a.svg"), "--option", "nope=1"}), curvy::CliExit::usage);
    EXPECT_NE(err_.str().find("has no option nope"), std::string::npos) << err_.str();
    EXPECT_EQ(run({file, "--export", path("a.svg"), "--option", "precision=lots"}), curvy::CliExit::usage);
    EXPECT_EQ(run({path("missing.svg"), "--export", path("a.svg")}), curvy::CliExit::cannotOpen);
    EXPECT_FALSE(std::filesystem::exists(folder_ / "a.svg"));
    EXPECT_EQ(run({file, "--export", path("no/such/a.svg")}), curvy::CliExit::renderFailed);
}

TEST_F(CurvyCliTest, theOutputNodeRendersItsOwnFramesAndTheFileIsLeftAlone) {
    const std::string file = saveAnimated(true);
    const std::string before = fileText(file);

    EXPECT_EQ(run({file}), curvy::CliExit::ok) << err_.str();
    EXPECT_TRUE(std::filesystem::exists(folder_ / frameName("own", 0)));
    EXPECT_TRUE(std::filesystem::exists(folder_ / frameName("own", 1)));
    EXPECT_FALSE(std::filesystem::exists(folder_ / frameName("own", 2)));
    EXPECT_NE(out_.str().find("rendered 2 frames"), std::string::npos) << out_.str();
    EXPECT_EQ(fileText(file), before);
}

TEST_F(CurvyCliTest, rangeAndOutOverrideTheNodeIncludingAKeyedEnd) {
    const std::string file = saveAnimated(false);
    {
        curvy::SketchDocument& document = window().document();
        const curvy::NodeRef output = document.ensureOutputNode(path("own.$F4.exr"));
        document.setTime(0.0);
        document.setGraphKey(output, "end", 1.0f);
        ASSERT_TRUE(document.save(file));
    }
    EXPECT_EQ(run({file, "--range", "0:2", "--out", path("cli.$F4.exr"), "--quiet"}), curvy::CliExit::ok) << err_.str();
    EXPECT_TRUE(out_.str().empty());
    for (int frame = 0; frame < 3; ++frame) {
        EXPECT_TRUE(std::filesystem::exists(folder_ / frameName("cli", frame))) << frame;
    }
    EXPECT_FALSE(std::filesystem::exists(folder_ / frameName("own", 0)));

    // The circle has moved 40 px (two frames at the default 1 px/pt) between the first and the last frame: green tells red (0) from white (1).
    const jitnodes::FloatImage first = jitnodes::ExrImage::read(path(frameName("cli", 0))).toFloatImage();
    const jitnodes::FloatImage last = jitnodes::ExrImage::read(path(frameName("cli", 2))).toFloatImage();
    ASSERT_EQ(first.width, 40);
    const std::size_t at = (std::size_t(15) * 40 + 8) * 4 + 1;
    EXPECT_LT(first.rgba[at], 0.1f);
    EXPECT_GT(last.rgba[at], 0.9f);
}

TEST_F(CurvyCliTest, aNamedCameraIsRenderedInsteadOfTheRenderNodesSource) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef back = document.addArtboard(BLRect(100.0, 0.0, 16.0, 12.0), "Back side");
    document.addCamera(document.activeArtboard(), "Wide");
    document.addCamera(back, "Close up");
    const std::string file = saveAnimated(false);
    const auto width = [&](const char* name) { return jitnodes::ExrImage::read(path(frameName(name, 0))).toFloatImage().width; };
    EXPECT_EQ(run({file, "--range", "0", "--out", path("auto.$F4.exr")}), curvy::CliExit::ok) << err_.str();
    EXPECT_EQ(width("auto"), 40);
    EXPECT_EQ(run({file, "--camera", "Close up", "--range", "0", "--out", path("near.$F4.exr")}), curvy::CliExit::ok) << err_.str();
    EXPECT_EQ(width("near"), 16);
    EXPECT_EQ(run({file, "--camera", "Nope", "--range", "0"}), curvy::CliExit::nothingToRender);
    EXPECT_NE(err_.str().find("there is no camera named \"Nope\""), std::string::npos) << err_.str();
}

TEST_F(CurvyCliTest, motionBlurIsLeftOutOrDrawnWithOtherSamples) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef camera = document.addCamera(document.activeArtboard());
    const std::string plain = saveAnimated(false);
    curvy::CameraShutter shutter;
    shutter.on = true;
    shutter.angle = 360.0;
    document.setCameraShutter(camera, shutter);
    const std::string blurred = path("blurred.curvy");
    ASSERT_TRUE(document.save(blurred));
    const auto pixels = [&](const std::string& file, const std::string& name, const std::vector<std::string>& more) {
        std::vector<std::string> args = {file, "--range", "1", "--quiet", "--out", path(name + ".$F4.exr")};
        args.insert(args.end(), more.begin(), more.end());
        EXPECT_EQ(run(args), curvy::CliExit::ok) << err_.str();
        return jitnodes::ExrImage::read(path(frameName(name, 1))).toFloatImage().rgba;
    };
    const std::vector<float> off = pixels(plain, "plain", {});
    const std::vector<float> eight = pixels(blurred, "eight", {});
    const std::vector<float> two = pixels(blurred, "two", {"--samples", "2"});
    EXPECT_NE(eight, off);
    EXPECT_NE(two, off);
    EXPECT_NE(two, eight);
    EXPECT_EQ(pixels(blurred, "none", {"--no-motion-blur"}), off);
    EXPECT_EQ(pixels(plain, "still", {"--samples", "2"}), off) << "it does not turn motion blur on";
}

TEST_F(CurvyCliTest, aNamedArtboardIsRenderedAndEachOneExported) {
    window().document().addArtboard(BLRect(100.0, 0.0, 16.0, 12.0), "Back side");
    const std::string file = saveAnimated(false);
    EXPECT_EQ(run({file, "--artboard", "Back side", "--range", "0", "--out", path("b.$F4.exr")}), curvy::CliExit::ok) << err_.str();
    const jitnodes::FloatImage picture = jitnodes::ExrImage::read(path(frameName("b", 0))).toFloatImage();
    EXPECT_EQ(picture.width, 16);
    EXPECT_EQ(picture.height, 12);
    EXPECT_EQ(run({file, "--artboard", "Nope", "--range", "0"}), curvy::CliExit::nothingToRender);
    EXPECT_NE(err_.str().find("there is no artboard named \"Nope\""), std::string::npos) << err_.str();

    EXPECT_EQ(run({file, "--export", path("s.svg"), "--option", "artboard=each", "--option", "fileName={artboard} of {doc}"}), curvy::CliExit::ok)
        << err_.str();
    EXPECT_TRUE(std::filesystem::exists(folder_ / "Artboard 1 of s.svg"));
    EXPECT_TRUE(std::filesystem::exists(folder_ / "Back side of s.svg"));
    EXPECT_NE(out_.str().find("Back side of s.svg"), std::string::npos) << out_.str();
    EXPECT_EQ(run({file, "--export", path("s.pdf"), "--option", "artboards=2"}), curvy::CliExit::ok) << err_.str();
    EXPECT_NE(fileText(folder_ / "s.pdf").find("[0 0 16 12]"), std::string::npos);
}

TEST_F(CurvyCliTest, aDocumentWithoutAnOutputNodeRendersBesideItsFile) {
    const std::string file = saveAnimated(false);
    EXPECT_EQ(run({file, "--range", "4"}), curvy::CliExit::ok) << err_.str();
    EXPECT_TRUE(std::filesystem::exists(folder_ / "render" / frameName("shot", 4)));
    EXPECT_EQ(curvy::RenderJob::defaultPath(file), (folder_ / "render" / "shot.$F4.exr").u8string());
}

TEST(CurvyCliOptions, theDefaultPathKeepsANonAsciiNameIntact) {
    const std::string folder = "C:/caf\xC3\xA9";
    const std::string file = folder + "/sc\xC3\xA8ne.curvy";
    EXPECT_EQ(std::filesystem::u8path(curvy::RenderJob::defaultPath(file)), std::filesystem::u8path(folder + "/render/sc\xC3\xA8ne.$F4.exr"));
}

TEST_F(CurvyCliTest, failuresHaveTheirOwnExitCodes) {
    EXPECT_EQ(run({path("missing.curvy")}), curvy::CliExit::cannotOpen);
    EXPECT_NE(err_.str().find("cannot open"), std::string::npos);

    const std::string file = saveAnimated(true);
    EXPECT_EQ(run({file, "--node", "nothere"}), curvy::CliExit::nothingToRender);
    EXPECT_NE(err_.str().find("nothere"), std::string::npos);

    const std::string renderer = window().document().network().node(window().document().rendererNode()).name();
    EXPECT_EQ(run({file, "--node", renderer}), curvy::CliExit::nothingToRender);
    EXPECT_NE(err_.str().find("not an image output node"), std::string::npos);
}
