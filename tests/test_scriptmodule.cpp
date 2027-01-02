#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include "curvy/services/commandregistry.h"
#include "curvy/document/userassetlibrary.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/keymap.h"
#include "curvy/services/messagelog.h"
#include "curvy/services/ringset.h"
#include "curvy/services/scrubset.h"
#include "curvy/services/taskcenter.h"
#include "curvy/io/fileformat.h"
#include "curvy/document/perspectiverig.h"
#include "curvy/scripting/scriptmodule.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textlayout.h"
#include "curvy/document/timelinerows.h"

#include <gtest/gtest.h>
#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>
#include <jitnodes/graph/assetLibrary.h>
#include <pyPythonNode.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <vector>

namespace {

    curvy::ScriptResult runOn(curvy::SketchDocument& document, const std::string& code) {
        return curvytest::sharedConsole().run(code, &document);
    }

}

TEST(ScriptModule, symbols) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Symbols", 300.0f, 300.0f);
    const curvy::NodeRef layer = document.addLayer();
    document.addCircle(layer, 50, 50, 10, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    document.addCircle(layer, 80, 50, 10, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    auto result = runOn(document, "layer = doc.layers[0]\n"
                                  "star = doc.make_symbol(layer.items, name='Star')\n"
                                  "s = star.symbol\n"
                                  "print(star, s, doc.symbols == [s], len(s.items), len(layer.items), isinstance(star, curvy.Object))\n"
                                  "b = layer.add_instance(s, 100, 200)\n"
                                  "print(b, len(s.instances), b.symbol == s, b.params, b.overrides)");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Instance('Star') Symbol('Star') True 2 1 True\nInstance('Star') 2 True {} {}\n");
    result = runOn(document, "s = doc.symbols[0]\na, b = s.instances\n"
                             "s.expose(s.items[0], 'fill', name='Dot')\n"
                             "b.set('Dot', (0, 0, 1, 1))\n"
                             "print(s.exposed, a.params, a.overrides, b.overrides)\n"
                             "b.reset('Dot')\nprint(b.overrides)\n"
                             "try:\n    b.set('Nope', 1)\nexcept KeyError as e:\n    print(e)\n"
                             "try:\n    s.add_instance(s)\nexcept RuntimeError as e:\n    print(e)\n"
                             "s.unexpose('Dot')\nprint(s.exposed)\n"
                             "print(b.time_mode, b.offset, b.speed, b.frame, s.length)\n"
                             "b.time_mode = 'frame'\nb.offset = -3\nb.speed = 0.5\nb.frame = 7\ns.length = 12\n"
                             "print(b.time_mode, b.offset, b.speed, b.frame, s.length)\n"
                             "try:\n    b.time_mode = 'backwards'\nexcept ValueError as e:\n    print(e)\n"
                             "print(len(b.detach()), len(s.instances))\n"
                             "s.delete()\nprint(doc.symbols, len(doc.layers[0].items))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Dot'] {'Dot': (1.0, 0.0, 0.0, 1.0)} {} {'Dot': (0.0, 0.0, 1.0, 1.0)}\n{}\n\"the symbol exposes no 'Nope'\"\n"
                             "the symbol 'Star' cannot contain an instance of itself\n[]\n"
                             "loop 0.0 1.0 0.0 0.0\nframe -3.0 0.5 7.0 12.0\ntime_mode is 'loop', 'once' or 'frame'\n2 1\n[] 4\n");
}

TEST(ScriptModule, theSnapFlagsAreSharedWithTheEditorAndSnapPointFollowsThem) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Snap", 612.0f, 792.0f);
    EXPECT_FALSE(runOn(document, "doc.snap_options").ok) << "no editor settings in this run";
    EXPECT_TRUE(runOn(document, "doc.add_trace_item(curvy.TraceItem(100, 100, 200, 180))\nprint(doc.snap_point(103, 98)[2])").ok);

    curvy::SnapOptions editor;
    curvytest::sharedConsole().setSnapOptions(&editor);
    auto result = runOn(document,
                        "o = doc.snap_options\n"
                        "print(o.enabled, o.points, o.edges, o.crossings, o.guides, o.artboards, o.line_up, o.perspective)\n"
                        "o.points = False\n"
                        "doc.snap_options = o\n"
                        "print(doc.snap_point(103, 98)[2])\n"
                        "print(doc.snap_point(103, 98, 1.0, curvy.SnapOptions())[2])\n"
                        "o.enabled = False\n"
                        "doc.snap_options = o\n"
                        "print(doc.snap_point(103, 98)[2], doc.snap_options.enabled)");
    curvytest::sharedConsole().setSnapOptions(nullptr);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True True True True True True True True\nedge\ncorner\nnone False\n");
    EXPECT_FALSE(editor.enabled) << "the script wrote the editor's flags";
    EXPECT_FALSE(editor.points);
    EXPECT_TRUE(editor.edges);
}

TEST(ScriptModule, snapSaysWhatThePointerWouldSnapTo) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Snap", 612.0f, 792.0f);
    document.addPath(document.addLayer(), {{100, 100}, {200, 140}}, false, false, curvy::SketchDocument::PathLook());
    auto result = runOn(document,
                        "print(doc.snap(102, 101))\n"
                        "print(doc.snap(152, 121)[2], doc.snap(102, 101, kinds=['midpoint'])[2])\n"
                        "x, y, kind, lines = doc.snap(102, 250)\n"
                        "print(x, y, kind, lines)\n"
                        "o = curvy.SnapOptions()\n"
                        "print(o.artwork, o.smart_guides, o.locked_artwork)\n"
                        "o.smart_guides = False\n"
                        "print(doc.snap(102, 250, options=o)[2], doc.snap(103, 97, options=o, zoom=8)[2])\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(100.0, 100.0, 'anchor', [])\nmidpoint none\n100.0 250.0 align [(100.0, 140.0)]\nTrue True False\nnone none\n");
    EXPECT_FALSE(runOn(document, "doc.snap(0, 0, kinds=['corners'])").ok) << "no such kind";
    result = runOn(document,
                   "o = curvy.SnapOptions()\n"
                   "print(o.grid, o.grid_size, doc.snap(247, 352, options=o)[2])\n"
                   "o.grid = True\n"
                   "o.grid_size = 50\n"
                   "print(doc.snap(247, 352, options=o), doc.snap(247, 352, options=o, kinds=['guide'])[2])\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False 10.0 none\n(250.0, 350.0, 'grid', []) none\n");
    EXPECT_FALSE(runOn(document, "curvy.SnapOptions().grid_size = 0").ok);
}

TEST(ScriptModule, everySampleScriptRunsAndDrawsSomething) {
    const std::filesystem::path folder = std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "scripts";
    jitnodes::python::setPythonNodePolicy([](const jitnodes::Node&) { return true; });   // as after a Yes: a sample may draw with a Python node
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        // longRunning.py sleeps for 40 seconds on purpose (it is for trying the background run by hand).
        if (entry.path().extension() != ".py" || entry.path().filename() == "longRunning.py") {
            continue;
        }
        std::ifstream in(entry.path(), std::ios::binary);
        const std::string code((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        TestOwner scratch;
        auto& document = *scratch.make<curvy::SketchDocument>();
        document.newBlank("Sample", 612.0f, 792.0f);
        const std::size_t before = document.undoStack().depth();
        auto result = runOn(document, code);
        EXPECT_TRUE(result.ok) << entry.path().filename().string() << ": " << result.error;
        EXPECT_EQ(document.undoStack().depth(), before + 1) << entry.path().filename().string() << " is not one undo step";
        EXPECT_NE(document.artwork(), nullptr) << entry.path().filename().string();
        ++count;
    }
    jitnodes::python::setPythonNodePolicy(nullptr);
    EXPECT_GE(count, 4);
}

TEST(ScriptModule, pageSettings) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Page", 612.0f, 792.0f);
    auto result = runOn(document, "doc.ppi = 144\ndoc.page_color = (1, 0, 0, 1)\ndoc.color_mode = 'cmyk'\ndoc.name = 'Renamed'\n"
                                  "print(doc.ppi, doc.page_color, doc.color_mode, doc.name)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "144.0 (1.0, 0.0, 0.0, 1.0) cmyk Renamed\n");
    EXPECT_FLOAT_EQ(document.ppi(), 144.0f);
    EXPECT_EQ(document.colorMode(), curvy::ColorSpace::CMYK);
    EXPECT_FALSE(runOn(document, "doc.color_mode = 'lab'").ok);
}

TEST(ScriptModule, artboards) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Boards", 100.0f, 80.0f);
    const std::size_t depth = document.undoStack().depth();
    auto result = runOn(document, "a = doc.artboards[0]\nprint(a.name, a.rect, a.background, a.bleed, a == doc.active_artboard, len({a, doc.active_artboard}))\n"
                                  "b = doc.add_artboard(120, 0, 50, 60, 'Cover')\nb.rect = (130, 10, 40, 30)\nb.background = (1, 0, 0, 1)\nb.bleed = 9\n"
                                  "print(b, b.rect, b.background, b.bleed, b.node.name())\nb.name = 'Back cover'\n"
                                  "doc.reorder_artboards([b, a])\nprint([x.name for x in doc.artboards])\n"
                                  "doc.active_artboard = b\nprint(doc.page_width, doc.page_height, doc.page_color)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Artboard 1 (0.0, 0.0, 100.0, 80.0) (1.0, 1.0, 1.0, 1.0) 0.0 True 1\n"
                             "<curvy.Artboard 'Cover'> (130.0, 10.0, 40.0, 30.0) (1.0, 0.0, 0.0, 1.0) 9.0 Cover\n"
                             "['Back cover', 'Artboard 1']\n40.0 30.0 (1.0, 0.0, 0.0, 1.0)\n");
    EXPECT_EQ(document.undoStack().depth(), depth + 1) << "a run is one undo step";

    result = runOn(document, "b = doc.artboards[0]\ndoc.remove_artboard(b)\nprint(len(doc.artboards))\n"
                             "try:\n    b.rect\nexcept RuntimeError as e:\n    print(e)\n"
                             "try:\n    doc.remove_artboard(doc.artboards[0])\nexcept RuntimeError as e:\n    print(e)\n"
                             "try:\n    doc.reorder_artboards([])\nexcept ValueError as e:\n    print(e)\n"
                             "try:\n    doc.artboards[0].name = ' '\nexcept ValueError:\n    print('blank')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1\nthe artboard no longer exists\na document keeps at least one artboard\nthe new order must name every artboard once\nblank\n");
}

TEST(ScriptModule, imageDisplayIsTheEndOfTheEffects) {
    curvy::SketchDocument document;
    document.newBlank("Script", 100.0f, 100.0f);
    const curvy::NodeRef grade = document.addImageEffect("curvyGrade");
    const auto result = runOn(document, "a = doc.image_display\nprint(a.type_name())\ndoc.image_display = None\nprint(doc.image_display.type_name())\n"
                                        "doc.image_display = a\nprint(doc.image_display.id == a.id)");
    ASSERT_TRUE(result.ok) << result.output;
    EXPECT_NE(result.output.find("curvyGrade\ncurvyRender\nTrue"), std::string::npos) << result.output;
    EXPECT_EQ(document.imageDisplay(), grade);
}

TEST(ScriptModule, imageEffectsThroughTheGraph) {
    curvy::SketchDocument document;
    document.newBlank("Script", 100.0f, 100.0f);
    document.addLayer();
    const auto result = runOn(document, "end = doc.image_display\nend['highlightGain'] = 1.5\n"
                                        "for kind, name, value in (('curvyBloom', 'radius', 0.25), ('curvyFringe', 'amount', 0.01), ('curvyGrain', 'seed', 7)):\n"
                                        "    n = doc.add_node(kind)\n    n[name] = value\n    doc.connect(end, n)\n    end = n\n"
                                        "doc.image_display = end\nprint(doc.image_display.type_name(), end['seed'], end['size'] < 0.01)");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "curvyGrain 7.0 True\n");
    ASSERT_EQ(document.imageEffects().size(), 3u);
    EXPECT_TRUE(document.imageEffectsJoined());
    EXPECT_FLOAT_EQ(document.node(document.imageEffects().front()).getFloat("radius"), 0.25f);
}

TEST(ScriptModule, cameras) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Shots", 100.0f, 80.0f);
    document.addLayer();
    auto result = runOn(document, "print(doc.cameras, doc.active_camera, doc.render_source)\n"
                                  "c = doc.add_camera()\nprint(c, c.center, c.zoom, c.rotation, c.outside, c.output_size, c.artboard == doc.active_artboard)\n"
                                  "print([(round(x), round(y)) for x, y in c.frame])\n"
                                  "b = doc.add_artboard(120, 0, 50, 60, 'Cover')\nd = doc.add_camera(b, 'Close up')\n"
                                  "d.set_framing(center=(10, 20), zoom=2)\nd.rotation = 30\nd.outside = 'transparent'\n"
                                  "print(d.center, d.zoom, d.rotation, d.outside, d.artboard.name)\n"
                                  "print(doc.active_camera == c)\ndoc.active_camera = d\ndoc.render_source = b\n"
                                  "print(doc.active_camera.name, doc.render_source)\ndoc.render_source = c\nprint(doc.render_source)\ndoc.render_source = None\n"
                                  "print(doc.render_source, len({c, d, doc.active_camera}))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[] None None\n"
                             "<curvy.Camera 'Camera 1'> (50.0, 40.0) 1.0 0.0 background (100, 80) True\n"
                             "[(0, 0), (100, 0), (100, 80), (0, 80)]\n"
                             "(10.0, 20.0) 2.0 30.0 transparent Cover\nTrue\nClose up <curvy.Artboard 'Cover'>\n<curvy.Camera 'Camera 1'>\nNone 2\n");

    result = runOn(document, "c = doc.cameras[0]\nfor bad in (lambda: c.set_framing(zoom=0), lambda: setattr(c, 'outside', 'sky'), lambda: setattr(c, 'name', ' ')):\n"
                             "    try:\n        bad()\n    except ValueError as e:\n        print(e)\n"
                             "doc.remove_camera(c)\ntry:\n    c.zoom\nexcept RuntimeError as e:\n    print(e)\nprint(len(doc.cameras))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "a camera's zoom must be above 0\noutside is 'background', 'pasteboard' or 'transparent', not 'sky'\n"
                             "a name cannot be empty\nthe camera no longer exists\n1\n");

    result = runOn(document, "c = doc.cameras[0]\nlayer = doc.layers[0]\nprint(layer.depth, c.distance, c.focal_length)\n"
                             "layer.depth = -120.5\nc.distance = 800\nc.focal_length = 1200\nprint(layer.depth, c.distance, c.focal_length)\n"
                             "for bad in (lambda: setattr(c, 'distance', 0), lambda: setattr(layer, 'depth', float('nan'))):\n"
                             "    try:\n        bad()\n    except ValueError as e:\n        print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0.0 1000.0 1000.0\n-120.5 800.0 1200.0\na camera's distance and focal length must be at least 1\n"
                             "a depth is a finite number\n");

    result = runOn(document, "c = doc.cameras[0]\nlayer = doc.layers[0]\n"
                             "print(c.haze, [round(v, 2) for v in c.haze_colour], round(c.haze_density, 6), c.haze_start, c.haze_fill, layer.brightness)\n"
                             "c.haze = True\nc.haze_colour = (1, 0.5, 0, 0.3)\nc.haze_density = 0.25\nc.haze_start = 40\nc.haze_fill = True\nlayer.brightness = 1.5\n"
                             "print(c.haze, c.haze_colour, c.haze_density, c.haze_start, c.haze_fill, layer.brightness)\n"
                             "for bad in (lambda: setattr(c, 'haze_density', -1), lambda: setattr(c, 'haze_start', float('nan')),\n"
                             "            lambda: setattr(layer, 'brightness', float('inf'))):\n"
                             "    try:\n        bad()\n    except ValueError as e:\n        print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False [0.75, 0.82, 0.9, 1.0] 0.0005 1000.0 False 0.0\nTrue (1.0, 0.5, 0.0, 1.0) 0.25 40.0 True 1.5\n"
                             "a haze's density and start must be at least 0\na haze's density and start must be at least 0\n"
                             "a brightness is a finite number\n");

    result = runOn(document, "c = doc.cameras[0]\nprint(c.focus, c.aperture, c.blades, c.blade_rotation, c.blur_level)\n"
                             "c.focus = 1500\nc.aperture = 24\nc.blades = 6\nc.blade_rotation = 15\nc.blur_level = 80\n"
                             "print(c.focus, c.aperture, c.blades, c.blade_rotation, c.blur_level)\n"
                             "for bad in (lambda: setattr(c, 'aperture', -1), lambda: setattr(c, 'blades', 2), lambda: setattr(c, 'focus', float('inf'))):\n"
                             "    try:\n        bad()\n    except ValueError as e:\n        print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1000.0 0.0 0 0.0 100.0\n1500.0 24.0 6 15.0 80.0\na camera's focus, aperture and blur level must be at least 0\n"
                             "a camera's blades are 0 (round) or 3 to 12\na camera's focus values are finite numbers\n");

    result = runOn(document, "c = doc.cameras[0]\nprint(c.motion_blur, c.shutter, c.samples, c.phase)\n"
                             "c.motion_blur = True\nc.shutter = 90\nc.samples = 16\nc.phase = 0.5\n"
                             "print(c.motion_blur, c.shutter, c.samples, c.phase, c.node['shutter'])\n"
                             "for bad in (lambda: setattr(c, 'shutter', 400), lambda: setattr(c, 'samples', 1), lambda: setattr(c, 'phase', 1)):\n"
                             "    try:\n        bad()\n    except ValueError as e:\n        print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False 180.0 8 0.0\nTrue 90.0 16 0.5 90.0\na camera's shutter is an angle from 0 to 360 degrees\n"
                             "a camera's samples are 2 to 64\na camera's phase is -0.5 to 0.5\n");
}

TEST(ScriptModule, artboardsMoveDuplicateFitAndTurn) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Boards", 100.0f, 80.0f);
    document.addCircle(document.addLayer(), 50.0f, 40.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    auto result = runOn(document, "a = doc.artboards[0]\nprint(len(a.artwork))\na.move(10, 5)\nprint(a.rect, len(a.artwork))\n"
                                  "b = a.duplicate(200, 0)\nprint(b.name, b.rect, len(b.artwork), len(a.artwork))\n"
                                  "b.fit_to_art()\nprint(b.rect)\na.turn()\nprint(a.rect)\n"
                                  "a.move(0, 500, with_artwork=False)\nprint(len(a.artwork))\n"
                                  "try:\n    a.fit_to_art()\nexcept RuntimeError as e:\n    print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1\n(10.0, 5.0, 100.0, 80.0) 1\nArtboard 1 copy (210.0, 5.0, 100.0, 80.0) 1 1\n(240.0, 25.0, 40.0, 40.0)\n"
                             "(10.0, 5.0, 80.0, 100.0)\n0\nthere is no artwork on Artboard 1 to fit it to\n");
}

TEST(ScriptModule, theRendererCanBeSwitchedToTheProxyAndBack) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Proxy", 200.0f, 100.0f);
    EXPECT_FALSE(runOn(document, "doc.proxy_renderer = True").ok) << "no render node until there is a layer";
    auto result = runOn(document, "doc.add_layer('A')\nprint(doc.proxy_renderer)\ndoc.proxy_renderer = True\nprint(doc.proxy_renderer)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False\nTrue\n");
    EXPECT_TRUE(document.rendererIsProxy());
    result = runOn(document, "doc.proxy_renderer = False\nprint(doc.proxy_renderer, doc.page_width)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False 200.0\n");
}

TEST(ScriptModule, theUiTextSizeIsReadAndSetByName) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Text", 100.0f, 100.0f);
    newui::FontManager::setUiScale(1.0f);
    auto result = runOn(document, "print(curvy.ui_text_size())\ncurvy.set_ui_text_size('large')\nprint(curvy.ui_text_size())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "medium\nlarge\n");
    EXPECT_FLOAT_EQ(newui::FontManager::uiScale(), 1.15f);
    result = runOn(document, "curvy.set_ui_text_size('huge')");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("ValueError"), std::string::npos) << result.error;
    newui::FontManager::setUiScale(1.0f);
}

TEST(ScriptModule, documentUnits) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Units", 612.0f, 792.0f);
    auto result = runOn(document, "print(doc.unit, doc.angle_unit)\ndoc.unit = 'mm'\ndoc.angle_unit = 'rad'\n"
                                  "print(curvy.to_points(1, 'in'), curvy.from_points(72, 'in'), curvy.to_points(10, 'px', 144))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "px deg\n72.0 1.0 5.0\n");
    EXPECT_EQ(document.units().length, curvy::LengthUnit::Millimeters);
    EXPECT_EQ(document.units().angle, curvy::AngleUnit::Radians);
    EXPECT_FALSE(runOn(document, "doc.unit = 'furlong'").ok);
    EXPECT_FALSE(runOn(document, "doc.angle_unit = 'grad'").ok);
}

TEST(ScriptModule, guides) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Guides", 100.0f, 100.0f);
    auto result = runOn(document,
                        "i = doc.add_guide(True, 12.5)\n"
                        "doc.add_guide(False, 30)\n"
                        "doc.move_guide(i, 20)\n"
                        "print(len(doc.guides), doc.guides[0].vertical, doc.guides[0].position, doc.guides[1])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "2 True 20.0 Guide(horizontal, 30.000000)\n");
    ASSERT_EQ(document.guides().size(), 2u);

    result = runOn(document, "doc.guides_locked = True\ndoc.move_guide(0, 1)");
    EXPECT_FALSE(result.ok) << "a locked guide cannot be moved";
    EXPECT_EQ(document.guides()[0].position, 20.0);
    result = runOn(document, "doc.guides_locked = False\nprint(doc.clear_guides(), doc.clear_guides(), doc.guides_visible)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True False False\n");
    EXPECT_TRUE(runOn(document, "doc.guides_visible = True").ok);
    EXPECT_TRUE(document.guidesVisible());
    EXPECT_FALSE(runOn(document, "doc.remove_guide(3)").ok);
}

TEST(ScriptModule, perspectiveRig) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 100.0f, 100.0f);
    auto result = runOn(document,
                        "print(doc.horizon, doc.vanishing_points)\n"
                        "a = doc.add_vanishing_point(80, 30)\n"
                        "b = doc.add_vanishing_point(-20, 55)\n"
                        "doc.add_vanishing_point(40, 300)\n"
                        "print(a, b, doc.horizon, doc.vanishing_points)\n"
                        "doc.set_vanishing_point(1, -20, 10)\n"
                        "print(doc.horizon)\n"
                        "doc.remove_vanishing_point(2)\n"
                        "print(len(doc.vanishing_points), doc.clear_perspective(), doc.clear_perspective())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "None []\n0 1 30.0 [(80.0, 30.0), (-20.0, 30.0), (40.0, 300.0)]\n10.0\n2 True False\n");
    EXPECT_FALSE(runOn(document, "[doc.add_vanishing_point(i, i) for i in range(4)]").ok) << "a fourth point is refused";
}

TEST(ScriptModule, perspectiveSetupAndGuideStyle) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 612.0f, 792.0f);
    auto result = runOn(document,
                        "print(doc.perspective_style, doc.perspective_active)\n"
                        "doc.setup_perspective(3, 1, 300, 400)\n"
                        "print(len(doc.vanishing_points), doc.perspective_active)\n"
                        "doc.perspective_style = 'cone'\n"
                        "doc.perspective_active = 2\n"
                        "print(doc.perspective_style, doc.perspective_active)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "active 0\n3 0\ncone 2\n");
    EXPECT_EQ(curvy::PerspectiveRig::GuideStyle::Cone, document.trace().perspective().guideStyle());
    EXPECT_FALSE(runOn(document, "doc.perspective_style = 'sparkly'").ok);
    EXPECT_FALSE(runOn(document, "doc.setup_perspective(4, 1, 0, 0)").ok);
    EXPECT_FALSE(runOn(document, "doc.perspective_active = 9").ok);
}

TEST(ScriptModule, traceLayer) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 100.0f, 100.0f);
    auto result = runOn(document,
                        "i = doc.add_trace_item(curvy.TraceItem(50, 60, 10, 20))\n"
                        "doc.set_trace_item(i, curvy.TraceItem(0, 0, 30, 40))\n"
                        "t = doc.trace_items[0]\n"
                        "print(len(doc.trace_items), t.kind, t.x, t.width, t.height, doc.trace_visible)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1 rect 0.0 30.0 40.0 True\n");
    ASSERT_EQ(document.trace().items().size(), 1u);

    EXPECT_FALSE(runOn(document, "doc.add_trace_item(curvy.TraceItem(5, 5, 5, 9))").ok) << "no width is not a shape";
    result = runOn(document,
                   "doc.add_trace_item(curvy.TraceItem(50, 50, 60, 60))\n"
                   "doc.move_trace_items([0, 1], 5, -5)\n"
                   "print(doc.trace_items[0].x, doc.trace_items[1].y)\n"
                   "doc.remove_trace_items([0, 1])\n"
                   "print(len(doc.trace_items))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "5.0 45.0\n0\n");
    EXPECT_FALSE(runOn(document, "doc.move_trace_items([3], 1, 1)").ok) << "a bad index is refused";
    result = runOn(document,
                   "doc.add_trace_item(curvy.TraceItem(100, 100, 200, 180))\n"
                   "print(doc.snap_point(103, 98))\n"
                   "print(doc.snap_point(150, 104)[2], doc.snap_point(130, 104)[2], doc.snap_point(500, 500))\n"
                   "print(doc.snap_point(106, 103, 8)[2])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(100.0, 100.0, 'corner')\nmidpoint edge (500.0, 500.0, 'none')\nnone\n");
    EXPECT_TRUE(runOn(document, "doc.set_trace_item(0, curvy.TraceItem(0, 0, 30, 40))").ok);
    result = runOn(document,
                   "doc.add_trace_item(curvy.TraceItem.line(15, -20, 15, 60))\n"
                   "l = doc.trace_items[1]\n"
                   "print(l.kind, l.x, l.y, l.end_x, l.end_y, doc.snap_point(16, 1)[2])\n"
                   "doc.remove_trace_item(1)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "line 15.0 -20.0 15.0 60.0 intersection\n");
    EXPECT_FALSE(runOn(document, "doc.add_trace_item(curvy.TraceItem.line(5, 5, 5, 5))").ok) << "a line needs a length";
    result = runOn(document, "doc.trace_locked = True\ndoc.remove_trace_item(0)");
    EXPECT_FALSE(result.ok) << "a locked layer refuses edits";
    EXPECT_EQ(document.trace().items().size(), 1u);
    result = runOn(document, "doc.trace_locked = False\nprint(doc.clear_trace(), doc.clear_trace())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True False\n");
    EXPECT_TRUE(document.trace().empty());
}

TEST(ScriptModule, traceImagesAreLinkedAndEdited) {
    const std::filesystem::path path = curvytest::tempFile("curvyScriptTraceImage.png");
    {
        BLImage image(100, 50, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.set_fill_style(BLRgba32(0xFF3070C0u));
        ctx.fill_all();
        ctx.end();
        image.write_to_file(path.u8string().c_str());
    }
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 600.0f, 800.0f);
    std::string code = "i = doc.add_trace_image(r'" + path.u8string() + "')\n"
                       "im = doc.trace_images[i]\n"
                       "print(i, im.width, im.height, im.loaded, im.pixel_width, im.x)\n"
                       "im.opacity = 0.25\n"
                       "im.x = 5\n"
                       "doc.set_trace_image(i, im)\n"
                       "print(doc.trace_images[0].opacity, doc.trace_images[0].x)\n"
                       "im = doc.trace_images[0]\n"
                       "im.width = 300\n"
                       "im.height = 150\n"
                       "doc.set_trace_image(0, im)\n"
                       "print(doc.trace_images[0].width)\n"
                       "made = doc.trace_image_to_image(doc.add_trace_image(im.path), doc.add_layer('Art'))\n"
                       "print(type(made).__name__, len(doc.trace_images))\n"
                       "doc.remove_trace_image(0)\n"
                       "print(len(doc.trace_images))";
    auto result = runOn(document, code);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0 100.0 50.0 True 100 250.0\n0.25 5.0\n300.0\nImage 1\n0\n");
    EXPECT_FALSE(runOn(document, "doc.add_trace_image('no such file.png')").ok);
    EXPECT_FALSE(runOn(document, "doc.remove_trace_image(0)").ok) << "no such picture";
    std::filesystem::remove(path);
}

TEST(ScriptModule, traceArcsAreBuiltFromThreePointsOrACentre) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 600.0f, 600.0f);
    auto result = runOn(document,
                        "a = curvy.TraceItem.arc((100, 300), (200, 200), (300, 300))\n"
                        "b = curvy.TraceItem.arc_from_centre((200, 300), (300, 300), (200, 200))\n"
                        "c = curvy.TraceItem.arc_from_centre((200, 300), (300, 300), (200, 200), clockwise=True)\n"
                        "doc.add_trace_item(a)\n"
                        "print(a.kind, a.points, round(b.points[2][1]), round(c.points[2][1]), len(doc.trace_items))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "arc [(100.0, 300.0), (200.0, 200.0), (300.0, 300.0)] 200 200 1\n");
    EXPECT_FALSE(runOn(document, "doc.add_trace_item(curvy.TraceItem.arc((1, 1), (1, 1), (1, 1)))").ok) << "no size, no arc";
    EXPECT_EQ(document.trace().items().size(), 1u);
}

TEST(ScriptModule, traceFiguresAreReadAndSetThroughACopy) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 600.0f, 600.0f);
    auto result = runOn(document,
                        "i = doc.add_trace_item(curvy.TraceItem(10, 20, 110, 70))\n"
                        "r = doc.trace_items[i]\n"
                        "print(r.figures())\n"
                        "doc.set_trace_item(i, r.with_figure('width', 150))\n"
                        "print(doc.trace_items[i].width)\n"
                        "l = curvy.TraceItem.line(0, 0, 100, 0)\n"
                        "print(l.with_figure('length', 40).end_x)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('width', 100.0), ('height', 50.0)]\n150.0\n40.0\n");
    EXPECT_FALSE(runOn(document, "curvy.TraceItem.line(0, 0, 100, 0).with_figure('angle', 90)").ok) << "a line has no angle figure";
    EXPECT_FALSE(runOn(document, "curvy.TraceItem(0, 0, 10, 10).with_figure('width', -1)").ok);
    EXPECT_FALSE(runOn(document, "curvy.TraceItem(0, 0, 10, 10).with_figure('radius', 4)").ok);
    EXPECT_FALSE(runOn(document, "curvy.TraceItem.curve([(0, 0), (9, 9)]).with_figure('length', 4)").ok) << "a curve's length is read-only";
}

TEST(ScriptModule, selectionDimensionsAreReadAndSetInOneUndoStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Dimensions", 612.0f, 792.0f);
    const curvy::NodeRef layer = document.addLayer();
    document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    curvy::SelectionModel selection(&document);
    auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(code, &document, &selection); };

    auto result = run("print(len(selection.dimensions()))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0\n");
    EXPECT_FALSE(run("doc.set_dimension('width', 10)").ok) << "nothing selected";

    result = run("doc.select_where(type='circle')\n"
                 "d = {x.kind: x.value for x in selection.dimensions()}\n"
                 "print(round(d['width']), round(d['radius']), selection.dimensions()[0].editable)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "60 30 True\n");

    const std::size_t before = document.undoStack().depth();
    result = run("doc.set_dimension('width', 90)\nprint(round(selection.dimensions()[0].value))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "90\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);

    EXPECT_FALSE(run("doc.set_dimension('width', 0)").ok);
    EXPECT_FALSE(run("doc.set_dimension('depth', 5)").ok);
}

TEST(ScriptModule, aPivotIsReadAndMovedInOneUndoStepWithoutMovingTheShape) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Pivots", 612.0f, 792.0f);
    const curvy::NodeRef layer = document.addLayer();
    document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    curvy::SelectionModel selection(&document);
    auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(code, &document, &selection); };

    EXPECT_FALSE(run("doc.move_pivot(10, 10)").ok) << "nothing selected";
    auto result = run("doc.select_where(type='circle')\nprint([(k, round(x), round(y)) for k, x, y in selection.pivots()])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('shape', 100, 100), ('object', 100, 100)]\n");

    const std::size_t before = document.undoStack().depth();
    result = run("w = selection.dimensions()[0].value\n"
                 "doc.move_pivot(80, 90)\n"
                 "print(round(w - selection.dimensions()[0].value), [(k, round(x), round(y)) for k, x, y in selection.pivots()][0])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0 ('shape', 80, 90)\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);

    result = run("doc.move_pivot(5, 6, 'object')\nprint([(k, round(x), round(y)) for k, x, y in selection.pivots()][1])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "('object', 5, 6)\n");

    const std::size_t moved = document.undoStack().depth();
    EXPECT_TRUE(run("doc.centre_pivot()").ok);
    EXPECT_EQ(document.undoStack().depth(), moved + 1);
    result = run("doc.centre_pivot('object')\nprint([(k, round(x), round(y)) for k, x, y in selection.pivots()])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('shape', 100, 100), ('object', 100, 100)]\n");
    EXPECT_EQ(document.undoStack().depth(), moved + 2);
    EXPECT_FALSE(run("doc.centre_pivot('world')").ok);

    EXPECT_FALSE(run("doc.move_pivot(1, 1, 'world')").ok);
    EXPECT_FALSE(run("doc.move_pivot(float('nan'), 1)").ok);
}

TEST(ScriptModule, layersAndGroups) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Objects", 100.0f, 100.0f);
    auto result = runOn(document,
                        "a = doc.add_layer('Back')\n"
                        "b = doc.add_layer('Front')\n"
                        "g = b.add_group('Inner')\n"
                        "print([l.name for l in doc.layers], [x.name for x in b.groups], a.is_layer, g.is_layer)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Back', 'Front'] ['Inner'] True False\n");
    EXPECT_EQ(document.childrenOf().size(), 2u);

    result = runOn(document, "doc.reorder_layers([b, a])\nprint([l.name for l in doc.layers])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Front', 'Back']\n");

    result = runOn(document, "a.name = 'Bottom'\nprint(a.name)\ndoc.undo()\nprint(a.name)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Bottom\nBack\n");

    result = runOn(document,
                   "print(a.label)\n"
                   "a.label = 'Far back'\n"
                   "print(a.label, a.name)\n"
                   "g.label = 'Front'\n"
                   "print(g.label, g.name != 'Front')\n"
                   "doc.undo()\n"
                   "print(g.label)\n"
                   "try:\n"
                   "    a.label = '  '\n"
                   "except ValueError as e:\n"
                   "    print('refused:', e)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Back\nFar back Far_back\nFront False\nInner\nrefused: a name cannot be empty\n");
}

TEST(ScriptModule, anObjectIsHiddenAndLockedAndListsItsItems) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Outline", 100.0f, 100.0f);
    curvy::SelectionModel selection(&document);
    auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(code, &document, &selection); };

    auto result = run("a = doc.add_layer('A')\n"
                      "b = doc.add_layer('B')\n"
                      "g = a.add_group('G')\n"
                      "c = a.add_circle(5, 5, 2)\n"
                      "print([type(x).__name__ for x in a.items], a.visible, a.locked)\n"
                      "print(selection.active_layer)\n"
                      "selection.active_layer = a\n"
                      "print(selection.active_layer.name)\n"
                      "selection.set(b)\n"
                      "print(selection.active_layer.name)\n"
                      "try:\n"
                      "    selection.active_layer = g\n"
                      "except ValueError:\n"
                      "    print('refused')\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Object', 'Object'] True False\nNone\nA\nB\nrefused\n") << "a group, and the circle's shape object";

    result = run("a = doc.layers[0]\n"
                 "a.visible = False\n"
                 "a.locked = True\n"
                 "print(a.visible, a.locked)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False True\n");
    const curvy::NodeRef layer = document.childrenOf().front();
    EXPECT_TRUE(document.node(layer).bypassed()) << "hidden is bypassed";
    EXPECT_TRUE(document.objectLocked(layer));

    result = run("doc.undo()\nprint(doc.layers[0].visible, doc.layers[0].locked)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True False\n") << "the script's two edits were one undo step";
}

TEST(ScriptModule, addCircleAndArtwork) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Art", 100.0f, 100.0f);
    auto result = runOn(document,
                        "layer = doc.add_layer()\n"
                        "fill = layer.add_circle(50, 50, 10, (0, 1, 0, 1))\n"
                        "art = doc.artwork()\n"
                        "print(art is not None, fill.name())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output.substr(0, 5), "True ");
}

TEST(ScriptModule, nodesInsideAnObject) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Inner", 100.0f, 100.0f);
    auto result = runOn(document,
                        "layer = doc.add_layer()\n"
                        "c = doc.add_node('circle', 'inner', parent=layer)\n"
                        "doc.set_param(c, 'radius', 7)\n"
                        "print(c.name(), len(layer.network) > 1)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "inner True\n");
}

TEST(ScriptModule, insertNodePutsANodeIntoAWireAsOneStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Insert", 100.0f, 100.0f);
    auto result = runOn(document,
                        "c = doc.add_node('circle', 'c')\n"
                        "t = doc.add_node('transform', 'last')\n"
                        "w = doc.add_node('twist', 'w')\n"
                        "s = doc.add_node('star', 's')\n"
                        "doc.connect(c, t)\n"
                        "doc.insert_node(w, t)\n"
                        "try:\n"
                        "    doc.insert_node(s, t)\n"
                        "except RuntimeError as e:\n"
                        "    print('refused', e)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "refused s takes no input\n");
    const jitnodes::Network& network = document.networkOf(0);
    const jitnodes::NodeId c = network.findNode("c"), last = network.findNode("last"), w = network.findNode("w");
    EXPECT_EQ(network.inputOf(w, 0), c);
    EXPECT_EQ(network.inputOf(last, 0), w);
}

TEST(ScriptModule, palettesAndSwatches) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Swatches", 100.0f, 100.0f);
    const std::size_t before = document.palettes().size();
    auto result = runOn(document,
                        "i = doc.add_palette('Mine')\n"
                        "doc.add_swatch(i, curvy.Swatch(1, 0, 0, 1, 'red'))\n"
                        "doc.active_palette = i\n"
                        "p = doc.palettes[i]\n"
                        "print(p.name, len(p), p.swatches[0].name, p.swatches[0].r)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Mine 1 red 1.0\n");
    EXPECT_EQ(document.palettes().size(), before + 1);
    EXPECT_FALSE(runOn(document, "doc.active_palette = 99").ok);
}

TEST(ScriptModule, aGoneObjectRaises) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Gone", 100.0f, 100.0f);
    auto result = runOn(document, "layer = doc.add_layer('Temp')\ndoc.undo()\nlayer.name");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("no longer exists"), std::string::npos) << result.error;
}

TEST(ScriptModule, aScriptIsOneUndoStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Steps", 100.0f, 100.0f);
    const std::size_t before = document.undoStack().depth();
    auto result = runOn(document, "a = doc.add_layer('A')\nb = doc.add_layer('B')\na.add_circle(5, 5, 2)\ndoc.name = 'Changed'");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    EXPECT_EQ(document.undoStack().undoDescription(), "Script");
    EXPECT_EQ(document.childrenOf().size(), 2u);

    document.undoStack().undo();
    EXPECT_EQ(document.childrenOf().size(), 0u);
    document.undoStack().redo();
    EXPECT_EQ(document.childrenOf().size(), 2u);
}

TEST(ScriptModule, removeItemsDeletesWholeShapesAndObjectsAndLeavesLockedOnes) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Remove", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "b = doc.add_layer('B')\n"
                                        "b.add_circle(9, 9, 2)\n"
                                        "b.locked = True\n"
                                        "print(doc.remove_items([c, b]))\n"
                                        "print(len(doc.layers))\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(1, 1)\n2\n") << "the shape went, the locked layer B stayed";
    EXPECT_TRUE(document.itemsOf(document.childrenOf()[0]).empty()) << "nothing of the circle's chain is left";
}

TEST(ScriptModule, aShapesNodesStandForItsShapeObject) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Items", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "s = doc.item_of(c)\n"
                                        "print(type(c).__name__, type(s).__name__, s.is_shape, a.is_shape)\n"
                                        "print(s == a.items[0], doc.item_of(doc.shape_node(c)) == s, doc.item_of(a) == a)\n"
                                        "n = doc.add_node('transform', 'nudge', parent=s)\n"
                                        "print(doc.item_of(n) == s)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Node Object True False\nTrue True True\nTrue\n");
}

TEST(ScriptModule, transformTargetSaysWhatAMoveWouldChange) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Targets", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "s = doc.item_of(c)\n"
                                        "t = doc.transform_target(s)\n"
                                        "print(t['kind'], t['node'], t['after'] == doc.shape_node(c), t['before'] == c)\n"
                                        "t = doc.transform_target(c, mode='object')\n"
                                        "print(t['kind'], t['node'] == s, t['message'] == '')\n"
                                        "t = doc.transform_target(a)\n"
                                        "print(t['kind'], t['node'] == a, 'layer' in t['message'])\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "make_local None True True\nobject True True\nobject True True\n");
}

TEST(ScriptModule, nodeTypesListEveryTypeWithItsDescription) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Types", 100.0f, 100.0f);
    const auto result = runOn(document, "types = {t['type']: t for t in curvy.node_types()}\n"
                                        "print(types['circle']['description'] == curvy.node_description('circle') != '')\n"
                                        "print(types['curvyFill']['asset'], 'curvyObject' in types)\n"
                                        "try:\n"
                                        "    curvy.node_description('noSuchType')\n"
                                        "except ValueError:\n"
                                        "    print('ValueError')\n"
                                        "print(doc.add_node('circle', 'c').name())\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True\nFalse True\nValueError\nc\n");
}

TEST(ScriptModule, nodeInfoGivesWhatTheBrowserShowsAboutAType) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Info", 100.0f, 100.0f);
    const auto result = runOn(document, "info = curvy.node_info('circle')\n"
                                        "print(sorted(info.keys()))\n"
                                        "print(info['type'], info['author'], info['version'], info['tags'])\n"
                                        "print(info['description'] == curvy.node_description('circle'))\n"
                                        "try:\n"
                                        "    curvy.node_info('noSuchType')\n"
                                        "except ValueError:\n"
                                        "    print('ValueError')\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['author', 'created', 'description', 'help', 'icon', 'modified', 'tags', 'type', 'version']\n"
                             "circle jitnodes 1 []\nTrue\nValueError\n");
}

TEST(ScriptModule, theTransformModePicksWhatTransformsAndKeysChange) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Modes", 100.0f, 100.0f);
    curvy::SelectionModel selection(&document);
    const auto result = curvytest::sharedConsole().run("a = doc.add_layer('A')\n"
                                                      "c = a.add_circle(5, 5, 2)\n"
                                                      "s = doc.item_of(c)\n"
                                                      "print(selection.transform_mode)\n"
                                                      "print(doc.move_items([c], 10, 0, mode='object'))\n"
                                                      "print(round(s.transform['tx']), doc.transform_target(c)['kind'])\n"
                                                      "doc.move_items([c], 3, 0)\n"
                                                      "print(round(s.transform['tx']), doc.transform_target(c)['kind'])\n"
                                                      "print(doc.key_transforms([c], mode='object'), doc.unkey_transforms([c], mode='object'))\n"
                                                      "selection.transform_mode = 'object'\n"
                                                      "print(selection.transform_mode)\n"
                                                      "try:\n"
                                                      "    doc.move_items([c], 1, 1, mode='world')\n"
                                                      "except ValueError as e:\n"
                                                      "    print('ValueError', 'object' in str(e))\n",
                                                      &document, &selection);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "local\n(1, 0)\n10 make_local\n10 local\n1 1\nobject\nValueError True\n");
    EXPECT_EQ(selection.transformMode(), curvy::TransformMode::Object);
}

TEST(ScriptModule, arrangeAndReorderItemsMoveShapesWithinTheirLayer) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Arrange", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c1 = a.add_circle(5, 5, 2)\n"
                                        "c2 = a.add_circle(9, 9, 2)\n"
                                        "s1, s2 = [n.name for n in a.items]\n"
                                        "print(doc.arrange([c1], 'front'))\n"
                                        "print([n.name for n in a.items] == [s2, s1])\n"
                                        "doc.reorder_items([c1, c2], a)\n"
                                        "print([n.name for n in a.items] == [s1, s2])\n"
                                        "try:\n"
                                        "    doc.arrange([c1], 'up')\n"
                                        "except ValueError:\n"
                                        "    print('refused')\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(1, 0)\nTrue\nTrue\nrefused\n");
}

TEST(ScriptModule, duplicateItemsReturnsTheCopies) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Duplicate", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "g = a.add_group('G')\n"
                                        "copies = doc.duplicate_items([c, g], 10, 0)\n"
                                        "nm = lambda n: n.name() if callable(n.name) else n.name\n"
                                        "print(len(copies), nm(copies[1]), len(a.items))\n"
                                        "print(doc.shape_transform(copies[0])['tx'])\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "2 G_copy 4\n10.0\n");
}

TEST(ScriptModule, copyCutAndPasteItemsGoThroughText) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Clipboard", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "b = doc.add_layer('B')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "g = a.add_group('G')\n"
                                        "text = doc.copy_items([c, g])\n"
                                        "print(text.splitlines()[0])\n"
                                        "pasted = doc.paste_items(text, b, 20, 0)\n"
                                        "print(len(pasted), len(b.items), doc.shape_transform(pasted[0])['tx'])\n"
                                        "cut, n, skipped = doc.cut_items([c])\n"
                                        "print(n, skipped, len(a.items), doc.paste_items('words', a))\n"
                                        "try:\n"
                                        "    doc.paste_items(text)\n"
                                        "except RuntimeError as e:\n"
                                        "    print('refused')\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "curvy-items 1\n2 2 20.0\n1 0 1 []\nrefused\n");
}

TEST(ScriptModule, transformsAreZeroedIntoTheOffsetAndBack) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Offset", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "doc.set_shape_transform(c, tx=10, rot=90)\n"
                                        "print(doc.transform_offset(c))\n"
                                        "print(doc.zero_transforms([c], 'move'))\n"
                                        "t = doc.shape_transform(c)\n"
                                        "print(t['tx'], t['rot'], [round(v, 3) for v in doc.transform_offset(c)])\n"
                                        "print(doc.extract_offsets([c]), doc.shape_transform(c)['tx'])\n"
                                        "print(doc.zero_transforms([c]), doc.reset_offsets([c]), doc.transform_offset(c))\n"
                                        "try:\n"
                                        "    doc.zero_transforms([c], 'skew')\n"
                                        "except ValueError:\n"
                                        "    print('bad part')\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(1.0, 0.0, 0.0, 1.0, 0.0, 0.0)\n"
                             "(1, [])\n"
                             "0.0 90.0 [1.0, 0.0, 0.0, 1.0, 10.0, 0.0]\n"
                             "(1, []) 10.0\n"
                             "(1, []) (1, []) (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)\n"
                             "bad part\n");
}

TEST(ScriptModule, itemsAreGroupedMovedIntoAGroupAndUngroupedInPlace) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Groups", 100.0f, 100.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(5, 5, 2)\n"
                                        "d = a.add_circle(20, 5, 2)\n"
                                        "g = doc.group_items([c, d])\n"
                                        "print(type(g).__name__, len(a.items), len(g.items))\n"
                                        "h = a.add_group('H')\n"
                                        "h.set_transform(tx=10)\n"
                                        "e = a.add_circle(40, 5, 2)\n"
                                        "moved = doc.move_items_into([e], h)\n"
                                        "print(len(moved), [round(v, 3) for v in doc.transform_offset(moved[0])])\n"
                                        "released = h.ungroup()\n"
                                        "print(len(released), [round(v, 3) for v in doc.transform_offset(released[0])])\n"
                                        "try:\n"
                                        "    doc.group_items([a])\n"
                                        "except RuntimeError as e:\n"
                                        "    print('refused', e)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Object 1 2\n"
                             "1 [1.0, 0.0, 0.0, 1.0, -10.0, 0.0]\n"
                             "1 [1.0, 0.0, 0.0, 1.0, 0.0, 0.0]\n"
                             "refused layers cannot be grouped\n");
}

TEST(ScriptModule, itemsAreMovedScaledRotatedAndTransformedInDocumentSpace) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Transforms", 200.0f, 200.0f);
    const auto result = runOn(document, "a = doc.add_layer('A')\n"
                                        "c = a.add_circle(20, 20, 10)\n"
                                        "box = lambda: tuple(round(v, 2) for v in doc.items_box([c]))\n"
                                        "print(doc.move_items([c], 30, 5), box())\n"
                                        "print(doc.scale_items([c], 2, 1), box())\n"
                                        "print(doc.scale_items([c], 0.5, 1, about=(30, 25)), box())\n"
                                        "doc.rotate_items([c], 90)\n"
                                        "print(round(doc.shape_transform(c)['rot'], 3), box())\n"
                                        "print(doc.transform_items([c], (1, 0, 0, 1, -40, 0)), box())\n"
                                        "a.locked = True\n"
                                        "print(doc.move_items([c], 1, 1))\n"
                                        "a.locked = False\n"
                                        "try:\n"
                                        "    doc.scale_items([c], 0, 1)\n"
                                        "except RuntimeError as e:\n"
                                        "    print('refused', e)\n"
                                        "try:\n"
                                        "    doc.transform_items([c], (1, 0, 0))\n"
                                        "except ValueError as e:\n"
                                        "    print('bad', e)\n"
                                        "print(doc.items_box([]))\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(1, 0) (40.0, 15.0, 60.0, 35.0)\n"
                             "(1, 0) (30.0, 15.0, 70.0, 35.0)\n"
                             "(1, 0) (30.0, 15.0, 50.0, 35.0)\n"
                             "90.0 (30.0, 15.0, 50.0, 35.0)\n"
                             "(1, 0) (-10.0, 15.0, 10.0, 35.0)\n"
                             "(0, 1)\n"
                             "refused the transform would scale the selection to nothing\n"
                             "bad a matrix is six numbers (a, b, c, d, e, f)\n"
                             "None\n");

    const curvy::NodeRef layer = document.childrenOf().front();
    document.transformItems(document.itemsOf(layer), jitnodes::Matrix2D::translation(1.0, 0.0), "Move");
    const auto described = runOn(document, "print(doc.undo_description)\n");
    ASSERT_TRUE(described.ok) << described.error;
    EXPECT_EQ(described.output, "Move\n");
}

TEST(ScriptModule, aScriptThatFailsMidwayStillMakesOneStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Fails", 100.0f, 100.0f);
    const std::size_t before = document.undoStack().depth();
    auto result = runOn(document, "doc.add_layer('A')\ndoc.add_layer('B')\nraise ValueError('boom')");
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    EXPECT_EQ(document.childrenOf().size(), 2u);
}

TEST(ScriptModule, aScriptThatChangesNothingAddsNoStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Quiet", 100.0f, 100.0f);
    const std::size_t before = document.undoStack().depth();
    EXPECT_TRUE(runOn(document, "print(doc.name, len(doc.layers))").ok);
    EXPECT_EQ(document.undoStack().depth(), before);
}

TEST(ScriptModule, undoInsideAScriptClosesTheStepSoFar) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Inside", 100.0f, 100.0f);
    EXPECT_TRUE(runOn(document, "doc.add_layer('A')").ok);
    const std::size_t before = document.undoStack().depth();
    auto result = runOn(document, "doc.add_layer('B')\ndoc.add_layer('C')\ndoc.undo()\ndoc.add_layer('D')\nprint([l.name for l in doc.layers])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['A', 'D']\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    document.undoStack().undo();
    EXPECT_EQ(document.childrenOf().size(), 1u);
}

TEST(ScriptModule, newBlankInsideAScriptKeepsLaterEditsAsOneStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Fresh", 100.0f, 100.0f);
    EXPECT_TRUE(runOn(document, "doc.add_layer('Old')").ok);
    auto result = runOn(document, "doc.new_blank('New', 50, 50)\ndoc.add_layer('X')\ndoc.add_layer('Y')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(document.undoStack().depth(), 1u);
    EXPECT_EQ(document.childrenOf().size(), 2u);
}

TEST(ScriptModule, aTransactionBlockThatRaisesTakesItsEditsBack) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Block", 100.0f, 100.0f);
    auto result = runOn(document,
                        "doc.add_layer('Kept')\n"
                        "try:\n"
                        "    with doc.transaction('Risky'):\n"
                        "        doc.add_layer('Lost 1')\n"
                        "        doc.add_layer('Lost 2')\n"
                        "        raise ValueError('boom')\n"
                        "except ValueError as e:\n"
                        "    print('caught', e)\n"
                        "print([l.name for l in doc.layers])\n"
                        "doc.undo()\n"
                        "print(len(doc.layers))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "caught boom\n['Kept']\n0\n");
}

TEST(ScriptModule, aTransactionBlockThatEndsNormallyKeepsItsEditsAsOneStep) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Block", 100.0f, 100.0f);
    const std::size_t before = document.undoStack().depth();
    auto result = runOn(document,
                        "with doc.transaction('Pair'):\n"
                        "    doc.add_layer('A')\n"
                        "    doc.add_layer('B')\n"
                        "print(len(doc.layers))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "2\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    EXPECT_FALSE(document.undoStack().canRedo());
}

TEST(ScriptModule, aFailedTransactionBlockDoesNotTouchEarlierEditsOrLeaveRedoSteps) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Block", 100.0f, 100.0f);
    auto result = runOn(document,
                        "with doc.transaction():\n"
                        "    doc.add_layer('Only')\n"
                        "    1 / 0\n");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("ZeroDivisionError"), std::string::npos);
    EXPECT_EQ(document.childrenOf().size(), 0u);
    EXPECT_FALSE(document.undoStack().canRedo());
}

TEST(ScriptModule, shapesAndPrimitivesDraw) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Shapes", 200.0f, 200.0f);
    auto result = runOn(document,
                        "layer = doc.add_layer('Art')\n"
                        "layer.add_rect(10, 10, 50, 30)\n"
                        "layer.add_rect(10, 60, 50, 30, radius=8, fill=(1, 0, 0, 1), stroke=(0, 0, 0, 1), stroke_width=2)\n"
                        "layer.add_ellipse(120, 40, 30, 20)\n"
                        "layer.add_polygon(120, 120, 25, 6)\n"
                        "layer.add_star(40, 150, 30, 12, points=5)\n"
                        "layer.add_line(0, 0, 200, 200)\n"
                        "layer.add_path([(0, 0), (10, 0), (10, 10)], closed=True, fill=(0, 0, 1, 1), stroke=None)\n");
    EXPECT_TRUE(result.ok) << result.error;
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_NE(art, nullptr);
    EXPECT_EQ(art->primitiveCount(), 7u);
    // Each primitive is its own selectable shape.
    EXPECT_EQ(art->shapes().size(), 7u);
}

TEST(ScriptModule, shapesAreLiveGeneratorsAndToPathMakesTheirPointsEditable) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Live", 200.0f, 200.0f);
    const auto result = runOn(document,
                              "print(curvy.shape_types())\n"
                              "layer = doc.add_layer()\n"
                              "r = layer.add_rect(10, 10, 40, 20)\n"
                              "g = doc.shape_node(r)\n"
                              "print(g.type_name(), doc.path_node(r), len(doc.points(r)))\n"
                              "doc.set_param(g, 'radius', 5)\n"
                              "print(len(doc.points(r)))\n"
                              "s = layer.add_shape('star', cx=50, cy=50, points=7, name='Spark')\n"
                              "print(doc.shape_node(s).name(), len(doc.points(s)))\n"
                              "p = layer.add_polygon(100, 100, 20, 4)\n"
                              "print([round(v, 3) for v in doc.points(p)[0]])\n"
                              "try:\n"
                              "    doc.set_point(r, 0, 1, 1)\n"
                              "except RuntimeError as e:\n"
                              "    print('refused', 'to_path' in str(e))\n"
                              "path = doc.to_path(r)\n"
                              "doc.set_point(r, 0, 1, 1)\n"
                              "print(path.type_name(), doc.points(r)[0], doc.shape_node(r).id == path.id)\n"
                              "try:\n"
                              "    layer.add_shape('blob')\n"
                              "except RuntimeError as e:\n"
                              "    print('refused', e)\n"
                              "l = layer.add_line(0, 0, 30, 40, name='Edge')\n"
                              "g = doc.shape_node(l)\n"
                              "print(g.type_name(), g.name(), doc.points(l), doc.fill(l), doc.stroke(l) is not None, doc.is_closed(l))\n"
                              "doc.to_path(l)\n"
                              "print(doc.shape_node(l).type_name(), doc.points(l), doc.is_closed(l))\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['rect', 'ellipse', 'polygon', 'star', 'circle', 'line', 'curvyText']\n"
                             "rect None 24\n"
                             "24\n"
                             "Spark_geo 84\n"
                             "[100.0, 80.0]\n"
                             "refused True\n"
                             "geometry (1.0, 1.0) True\n"
                             "refused 'blob' is not a shape type\n"
                             "line Edge_geo [(0.0, 0.0), (30.0, 40.0)] None True False\n"
                             "geometry [(0.0, 0.0), (30.0, 40.0)] False\n");
}

TEST(ScriptModule, curvedShapesAreCubicAndTheCountsAreChecked) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Curves", 100.0f, 100.0f);
    auto result = runOn(document,
                        "layer = doc.add_layer()\n"
                        "e = layer.add_ellipse(50, 50, 20, 10)\n"
                        "r = layer.add_rect(0, 0, 10, 10, radius=2)\n"
                        "s = layer.add_rect(0, 0, 10, 10)\n"
                        "print(len(doc.points(e)), doc.is_curve(e), doc.is_closed(e))\n"
                        "print(len(doc.points(r)), doc.is_curve(r))\n"
                        "print(len(doc.points(s)), doc.is_curve(s))\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "12 True True\n24 True\n24 True\n") << "live generators: a rect is 24 points with or without a corner radius";

    EXPECT_FALSE(runOn(document, "doc.add_layer().add_path([(0, 0), (1, 1), (2, 2)], curve=True)").ok);
    EXPECT_FALSE(runOn(document, "doc.add_layer().add_path([(0, 0)])").ok);
    EXPECT_FALSE(runOn(document, "doc.add_layer().add_polygon(0, 0, 5, 2)").ok);
    EXPECT_FALSE(runOn(document, "doc.add_layer().add_star(0, 0, 5, 0)").ok);
    result = runOn(document, "doc.add_layer().add_path([(0, 0), (1, 0), (2, 0), (3, 0)], curve=True)");
    EXPECT_TRUE(result.ok) << result.error;
}

TEST(ScriptModule, pointEditingIsOneUndoStepEach) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Points", 100.0f, 100.0f);
    ASSERT_TRUE(runOn(document, "layer = doc.add_layer()\nshape = layer.add_path([(70, 50), (50, 70), (30, 50), (50, 30)], closed=True)").ok);

    auto result = runOn(document, "print(doc.points(shape))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output.substr(0, 11), "[(70.0, 50.");

    const std::size_t before = document.undoStack().depth();
    result = runOn(document, "doc.set_point(shape, 0, 90, 50)\nprint(doc.points(shape)[0])\ndoc.move_points(shape, 1, 2, indices=[0, -1])\nprint(doc.points(shape)[0])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(90.0, 50.0)\n(91.0, 52.0)\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);   // the script is one step

    result = runOn(document, "doc.insert_point(shape, 2, 1, 1)\nprint(len(doc.points(shape)))\ndoc.remove_point(shape, 2)\nprint(len(doc.points(shape)))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "5\n4\n");

    result = runOn(document, "doc.set_closed(shape, False)\nprint(doc.is_closed(shape))\ndoc.set_points(shape, [(0, 0), (5, 5)])\nprint(doc.points(shape))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False\n[(0.0, 0.0), (5.0, 5.0)]\n");

    result = runOn(document, "doc.undo()\nprint(len(doc.points(shape)))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "4\n");

    EXPECT_FALSE(runOn(document, "doc.set_point(shape, 9, 0, 0)").ok);
    EXPECT_FALSE(runOn(document, "doc.set_points(shape, [(0, 0)])").ok);
    EXPECT_FALSE(runOn(document, "doc.points(doc.layers[0])").ok);
}

TEST(ScriptModule, curvePointEditingKeepsTheLayout) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Curve", 100.0f, 100.0f);
    ASSERT_TRUE(runOn(document, "layer = doc.add_layer()\ne = layer.add_ellipse(50, 50, 20, 10)\ndoc.to_path(e)").ok);
    EXPECT_FALSE(runOn(document, "doc.insert_point(e, 0, 1, 1)").ok);
    EXPECT_FALSE(runOn(document, "doc.remove_point(e, 0)").ok);
    EXPECT_FALSE(runOn(document, "doc.set_points(e, doc.points(e)[:5])").ok);

    auto result = runOn(document, "doc.set_closed(e, False)\nprint(len(doc.points(e)), doc.is_closed(e))\ndoc.set_closed(e, True)\nprint(len(doc.points(e)))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "13 False\n12\n");
    EXPECT_NE(document.artwork(), nullptr);
}

TEST(ScriptModule, wholeObjectTransforms) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Xform", 100.0f, 100.0f);
    auto result = runOn(document,
                        "layer = doc.add_layer('L')\n"
                        "g = layer.add_group('G')\n"
                        "g.add_rect(0, 0, 10, 10)\n"
                        "t = g.transform\n"
                        "print(t['tx'], t['sx'], t['rot'])\n"
                        "g.translate(5, 7)\n"
                        "g.translate(1, 1)\n"
                        "g.rotate(30)\n"
                        "g.scale(2)\n"
                        "g.scale(1.5, 1)\n"
                        "t = g.transform\n"
                        "print(t['tx'], t['ty'], t['rot'], t['sx'], t['sy'])\n"
                        "g.set_transform(tx=0, skew=10)\n"
                        "print(g.transform['tx'], g.transform['skew'], g.transform['rot'])\n"
                        "layer.rotate(90, 50, 50)\n"
                        "print(layer.transform['rot'], layer.transform['px'], layer.transform['py'])\n"
                        "g.reset_transform()\n"
                        "print(g.transform == dict(tx=0, ty=0, rot=0, sx=1, sy=1, skew=0, px=0, py=0))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0.0 1.0 0.0\n6.0 8.0 30.0 3.0 2.0\n0.0 10.0 30.0\n90.0 50.0 50.0\nTrue\n");

    // The moved object really draws elsewhere.
    ASSERT_TRUE(runOn(document, "g.translate(20, 0)").ok);
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_NE(art, nullptr);
    EXPECT_GT(art->pointCount(), 0u);

    const std::size_t before = document.undoStack().depth();
    EXPECT_TRUE(runOn(document, "g.rotate(10)\ng.scale(2)").ok);
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    result = runOn(document, "print(g.transform['rot'])\ndoc.undo()\nprint(g.transform['rot'])");
    EXPECT_EQ(result.output, "10.0\n0.0\n");

    EXPECT_FALSE(runOn(document, "g.set_transform(bogus=1)").ok);
    ASSERT_TRUE(runOn(document, "g.remove()").ok);
    EXPECT_FALSE(runOn(document, "g.translate(1, 1)").ok);
}

TEST(ScriptModule, singleShapeTransforms) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("ShapeXform", 100.0f, 100.0f);
    ASSERT_TRUE(runOn(document,
                      "layer = doc.add_layer('L')\n"
                      "a = layer.add_rect(0, 0, 10, 10, stroke=(0, 0, 0, 1))\n"
                      "b = layer.add_ellipse(50, 50, 5, 5)\n"
                      "c = layer.add_circle(20, 20, 3)").ok);

    const std::size_t before = document.undoStack().depth();
    auto result = runOn(document, "print(doc.shape_transform(a)['sx'], len(network))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(document.undoStack().depth(), before);   // reading makes no node and no step

    result = runOn(document,
                   "doc.translate_shape(a, 5, 7)\n"
                   "doc.translate_shape(a, 1, 1)\n"
                   "doc.rotate_shape(a, 30)\n"
                   "doc.scale_shape(a, 2)\n"
                   "doc.scale_shape(a, 1.5, 1)\n"
                   "t = doc.shape_transform(a)\n"
                   "print(t['tx'], t['ty'], t['rot'], t['sx'], t['sy'])\n"
                   "print(doc.shape_transform(b)['tx'], doc.shape_transform(c)['tx'])\n"
                   "doc.set_shape_transform(b, tx=3, skew=5)\n"
                   "print(doc.shape_transform(b)['tx'], doc.shape_transform(b)['skew'])\n"
                   "doc.set_shape_transform(doc.shape_node(a), tx=-1)\n"
                   "print(doc.shape_transform(a)['tx'])\n"
                   "doc.reset_shape_transform(a)\n"
                   "print(doc.shape_transform(a)['rot'], doc.shape_transform(a)['sx'])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "6.0 8.0 30.0 3.0 2.0\n0.0 0.0\n3.0 5.0\n-1.0\n0.0 1.0\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);   // the script is one step

    // The transform node sits between the generator and its look, so the shape moves and the others stay.
    ASSERT_TRUE(runOn(document, "doc.translate_shape(c, 40, 0)").ok);
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_NE(art, nullptr);
    float maxX = 0.0f;
    for (std::size_t i = 0; i < art->pointCount(); ++i) {
        maxX = std::max(maxX, art->x()[i]);
    }
    EXPECT_GT(maxX, 55.0f);   // the circle was at x 20 and went to about 60

    result = runOn(document, "doc.undo()\nprint(doc.shape_transform(c)['tx'])");
    EXPECT_EQ(result.output, "0.0\n");

    EXPECT_FALSE(runOn(document, "doc.shape_transform(layer)").ok);
    EXPECT_FALSE(runOn(document, "doc.set_shape_transform(a, bogus=1)").ok);
    EXPECT_FALSE(runOn(document, "doc.rotate_shape(doc.add_layer(), 5)").ok);
}

TEST(ScriptModule, aShapesScrubKeysAreListedAndSet) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    curvy::ScrubSet scrubs(jitnodes::NodeRegistry::instance());   // what the editor gives its document
    ASSERT_TRUE(scrubs.load((curvy::executableDirectory() / "Resources" / "scrubs.json5").u8string()));
    document.setScrubTypes(scrubs.shared());
    ASSERT_TRUE(runOn(document, "c = doc.add_layer('L').add_circle(50, 50, 10, (1, 0, 0, 1))").ok);

    auto result = runOn(document, "print([(s['key'], s['label'], s['text']) for s in doc.scrubs(c, 'fill')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('R', 'Radius', '10.0 pt'), ('O', 'Opacity', '100%'), ('H', 'Hue', '0\xC2\xB0'), ('B', 'Brightness', '100%')]\n");

    const std::size_t before = document.undoStack().depth();
    result = runOn(document, "doc.scrub(c, 'fill', 'h', 120)\nprint(doc.fill(c))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(0.0, 1.0, 0.0, 1.0)\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);

    EXPECT_FALSE(runOn(document, "doc.scrub(c, 'fill', 'W', 3)").ok) << "W is the outline's";
    EXPECT_FALSE(runOn(document, "doc.scrubs(c, 'middle')").ok);

    // DG-45: a move key on the local transform writes the object transform in Object mode.
    result = runOn(document, "doc.set_shape_transform(c, tx=0)\n"
                             "local = doc.transform_target(c)['node']\n"
                             "obj = doc.transform_target(c, mode='object')['node']\n"
                             "doc.set_scrub_keys(local, 'tx', 'X')\n"
                             "print([(s['key'], s['transform']) for s in doc.scrubs(c, 'fill') if s['transform']])\n"
                             "print([(s['key'], s['transform']) for s in doc.scrubs(c, 'fill', mode='object') if s['transform']])\n"
                             "doc.scrub(c, 'fill', 'X', 7, mode='object')\n"
                             "print(obj.node['tx'], local['tx'])\n"
                             "doc.scrub(c, 'fill', 'X', 3)\n"
                             "print(obj.node['tx'], local['tx'])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('X', 'local')]\n[('X', 'object')]\n7.0 0.0\n7.0 3.0\n");
    EXPECT_FALSE(runOn(document, "doc.scrubs(c, 'fill', mode='both')").ok);
}

TEST(ScriptModule, aNodesOwnScrubKeysAreReadAndSetAsTheNodePanelsKeyFieldDoes) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ASSERT_TRUE(runOn(document, "c = doc.add_layer('L').add_circle(50, 50, 10, (1, 0, 0, 1))").ok);

    const std::size_t before = document.undoStack().depth();
    auto result = runOn(document,
                        "print(repr(doc.scrub_keys(c, 'color')))\n"
                        "doc.set_scrub_keys(c, 'color', 'bs')\n"
                        "print(doc.scrub_keys(c, 'color'), [s['key'] for s in doc.scrubs(c, 'fill')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "''\nSB ['S', 'B']\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    EXPECT_FALSE(runOn(document, "doc.set_scrub_keys(c, 'color', 'W')").ok);
    EXPECT_FALSE(runOn(document, "doc.set_scrub_keys(c, 'nothingLikeIt', 'K')").ok);
    result = runOn(document, "print(repr(doc.scrub_keys(c, 'nothingLikeIt')))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "''\n") << "a name the node lacks has no keys";
}

TEST(ScriptModule, fillsAndStrokesOfExistingShapesCanBeEdited) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Looks", 100.0f, 100.0f);
    ASSERT_TRUE(runOn(document,
                      "layer = doc.add_layer('L')\n"
                      "a = layer.add_rect(0, 0, 10, 10, fill=(1, 0, 0, 1), stroke=None)\n"
                      "b = layer.add_ellipse(50, 50, 5, 5, fill=None, stroke=(0, 0, 0, 1), stroke_width=2)\n"
                      "c = layer.add_line(0, 0, 10, 10, stroke=None)").ok);

    auto result = runOn(document, "print(doc.fill(a), doc.stroke(a), doc.fill(b), doc.stroke(b), doc.stroke_width(b), doc.stroke_width(a))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(1.0, 0.0, 0.0, 1.0) None None (0.0, 0.0, 0.0, 1.0) 2.0 None\n");

    const std::size_t before = document.undoStack().depth();
    result = runOn(document,
                   "doc.set_fill(a, (0, 1, 0, 0.5))\n"
                   "doc.set_stroke(a, (0, 0, 1, 1), width=3)\n"
                   "doc.set_fill(b, (1, 1, 0, 1), opacity=0.5, even_odd=True)\n"
                   "doc.set_stroke(b, None)\n"
                   "doc.set_stroke(c, (0.25, 0.25, 0.25, 1), width=4)\n"
                   "print(doc.fill(a), doc.stroke(a), doc.stroke_width(a))\n"
                   "print(doc.fill(b), doc.stroke(b))\n"
                   "print(doc.stroke(c), doc.stroke_width(c))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(0.0, 1.0, 0.0, 0.5) (0.0, 0.0, 1.0, 1.0) 3.0\n(1.0, 1.0, 0.0, 1.0) None\n(0.25, 0.25, 0.25, 1.0) 4.0\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);

    result = runOn(document,
                   "print(doc.fill_intensity(a), doc.stroke_intensity(a))\n"
                   "doc.set_fill(a, (0, 1, 0, 0.5), intensity=2)\n"
                   "doc.set_stroke(a, (0, 0, 1, 1), intensity=-20)\n"
                   "print(doc.fill_intensity(a), doc.stroke_intensity(a))\n"
                   "a.intensity = 1.5\n"   // add_rect gave the fill node
                   "print(a.type_name(), a.intensity, doc.fill_intensity(a))\n"
                   "doc.set_fill(a, (0, 1, 0, 0.5), intensity=0)\n"
                   "doc.set_stroke(a, (0, 0, 1, 1), intensity=0)\n"
                   "try:\n    doc.set_fill(a, (0, 1, 0, 0.5), intensity=float('nan'))\nexcept ValueError as e:\n    print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0.0 0.0\n2.0 -10.0\ncurvyFill 1.5 1.5\nan intensity is a finite number of stops\n");

    // The new stroke comes after the fill, and each shape's primitives carry their own look.
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_NE(art, nullptr);
    const jitnodes::AttribArray* width = art->findAttrib(jitnodes::AttribClass::primitive, "stroke.width");
    ASSERT_NE(width, nullptr);
    EXPECT_EQ(art->primitiveCount(), 3u);   // rect, ellipse, line

    // A hidden look comes back with a colour again, keeping the width it had.
    result = runOn(document, "doc.set_stroke(b, (1, 0, 1, 1))\nprint(doc.stroke(b))\nprint(doc.stroke_width(b))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(1.0, 0.0, 1.0, 1.0)\n2.0\n");

    result = runOn(document, "doc.undo()\nprint(doc.stroke(b))");
    EXPECT_EQ(result.output, "None\n");

    // Looks of shapes inside a group, with a local transform in the chain.
    result = runOn(document,
                   "g = layer.add_group('G')\n"
                   "s = g.add_rect(0, 0, 5, 5, fill=None, stroke=None)\n"
                   "doc.rotate_shape(s, 10)\n"
                   "doc.set_stroke(s, (1, 0, 0, 1), width=2)\n"
                   "doc.set_fill(s, (0, 0, 1, 1))\n"
                   "print(doc.fill(s), doc.stroke(s), doc.shape_transform(s)['rot'])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(0.0, 0.0, 1.0, 1.0) (1.0, 0.0, 0.0, 1.0) 10.0\n");
    EXPECT_NE(document.artwork(), nullptr);

    EXPECT_FALSE(runOn(document, "doc.fill(layer)").ok);
    EXPECT_FALSE(runOn(document, "doc.set_fill(s, (1, 0, 0))").ok);
}

TEST(ScriptModule, aPathIsFoundFromAnyNodeOfItsChain) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Chain", 100.0f, 100.0f);
    auto result = runOn(document,
                        "layer = doc.add_layer()\n"
                        "top = layer.add_path([(0, 0), (10, 0), (10, 10), (0, 10)], closed=True, fill=(0, 0, 0, 1), stroke=(0, 0, 0, 1))\n"
                        "p = doc.path_node(top)\n"
                        "print(p.id != top.id, doc.path_node(p).id == p.id, len(doc.points(top)) == len(doc.points(p)))\n"
                        "print(doc.path_node(layer.add_circle(5, 5, 2)))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True True True\nNone\n");
}

TEST(ScriptModule, theEditorSelectionIsReadAndChangedByScripts) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Selection", 100.0f, 100.0f);
    curvy::SelectionModel selection(&document);
    auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(code, &document, &selection); };

    auto result = run("print(len(selection), selection.primary, doc.selection is not None)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0 None True\n");

    result = run("layer = doc.add_layer('L')\n"
                 "a = layer.add_rect(0, 0, 10, 10, stroke=(0, 0, 0, 1))\n"
                 "b = layer.add_ellipse(5, 5, 3, 3)\n"
                 "selection.set(a)\n"
                 "print(len(selection), selection.primary.id == a.id, selection.object.name, selection.stroke is not None, selection.fill.id != a.id)\n"
                 "selection.add(b)\n"
                 "print(len(selection), a in selection, selection.primary.id == b.id)\n"
                 "selection.remove(a)\n"
                 "print(len(selection), a in selection)\n"
                 "selection.toggle(a)\n"
                 "selection.replace([layer, b])\n"
                 "print(len(selection), [type(x).__name__ for x in selection])\n"
                 "selection.clear()\n"
                 "print(len(selection))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1 True L True True\n2 True True\n1 False\n2 ['Object', 'Node']\n0\n");
    EXPECT_TRUE(selection.empty());

    // What the user picked is what the script sees.
    ASSERT_TRUE(run("layer = doc.layers[0]").ok);
    selection.set(document.childrenOf().front());
    result = run("print(selection.primary.name, selection.object.is_layer, selection.layer.name)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "L True L\n");

    result = run("g = doc.layers[0].add_group('G')\n"
                 "c = g.add_circle(1, 1, 1)\n"
                 "selection.set(c)\n"
                 "print(selection.step_up(), selection.primary.name)\n"
                 "selection.set(doc.layers[0])\n"
                 "print(selection.step_up())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True G\nFalse\n");

    result = run("print(selection.isolation)\n"
                 "print(selection.enter_group(doc.layers[0]))\n"
                 "print(selection.enter_group(g), selection.isolation.name)\n"
                 "print(selection.enter_group(g))\n"
                 "print(selection.exit_group(), selection.isolation, selection.primary.name)\n"
                 "print(selection.exit_group())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None\nFalse\nTrue G\nFalse\nTrue None G\nFalse\n");

    result = run("inner = g.add_group('Inner')\n"
                 "print(selection.reveal(inner), selection.isolation.name, selection.primary.name)\n"
                 "print([n.name for n in selection.isolation_path])\n"
                 "print(selection.exit_to(), selection.isolation, selection.primary.name)\n"
                 "print(selection.exit_to(), selection.isolation_path)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True G Inner\n['L', 'G']\nTrue None G\nFalse []\n");
}

TEST(ScriptModule, shapesAreFoundByPointRectangleAndProperty) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Find", 100.0f, 100.0f);
    curvy::SelectionModel selection(&document);
    auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(code, &document, &selection); };

    auto result = run("layer = doc.add_layer('L')\n"
                      "a = layer.add_rect(10, 10, 20, 20, fill=(1, 0, 0, 1))\n"
                      "b = layer.add_rect(60, 10, 20, 20, fill=(0, 0, 1, 1))\n"
                      "c = layer.add_rect(60, 60, 20, 20, fill=(1, 0, 0, 1))\n"
                      "print(doc.shape_at(20, 20) is not None, doc.shape_at(50, 50), doc.shape_at(70, 20) is not None)\n"
                      "print(len(doc.shapes_in_rect(0, 0, 100, 40)), len(doc.shapes_in_rect(0, 0, 100, 100)))\n"
                      "print(len(doc.shapes_in_rect(0, 0, 25, 25)), len(doc.shapes_in_rect(0, 0, 25, 25, inside=False)))\n"
                      "print(len(doc.shapes_where(fill='#ff0000')), len(doc.shapes_where(fill='#0000FF')), len(doc.shapes_where(stroke=None)))\n"
                      "print(len(doc.shapes_where(layer='L')), len(doc.shapes_where(layer='X')), len(doc.shapes_where(fill='#FF0000', layer='L')))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True None True\n2 3\n0 1\n2 1 3\n3 0 2\n");

    result = run("print(len(doc.select_where(fill='#FF0000')), len(selection))\n"
                 "doc.select_where('subtract', fill='#FF0000')\n"
                 "print(len(selection))\n"
                 "doc.select_where('add', fill='#0000FF')\n"
                 "print(len(selection))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "2 2\n0\n1\n");

    result = run("doc.shapes_where(colour='red')");
    EXPECT_FALSE(result.ok);
}

namespace {

    // A path for a script to use: forward slashes, so it can sit in a Python string without escaping.
    std::string scriptPath(const char* name) {
        std::string path = curvytest::tempFile(name).string();
        std::replace(path.begin(), path.end(), '\\', '/');
        return path;
    }

    // A saved document with one layer named `layer`.
    void writeSample(const std::string& path, const char* layer) {
        std::filesystem::remove(path);
        std::filesystem::remove(path + ".bak");
        TestOwner owner;
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Sample", 200.0f, 300.0f);
        document.addLayer(layer);
        ASSERT_TRUE(document.save(path)) << document.lastError();
    }

}

TEST(ScriptModule, aNewDocumentHasNoPathAndSaveNeedsOne) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Fresh", 100.0f, 100.0f);
    const auto result = runOn(document, "print(doc.path)\ndoc.save()");
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.output, "None\n");
    EXPECT_NE(result.error.find("pass a path"), std::string::npos) << result.error;
}

TEST(ScriptModule, saveWritesTheFileAndSaveAsMovesTheDocumentToIt) {
    const std::string first = scriptPath("curvy_script_first.curvy");
    const std::string second = scriptPath("curvy_script_second.curvy");
    for (const std::string& file : {first, second}) {
        std::filesystem::remove(file);
        std::filesystem::remove(file + ".bak");
    }
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Saving", 100.0f, 100.0f);
    const auto result = runOn(document, "doc.add_layer('A')\nprint(doc.is_modified)\nprint(doc.save('" + first + "') == '" + first +
                                            "')\nprint(doc.is_modified, doc.path == '" + first + "')\ndoc.add_layer('B')\ndoc.save()\n"
                                            "doc.save('" + second + "')\nprint(doc.path == '" + second + "')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True\nTrue\nFalse True\nTrue\n");
    EXPECT_TRUE(std::filesystem::exists(first));
    EXPECT_TRUE(std::filesystem::exists(second));

    auto& back = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(back.load(second)) << back.lastError();
    EXPECT_EQ(back.childrenOf().size(), 2u) << "the second save has both layers";
    const std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(second);
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->snapshot.width(), curvy::kSnapshotSide) << "a script's save writes the page snapshot as the editor's does";
    auto& older = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(older.load(first)) << older.lastError();
    EXPECT_EQ(older.childrenOf().size(), 2u) << "doc.save() with no path rewrote the first file after B was added";
    for (const std::string& file : {first, second}) {
        std::filesystem::remove(file);
        std::filesystem::remove(file + ".bak");
    }
}

TEST(ScriptModule, aSaveThatCannotWriteRaises) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Nowhere", 100.0f, 100.0f);
    const auto result = runOn(document, "doc.save('" + scriptPath("curvy_no_such_folder/x/y.curvy") + "')");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("could not save"), std::string::npos) << result.error;
    EXPECT_FALSE(document.hasFilePath());
}

TEST(ScriptModule, openReplacesTheDocumentAndOldHandlesAreGone) {
    const std::string file = scriptPath("curvy_script_open.curvy");
    writeSample(file, "FromFile");
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Target", 100.0f, 100.0f);
    const auto result = runOn(document, "old = doc.add_layer('Old')\ndoc.open('" + file + "', discard_changes=True)\nprint([l.name for l in doc.layers], doc.page_width, doc.path == '" + file +
                                            "', doc.is_modified)\nold.name");
    EXPECT_FALSE(result.ok) << "the layer from before the open is gone";
    EXPECT_NE(result.error.find("no longer exists"), std::string::npos) << result.error;
    EXPECT_EQ(result.output, "['FromFile'] 200.0 True False\n");
    EXPECT_EQ(document.childrenOf().size(), 1u);
    std::filesystem::remove(file);
    std::filesystem::remove(file + ".bak");
}

TEST(ScriptModule, anObjectFromBeforeANewOrAnOpenIsGoneEvenWhenANewOneHasItsId) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Ids", 100.0f, 100.0f);
    // Ids start again, so the first layer of the blank document has the id the old one had.
    auto result = runOn(document, "old = doc.add_layer('Old')\ndoc.new_blank('Fresh', 50, 50)\nnew = doc.add_layer('New')\nprint(old.id == new.id)\nprint(repr(old))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True\nObject(<gone>)\n");
    for (const char* use : {"old.name", "old.remove()", "old.add_circle(1, 1, 1)", "doc.remove_node(old)"}) {
        result = runOn(document, use);
        EXPECT_FALSE(result.ok) << use;
        EXPECT_NE(result.error.find("no longer exists"), std::string::npos) << use << ": " << result.error;
    }
    EXPECT_EQ(document.childrenOf().size(), 1u) << "none of those touched the new layer";
    EXPECT_EQ(document.node(document.childrenOf()[0]).name(), "New");
}

TEST(ScriptModule, openRefusesUnsavedChangesUnlessToldToDiscardThem) {
    const std::string file = scriptPath("curvy_script_refuse.curvy");
    writeSample(file, "FromFile");
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Target", 100.0f, 100.0f);
    auto result = runOn(document, "doc.add_layer('Mine')\ndoc.open('" + file + "')");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("unsaved changes"), std::string::npos) << result.error;
    EXPECT_EQ(document.childrenOf().size(), 1u) << "nothing was replaced";
    EXPECT_EQ(document.node(document.childrenOf()[0]).name(), "Mine");

    EXPECT_TRUE(runOn(document, "doc.open('" + file + "', True)").ok);
    EXPECT_EQ(document.node(document.childrenOf()[0]).name(), "FromFile");
    EXPECT_TRUE(runOn(document, "doc.open('" + file + "')").ok) << "an unmodified document opens without discard_changes";
    std::filesystem::remove(file);
    std::filesystem::remove(file + ".bak");
}

TEST(ScriptModule, openingAFileThatIsMissingOrNotACurvyFileLeavesTheDocumentAlone) {
    const std::string notCurvy = scriptPath("curvy_script_notcurvy.curvy");
    {
        std::ofstream out(notCurvy, std::ios::binary);
        out << "this is not a curvy file";
    }
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Keep", 100.0f, 100.0f);
    ASSERT_TRUE(runOn(document, "doc.add_layer('Stay')").ok);
    for (const std::string& file : {scriptPath("curvy_script_missing.curvy"), notCurvy}) {
        const auto result = runOn(document, "doc.open('" + file + "', True)");
        EXPECT_FALSE(result.ok) << file;
        EXPECT_NE(result.error.find("could not open"), std::string::npos) << result.error;
        ASSERT_EQ(document.childrenOf().size(), 1u) << file;
        EXPECT_EQ(document.node(document.childrenOf()[0]).name(), "Stay");
    }
    std::filesystem::remove(notCurvy);
}

TEST(ScriptModule, editsAfterAnOpenInTheSameScriptAreOneUndoStepOfTheNewDocument) {
    const std::string file = scriptPath("curvy_script_after.curvy");
    writeSample(file, "FromFile");
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Target", 100.0f, 100.0f);
    const auto result = runOn(document, "doc.open('" + file + "')\ndoc.add_layer('A')\ndoc.add_layer('B')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(document.childrenOf().size(), 3u);
    const std::size_t depth = document.undoStack().depth();
    document.undoStack().undo();
    EXPECT_EQ(document.undoStack().depth(), depth - 1);
    EXPECT_EQ(document.childrenOf().size(), 1u) << "both layers added after the open were one step";
    std::filesystem::remove(file);
    std::filesystem::remove(file + ".bak");
}

TEST(ScriptModule, theWindowIsToldWhenAScriptSavesOrOpens) {
    const std::string file = scriptPath("curvy_script_hook.curvy");
    writeSample(file, "FromFile");
    std::vector<bool> told;
    curvytest::sharedConsole().setDocumentFileHook([&told](bool replaced) { told.push_back(replaced); });
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Hook", 100.0f, 100.0f);
    const auto result = runOn(document, "doc.save('" + file + "')\ndoc.open('" + file + "')\ntry:\n    doc.open('x:/no/such.curvy')\nexcept RuntimeError:\n    pass");
    curvytest::sharedConsole().setDocumentFileHook(nullptr);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(told, (std::vector<bool>{false, true})) << "a refused open does not tell the window";
    std::filesystem::remove(file);
    std::filesystem::remove(file + ".bak");
}

TEST(ScriptModule, selectionIsNoneWithoutAnEditorAndRefusesAForeignDocument) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("None", 100.0f, 100.0f);
    auto result = runOn(document, "print(selection, doc.selection)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None None\n");

    curvy::SelectionModel selection(&document);
    ASSERT_TRUE(curvytest::sharedConsole().run("kept = selection", &document, &selection).ok);
    selection.setDocument(nullptr);
    result = curvytest::sharedConsole().run("kept.clear()", &document, nullptr);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("no longer belongs"), std::string::npos);
}

TEST(ScriptModule, theWrangleNodeSampleScriptMakesAWrangleWithDeclaredParameters) {
    std::ifstream in("Resources/samples/scripts/wrangleNode.py");
    ASSERT_TRUE(in.is_open());
    const std::string code((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Wrangle", 100.0f, 100.0f);
    curvy::SelectionModel selection(&document);
    const auto result = curvytest::sharedConsole().run(code, &document, &selection);
    ASSERT_TRUE(result.ok) << result.error;
    const curvy::NodeRef picked = selection.primary();
    ASSERT_TRUE(picked.valid());
    EXPECT_EQ(document.node(picked).typeName(), "wrangle");
    EXPECT_TRUE(document.node(picked).hasFloat("gain"));
    EXPECT_TRUE(document.node(picked).hasFloat("steps"));
    EXPECT_NO_THROW(document.cook(picked));
}

TEST(ScriptModule, checkWrangleNamesTheFirstProblemAndListsTheFunctions) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Wrangle check", 100.0f, 100.0f);
    auto run = [&](const std::string& code) { return runOn(document, "import curvy\n" + code); };
    auto result = run("print(curvy.check_wrangle('y = y + 1;'))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None\n");
    result = run("p = curvy.check_wrangle('x = 1;\\ny = nosuch(x);')\nprint(p[0], type(p[1]).__name__, bool(p[2]))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "2 int True\n");
    result = run("f = dict(curvy.wrangle_functions())\nprint(len(f) > 0, 'sin' in f, f['sin'])");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True True 1\n");
}

TEST(ScriptModule, anObjectsOpacityAndBlendAreParametersOfItsNode) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Effects", 100.0f, 100.0f);
    auto result = runOn(document, "import curvy\nlayer = doc.add_layer('L')\nlayer.opacity = 0.5\nlayer.blend = 'multiply'\n"
                                  "print(layer.opacity, layer.blend, curvy.blend_modes()[:2])");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0.5 Multiply ['Normal', 'Multiply']\n");
    result = runOn(document, "layer = doc.layers[0]\nlayer.opacity = 7\nprint(layer.opacity)\nlayer.blend = 'nosuch'");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("unknown blend mode"), std::string::npos);
    result = runOn(document, "print(doc.layers[0].opacity)");
    EXPECT_EQ(result.output, "1.0\n");
}

TEST(ScriptModule, rampsCanBeAddedPromotedAndListedOnAnAssetDefinitionFromPython) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Ramps", 100.0f, 100.0f);
    const auto result = runOn(document, "box = doc.add_node('subnet', 'box')\nbox.add_spare_ramp('shape', '0 1, 1 0')\nprint(box.shape)\n"
                                        "import jitnodes\nd = jitnodes.assets.AssetDef()\np = d.add_param('profile', ramp='0 0, 1 1')\n"
                                        "print(p.ramp, p.default_ramp)\nprint(d.add_param('amount', 2.0).ramp)\n"
                                        "r = doc.add_node('remap', 'r', parent=box)\nprint(doc.promote_ramp(r, 'ramp'), r.ramp)");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "0 1, 1 0\nTrue 0 0, 1 1\nFalse\nramp parent.ramp\n");
}

TEST(ScriptModule, anAssetParameterObjectFollowsItsParameterWhenTheListChanges) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Params", 100.0f, 100.0f);
    const auto result = runOn(document, R"py(
import jitnodes as jn
d = jn.assets.AssetDef()
first = d.add_param('first', 1.0)
second = d.add_param('second', 2.0)
listed = d.params[1]
for i in range(32):
    d.add_param('extra%d' % i)
first.label = 'A'
d.remove_param('extra0')
second.name = 'other'
print(first.name, d.params[0].label, second.name, listed.default, d.param('first').label)
d.remove_param('first')
print(second.name, repr(first))
try:
    first.label
except jn.StaleHandleError:
    print('stale')
kept = jn.assets.AssetDef().add_param('alone', 3.0)
loose = jn.assets.AssetParam()
loose.name = 'loose'
print(kept.default, loose.name)
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "first A other 2.0 A\nother <AssetParam (removed)>\nstale\n3.0 loose\n");
}

TEST(ScriptModule, jitnodesAnimationLayersAreReachedFromPython) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Layers", 100.0f, 100.0f);
    const auto result = runOn(document, R"py(
import jitnodes as jn
net = jn.Network()
xf = net.add_node('transform', 'mover')
xf.tx = 10
walk = net.add_anim_layer('Walk')
hop = net.add_anim_layer('Hop', jn.AnimLayerMode.replace)
key = jn.Keyframe()
key.value = 4.0
xf.set_layer_keyframes('tx', walk, [key])
print(net.param_value(xf, 'tx'), [l.name for l in net.anim_layers()], xf.anim_layers_of('tx'))
ok, value, why = net.layer_value_for(xf, 'tx', walk, 20.0, 0.0)
print(ok, value)
net.set_anim_layer_muted(walk, True)
print(net.param_value(xf, 'tx'), net.anim_layers()[0].muted)
ok, value, why = net.layer_value_for(xf, 'tx', walk, 20.0, 0.0)
print(ok, why)
print(net.param_combine(xf, 'sx') == jn.ParamCombine.multiply, jn.AnimLayerMode.overlay)
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "14.0 ['Walk', 'Hop'] [1]\nTrue 10.0\n10.0 True\nFalse the layer is muted\nTrue AnimLayerMode.overlay\n");
}

TEST(ScriptModule, theDocumentsAnimationLayersAreEditedAndKeyedFromPython) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Layers", 100.0f, 100.0f);
    const curvy::NodeRef layer = document.addLayer("A");
    const curvy::NodeRef circle = document.addCircle(layer, 50.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    document.setShapeTransform(circle, {{"tx", 10.0f}});
    const std::size_t depth = document.undoStack().depth();
    const auto result = runOn(document, R"py(
c = doc.layers[0].items[0]
xf = doc.transform_target(c, 'local')['node']
walk = doc.add_anim_layer('Walk', 'add')
hop = doc.add_anim_layer('Hop')
doc.rename_anim_layer(hop, 'Jump')
doc.move_anim_layer('Jump', 0)
print([l['name'] for l in doc.anim_layers], doc.anim_layers[1]['mode'])
doc.active_anim_layer = 'Walk'
doc.set_param(xf, 'ty', 3)
print(doc.animated_layers(xf, 'ty'), doc.shape_transform(c)['ty'])
doc.set_key(xf, 'tx', 25)
print(doc.active_anim_layer == walk, doc.keys(xf, 'tx', layer='Walk'), doc.keys(xf, 'tx'), doc.animated_layers(xf, 'tx'))
doc.set_param(xf, 'tx', 30)
print(doc.keys(xf, 'tx', layer='Walk'))
doc.auto_key = True
doc.set_param(xf, 'sy', 2)
doc.auto_key = False
doc.key_transforms([c])
print(doc.animated_layers(xf, 'sy'), doc.animated_layers(xf, 'rot'), doc.keys(xf, 'tx', layer='Walk'))
doc.set_param(xf, 'tx', 25)
doc.set_anim_layer_weight(walk, 0.5)
doc.key_anim_layer_weight(walk, 0.5)
doc.set_anim_layer_weight_keys(walk, [(0, 0.5), (10, 1.0)])
print(doc.anim_layers[1]['weight_keys'])
doc.set_anim_layer_locked(walk)
try:
    doc.set_param(xf, 'tx', 40)
except RuntimeError as e:
    print('refused:', str(e).endswith("tx cannot be set on layer 'Walk': the layer is locked"))
doc.set_anim_layer_locked(walk, False)
doc.set_anim_layer_muted(walk)
doc.set_anim_layer_solo('Jump')
doc.set_anim_layer_solo('Jump', False)
doc.set_anim_layer_muted(walk, False)
doc.set_anim_layer_mode(walk, 'subtract')
doc.set_anim_layer_mode(walk, 'add')
doc.set_anim_layer_weight_keys(walk, [])
doc.set_anim_layer_weight(walk, 1.0)
print(doc.merge_anim_layer('Walk')['into'] == hop, [l['name'] for l in doc.anim_layers], doc.keys(xf, 'tx', layer=hop))
doc.remove_anim_layer('Jump')
doc.active_anim_layer = None
print(doc.anim_layers, doc.active_anim_layer)
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "['Jump', 'Walk'] add\n"
              "[] 3.0\n"
              "True [(0.0, 15.0, 'linear')] [] [1]\n"
              "[(0.0, 20.0, 'linear')]\n"
              "[1] [1] [(0.0, 20.0, 'linear')]\n"
              "[(0.0, 0.5), (10.0, 1.0)]\n"
              "refused: True\n"
              "True ['Jump'] [(0.0, 15.0, 'linear')]\n"
              "[] 0\n");
    EXPECT_EQ(document.undoStack().depth(), depth + 1) << "a script run is one step";
    document.undoStack().undo();
    EXPECT_TRUE(document.animLayers().empty());
    EXPECT_EQ(document.undoStack().depth(), depth);
}

TEST(ScriptModule, animationLayerColoursDuplicatesKeysAndBakeFromPython) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Layers", 100.0f, 100.0f);
    const curvy::NodeRef layer = document.addLayer("A");
    const curvy::NodeRef circle = document.addCircle(layer, 50.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    document.setShapeTransform(circle, {{"tx", 10.0f}});
    const auto result = runOn(document, R"py(
c = doc.layers[0].items[0]
xf = doc.transform_target(c, 'local')['node']
walk = doc.add_anim_layer('Walk', 'add')
print('%06X' % doc.anim_layers[0]['colour'])
doc.set_anim_layer_colour(walk, '#BA68C8')
print('%06X' % doc.anim_layers[0]['colour'])
doc.set_anim_layer_colour('Walk', 0x4DD0E1)
print('%06X' % doc.anim_layers[0]['colour'])
mid = doc.add_anim_layer_above(None)
print([l['name'] for l in doc.anim_layers], doc.active_anim_layer == mid)
doc.active_anim_layer = 'Walk'
doc.set_key(xf, 'tx', 25)
keys = doc.anim_layer_keys('Walk')
print(len(keys), keys[0][1], keys[0][3] == walk)
copy = doc.duplicate_anim_layer('Walk')
print([l['name'] for l in doc.anim_layers], doc.keys(xf, 'tx', layer=copy))
doc.remove_anim_layer(copy)
r = doc.bake_anim_layer('Walk')
print(r['params'], doc.anim_layers, doc.keys(xf, 'tx'))
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "5AB0F0\n"
              "BA68C8\n"
              "4DD0E1\n"
              "['Layer', 'Walk'] True\n"
              "1 tx True\n"
              "['Layer', 'Walk', 'Walk copy'] [(0.0, 15.0, 'linear')]\n"
              "2 [] [(0.0, 25.0, 'linear')]\n");   // two steps: Walk into Layer, Layer into the base
}

TEST(ScriptModule, aNodeReachedThroughChildNetworkIsPartOfTheDocument) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Nested", 100.0f, 100.0f);
    auto result = runOn(document, "outer = doc.add_node('subnet', 'outer')\ninner = outer.child_network().add_node('subnet', 'inner')\n"
                                  "leaf = inner.child_network().add_node('transform', 'leaf')\ndoc.set_param(leaf, 'tx', 4.0)\nprint(leaf.tx)\n"
                                  "print(doc.can_undo())");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "4.0\nTrue\n");
    result = runOn(document, "import jitnodes\nother = jitnodes.Network().add_node('transform', 't')\ndoc.set_param(other, 'tx', 1.0)");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("not in this document's graph"), std::string::npos);
}

TEST(ScriptModule, aWrangleNodesDeclaredLimitsAreReadableFromPython) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Limits", 100.0f, 100.0f);
    const auto result = runOn(document, "w = doc.add_node('wrangle', 'bend')\ndoc.set_string(w, 'code', '| gain = 2(0, 10), steps(1,) |\\ny = y * gain;')\n"
                                        "print(w.float_minimum('gain'), w.float_maximum('gain'), w.float_minimum('steps'), w.float_maximum('steps'))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(True, 0.0) (True, 10.0) (True, 1.0) (False, 0.0)\n");
}

namespace {

    const char* assetPrelude = R"py(
import jitnodes as jn
a = jn.assets
TEXT = '''{ format: "jitnodes-asset", version: 1, type: "pyTestAsset", inputs: 1, promote: { amount: 2 },
  graph: { display: 2, nodes: [
    { id: 1, type: "subnetInput", name: "in", floats: { index: 0 }, inputs: [] },
    { id: 2, type: "transform", name: "xf", expressions: { tx: "parent.amount" }, inputs: [1] } ] } }'''
)py";

}

TEST(ScriptModule, anAssetDefinitionIsEditedRegisteredAndInstancedFromPython) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Assets", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
d = a.AssetDef.from_text(TEXT)
d.label = "Test"
d.category = "Testing"
p = d.params[0]
p.minimum = 0
p.maximum = 5
p.group = "Main"
extra = d.add_param("extra", 1.0, label="Extra")
d.set_script("onCreated", "x = 1")
print(d.name, d.version, [q.name for q in d.params], d.validate() == "", sorted(d.scripts))
d.apply()
info = [i for i in a.list() if i.name == "pyTestAsset"][0]
print(info.label, info.category, info.params, info.embedded, info.instances)

net = jn.Network()
line = net.add_node("line", "line")
inst = net.add_node("pyTestAsset", "inst")
line >> inst
print(inst.amount, inst.float_minimum("amount"), inst.float_maximum("amount"), inst.float_minimum("extra"))
print([i.instances for i in a.list(net) if i.name == "pyTestAsset"])
try:
    a.uninstall("pyTestAsset", net)
except RuntimeError as e:
    print("refused:", "instance" in str(e))

d2 = a.get("pyTestAsset")
d2.params[0].default = 4
d2.apply()
print([i.outdated for i in a.list(net) if i.name == "pyTestAsset"], a.update_instances(net), [i.outdated for i in a.list(net) if i.name == "pyTestAsset"])
net.remove_node(inst)
a.uninstall("pyTestAsset", net)
print(a.has("pyTestAsset"))
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "pyTestAsset 1 ['amount', 'extra'] True ['onCreated']\n"
              "Test Testing ['amount', 'extra'] True 0\n"
              "2.0 (True, 0.0) (True, 5.0) (False, 0.0)\n"
              "[1]\n"
              "refused: True\n"
              "[1] 1 [0]\n"
              "False\n");
}

TEST(ScriptModule, docAssetsUpdateAndUnlockAreUndoStepsOfTheDocument) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("DocAssets", 100.0f, 100.0f);
    auto result = runOn(document, std::string(assetPrelude) + R"py(
d = a.AssetDef.from_text(TEXT.replace("pyTestAsset", "pyDocAsset"))
d.apply()
inst = doc.add_node("pyDocAsset", "inst")
d2 = a.get("pyDocAsset")
d2.params[0].default = 4
d2.apply()
print([i.outdated for i in a.list(inst.network) if i.name == "pyDocAsset"])
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[1]\n");

    const std::size_t before = document.undoStack().depth();
    result = runOn(document, R"py(
print(doc.assets.update_instances("pyDocAsset"), doc.assets.update_instances())
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1 0\n");
    EXPECT_EQ(document.undoStack().depth(), before + 1);
    document.undoStack().undo();
    EXPECT_EQ(document.undoStack().depth(), before);

    result = runOn(document, R"py(
import jitnodes as jn
inst = doc.add_node("pyDocAsset", "second")
count = lambda: [i.instances for i in jn.assets.list(inst.network) if i.name == "pyDocAsset"]
print(count())
doc.assets.unlock(inst)
print(count())
try:
    doc.assets.unlock(doc.add_node("transform", "plain"))
except RuntimeError:
    print("not an instance")
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[2]\n[1]\nnot an instance\n");
    jitnodes::AssetLibrary::instance().uninstall("pyDocAsset");
}

TEST(ScriptModule, aDefinitionIsSavedToAFileAndInstalledAgain) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Assets", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
import os, tempfile
folder = tempfile.mkdtemp()
path = os.path.join(folder, "pyFileAsset.asset.json")
d = a.AssetDef.from_text(TEXT.replace("pyTestAsset", "pyFileAsset"))
try:
    d.save()
except ValueError as e:
    print("needs a path")
d.save(path)
print(d.version, d.source == path, os.path.exists(path), a.get("pyFileAsset").version)
d.save()
print(d.version)
a.uninstall("pyFileAsset")
a.install(path)
print(a.get("pyFileAsset").version, a.get("pyFileAsset").source == path)
count, error = a.install_directory(folder)
print(count, error == "")
a.uninstall("pyFileAsset")
print(a.has("pyFileAsset"))
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "needs a path\n1 True True 1\n2\n2 True\n1 True\nFalse\n");
}

TEST(ScriptModule, theScriptCheckNamesWhatAnEventMayNotDo) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Check", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
def problems(**scripts):
    return [(s, line, col) for s, line, col, message in a.check_scripts(scripts)]

# onFrameChanged may not change its node
print(problems(onFrameChanged="x = node.get_float('amount')\nnode.set_float('amount', x)"))
print(problems(onFrameChanged="n = kwargs['node']\nm = n\nm.set_expression('amount', '1')"))
print(problems(onFrameChanged="kwargs.get('node').amount = 3"))
print(problems(onFrameChanged="for n in node.network().nodes():\n    n.add_tag('x')"))
print(problems(onFrameChanged="node >> other"), problems(onFrameChanged="other >> node"))
print(problems(onFrameChanged="print(node.get_float('amount'), node.name())"))
# things that hide an edit
print(problems(onFrameChanged="getattr(node, name)()"), problems(onFrameChanged="getattr(node, 'get_float')('amount')"))
print(problems(onFrameChanged="exec('1')"), problems(onFrameChanged="setattr(node, 'amount', 1)"))
# helpers in the module
print(problems(module="def poke(n):\n    n.set_float('amount', 1)\ndef double(v):\n    return v * 2", onFrameChanged="module.poke(node)"))
print(problems(module="def poke(n):\n    n.set_float('amount', 1)\ndef double(v):\n    return v * 2", onFrameChanged="print(module.double(2))"))
print(problems(module="def a(n):\n    n.set_float('x', 1)\ndef b(n):\n    a(n)", onFrameChanged="module.b(node)"))
# other events are free, onVersionUpdated may only read old and write fresh
print(problems(onCreated="node.set_float('amount', 1)\nnode.amount = 2"))
print(problems(onVersionUpdated="fresh.set_float('amount', old.get_float('scale') * 2)"))
print(problems(onVersionUpdated="old.set_float('scale', 1)"), problems(onVersionUpdated="print(doc.name)"), problems(onVersionUpdated="network.node(1)"))
print(problems(onVersionUpdated="import curvy"))
# syntax
print(problems(onCreated="def ("))
msg = a.check_scripts({"onFrameChanged": "node.set_float('a', 1)"})[0]
print(msg[3])
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "[('onFrameChanged', 2, 1)]\n"
              "[('onFrameChanged', 3, 1)]\n"
              "[('onFrameChanged', 1, 1)]\n"
              "[('onFrameChanged', 2, 5)]\n"
              "[] [('onFrameChanged', 1, 1)]\n"
              "[]\n"
              "[('onFrameChanged', 1, 1)] []\n"
              "[('onFrameChanged', 1, 1)] [('onFrameChanged', 1, 1)]\n"
              "[('onFrameChanged', 1, 1)]\n"
              "[]\n"
              "[('onFrameChanged', 1, 1)]\n"
              "[]\n"
              "[]\n"
              "[('onVersionUpdated', 1, 1)] [('onVersionUpdated', 1, 7)] [('onVersionUpdated', 1, 1)]\n"
              "[('onVersionUpdated', 1, 1)]\n"
              "[('onCreated', 1, 5)]\n"
              "cannot change this asset (calls set_float)\n");
}

TEST(ScriptModule, aDefinitionWithAScriptThatBreaksTheRulesIsRefused) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Refuse", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
d = a.AssetDef.from_text(TEXT.replace("pyTestAsset", "pyRefusedAsset"))
d.set_script("onFrameChanged", "x = 1\nnode.set_float('amount', x)")
print(d.validate())
try:
    d.apply()
except RuntimeError as e:
    print("apply refused:", str(e).startswith("onFrameChanged 2:1"))
print(a.has("pyRefusedAsset"))
d.set_script("onFrameChanged", "print(node.get_float('amount'))")
print(repr(d.validate()))
d.apply()
print(a.has("pyRefusedAsset"))
a.uninstall("pyRefusedAsset")
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "onFrameChanged 2:1: cannot change this asset (calls set_float)\n"
              "apply refused: True\n"
              "False\n''\nTrue\n");
}

TEST(ScriptModule, aMigrationRestrictionAllowsOnlyTheNewInstance) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Migration", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
a.AssetDef.from_text(TEXT.replace("pyTestAsset", "pyMigAsset")).apply()
net = jn.Network()
old = net.add_node("pyMigAsset", "old")
fresh = net.add_node("pyMigAsset", "fresh")
before = old.amount

def refused(fn):
    try:
        fn()
    except PermissionError:
        return True
    return False

with a.restricted(fresh, "onVersionUpdated"):
    fresh.amount = 4
    print(refused(lambda: setattr(old, "amount", 1)), refused(lambda: net.add_node("line", "x")), refused(lambda: net.clear()))
print(fresh.amount, old.amount == before)
net.remove_node(old)
net.remove_node(fresh)
a.uninstall("pyMigAsset")
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True True True\n4.0 True\n");
}

TEST(ScriptModule, theEventGuardCostsLittleForAllowedEditsAndNothingForReads) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("GuardCost", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
import time
a.AssetDef.from_text(TEXT.replace("pyTestAsset", "pyCostAsset")).apply()
net = jn.Network()
up = net.add_node("line", "up")
inst = net.add_node("pyCostAsset", "inst")
up >> inst
others = [net.add_node("line", "n%d" % i) for i in range(1000)]
targets = others[:100]

def edits():
    start = time.perf_counter()
    for i, n in enumerate(targets):
        n.count = 3 + i % 5
    return time.perf_counter() - start

def reads():
    start = time.perf_counter()
    for n in others:
        n.count
    return time.perf_counter() - start

edits()
reads()
plainEdits = min(edits() for _ in range(3))
plainReads = min(reads() for _ in range(3))
with a.restricted(inst, "onFrameChanged"):
    guardedEdits = min(edits() for _ in range(3))
    guardedReads = min(reads() for _ in range(3))
print("per-edit overhead under 0.5 ms:", (guardedEdits - plainEdits) / len(targets) < 0.0005)
print("reads unchanged:", guardedReads < plainReads * 1.5 + 0.002)
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "per-edit overhead under 0.5 ms: True\nreads unchanged: True\n");
}

TEST(ScriptModule, whileAnEventRunsTheHandlesRefuseEditsToTheAssetAndWhatItReadsFrom) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Guard", 100.0f, 100.0f);
    const auto result = runOn(document, std::string(assetPrelude) + R"py(
a.AssetDef.from_text(TEXT.replace("pyTestAsset", "pyGuardAsset")).apply()
net = jn.Network()
up = net.add_node("line", "up")
inst = net.add_node("pyGuardAsset", "inst")
down = net.add_node("transform", "down")
side = net.add_node("line", "side")
up >> inst >> down

def refused(fn):
    try:
        fn()
    except PermissionError as e:
        return True
    return False

with a.restricted(inst, "onFrameChanged"):
    print(refused(lambda: setattr(inst, "amount", 3)),
          refused(lambda: inst.set_float("amount", 3)),
          refused(lambda: setattr(up, "count", 9)),
          refused(lambda: up.set_float("count", 9)),
          refused(lambda: net.disconnect(inst, 0)),
          refused(lambda: inst.disconnect(0)))
    # downstream, unrelated nodes and new nodes may change
    down.tx = 3
    side.count = 4
    new = net.add_node("line", "new")
    new >> down
    print(refused(lambda: a.update_instances(net)), refused(lambda: a.uninstall("pyGuardAsset")))
    print(down.tx, side.count, "new" in net)
inst.amount = 3
up.count = 9
print(inst.amount, up.count)

with a.restricted(inst, "onVersionUpdated"):
    print(refused(lambda: setattr(down, "tx", 1)), refused(lambda: net.add_node("line", "x")), refused(lambda: net.clear()))
print(down.tx)

with a.restricted(inst, "onFrameChanged"):
    try:
        with a.restricted(inst, "onFrameChanged"):
            print("nested ran")
    except RuntimeError as e:
        print("not twice:", "already running" in str(e))
with a.restricted(inst, "onCreated"):
    inst.amount = 5
print(inst.amount, refused(lambda: None))
net.remove_node(inst)
a.uninstall("pyGuardAsset")
)py");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "True True True True True True\n"
              "True True\n"
              "3.0 4.0 True\n"
              "3.0 9.0\n"
              "True True True\n"
              "3.0\n"
              "not twice: True\n"
              "5.0 False\n");
}

TEST(ScriptModule, rulerOrigin) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Origin", 100.0f, 100.0f);
    auto result = runOn(document, "print(doc.ruler_origin)\ndoc.ruler_origin = (10, 20.5)\nprint(doc.ruler_origin)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(0.0, 0.0)\n(10.0, 20.5)\n");
    EXPECT_EQ(document.rulerOrigin(), (curvy::RulerOrigin{10.0, 20.5}));
    EXPECT_FALSE(runOn(document, "doc.ruler_origin = (float('nan'), 0)").ok);
}

TEST(ScriptModule, theAnimationsFrameRangeWorkRangeAndFrameRate) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Frames", 100.0f, 100.0f);
    auto result = runOn(document,
                        "print(doc.frame_range, doc.work_range, doc.fps)\n"
                        "doc.frame_range = (1, 120)\n"
                        "doc.work_range = (40, 60)\n"
                        "doc.fps = 30\n"
                        "print(doc.frame_range, doc.work_range, doc.fps)\n"
                        "doc.work_range = None\n"
                        "print(doc.work_range)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(0, 48) None 24.0\n(1, 120) (40, 60) 30.0\nNone\n");
    EXPECT_EQ(document.frameRange(), (curvy::FrameRange{1, 120}));
    EXPECT_FALSE(runOn(document, "doc.frame_range = (10, 10)").ok);
    EXPECT_FALSE(runOn(document, "doc.work_range = (5, 4)").ok);
    EXPECT_FALSE(runOn(document, "doc.fps = 0").ok);
    EXPECT_EQ(document.frameRate(), 30.0);
}

TEST(ScriptModule, readsRetimesDeletesAndHoldsKeysInFrames) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Keys", 100.0f, 100.0f);
    const std::size_t depth = document.undoStack().depth();
    auto result = runOn(document,
                        "import jitnodes\n"
                        "layer = doc.add_layer('A')\n"
                        "x = layer.node\n"
                        "a = jitnodes.Keyframe()\na.time = 0.0\na.value = 1.0\n"
                        "b = jitnodes.Keyframe()\nb.time = 0.5\nb.value = 3.0\n"
                        "x.set_keyframes('tx', [a, b])\n"
                        "print(doc.keys(x, 'tx'))\n"
                        "print([(p, f) for n, p, f in doc.retime_keys([(x, 'tx', 12)], offset=6)])\n"
                        "print(doc.set_key_interp([(x, 'tx', 0)], 'constant'), doc.keys(x, 'tx')[0][2])\n"
                        "print(doc.delete_keys([(x, 'tx', 0), (x, 'tx', 18)]), doc.keys(x, 'tx'))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "[(0.0, 1.0, 'linear'), (12.0, 3.0, 'linear')]\n"
              "[('tx', 18.0)]\n"
              "1 constant\n"
              "2 []\n");
    EXPECT_EQ(document.undoStack().depth(), depth + 1) << "a script run is one undo step";
    EXPECT_FALSE(runOn(document, "doc.set_key_interp([], 'cubic')").ok);
    EXPECT_FALSE(runOn(document, "doc.delete_keys([(1, 2)])").ok);
}

TEST(ScriptModule, setsAnExposureOverFrames) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Expose", 100.0f, 100.0f);
    const std::size_t depth = document.undoStack().depth();
    auto result = runOn(document,
                        "layer = doc.add_layer('A')\n"
                        "x = layer.node\n"
                        "print(doc.set_exposure(x, 'rot', 4, 7, 30))\n"
                        "print(doc.keys(x, 'rot'))\n"
                        "print(doc.set_exposure(x, 'tx', 1, 2, 5, held=False), [k[0] for k in doc.keys(x, 'tx')])");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "True\n"
              "[(4.0, 30.0, 'constant'), (8.0, 0.0, 'constant')]\n"
              "True [1.0, 2.0]\n");
    EXPECT_EQ(document.undoStack().depth(), depth + 1);
    EXPECT_FALSE(runOn(document, "doc.set_exposure(doc.layers[0].node, 'rot', 5, 4, 1)").ok);
    EXPECT_FALSE(runOn(document, "doc.set_exposure(doc.layers[0].node, 'nothing', 1, 2, 1)").ok);
    result = runOn(document, "n = doc.layers[0].node\nprint(n.name(), n.id == doc.layers[0].id, n.get_float('sx'))");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "A True 1.0\n") << "an object's node carries its transform";
}

TEST(ScriptModule, easesKeysAndReadsAndSetsBezierHandlesInFrames) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Keys", 100.0f, 100.0f);
    const std::size_t depth = document.undoStack().depth();
    auto result = runOn(document,
                        "import jitnodes\n"
                        "layer = doc.add_layer('A')\n"
                        "x = layer.node\n"
                        "keys = []\n"
                        "for t, v in [(0.0, 0.0), (1.0, 24.0), (2.0, 0.0)]:\n"
                        "    k = jitnodes.Keyframe()\n    k.time = t\n    k.value = v\n    keys.append(k)\n"
                        "x.set_keyframes('tx', keys)\n"
                        "print(doc.ease_keys([(x, 'tx', 24)], ease_out=False, influence=0.75))\n"
                        "print([k[2] for k in doc.keys(x, 'tx')])\n"
                        "h = doc.key_handles(x, 'tx')\n"
                        "print(h[0]['out_slope'], h[1]['in_slope'], h[1]['in_influence'], h[1]['tangent'])\n"
                        "print(doc.set_key_handles([(x, 'tx', 0)], out_slope=2.0, out_influence=1.5))\n"
                        "h = doc.key_handles(x, 'tx')\n"
                        "print(h[0]['out_slope'], h[0]['out_influence'])\n"
                        "print(doc.set_key_handles([(x, 'tx', 48)], tangent='auto'), doc.keys(x, 'tx')[2][2], doc.key_handles(x, 'tx')[2]['tangent'])\n"
                        "print(doc.set_key_interp([(x, 'tx', 24)], 'bezier'), [k[2] for k in doc.keys(x, 'tx')])");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "1\n"
              "['bezier', 'linear', 'linear']\n"   // easing into the middle key makes the segment before it bezier
              "1.0 0.0 0.75 free\n"                // the far end keeps the linear slope: 24 over 24 frames
              "1\n"
              "2.0 1.0\n"                          // influence clamped to 1
              "1 bezier auto\n"                    // an automatic key makes the segments on both sides bezier
              "0 ['bezier', 'bezier', 'bezier']\n");
    EXPECT_EQ(document.undoStack().depth(), depth + 1) << "a script run is one undo step";
    EXPECT_FALSE(runOn(document, "doc.set_key_handles([], tangent='flat')").ok);
}

TEST(ScriptModule, keysTransformsAndSwitchesAutoKey) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Keys", 100.0f, 100.0f);
    document.setTime(0.5);
    auto result = runOn(document,
                        "layer = doc.add_layer('A')\n"
                        "print(doc.auto_key, doc.key_transforms([layer]), doc.key_transforms([layer]))\n"
                        "layer.set_transform(tx=8)\n"
                        "print(doc.unkey_transforms([layer]), doc.unkey_transforms([layer]), layer.transform['tx'])\n"
                        "doc.auto_key = True\n"
                        "layer.set_transform(rot=45)\n"
                        "print(doc.auto_key, doc.unkey_transforms([layer]), layer.transform['rot'])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False 1 0\n1 0 8.0\nTrue 1 45.0\n") << "removing the last key leaves the value it had";
    EXPECT_TRUE(document.autoKey());
}

TEST(ScriptModule, makesAnOutputNodeAndRendersItsFramesToDisk) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Render", 20.0f, 10.0f);
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyScriptRender";
    std::filesystem::remove_all(folder);
    const std::string pattern = (folder / "s.$F4.exr").generic_string();
    auto result = runOn(document,
                        "print(doc.output_node)\n"
                        "doc.add_layer('A')\n"
                        "out = doc.ensure_output_node('" + pattern + "')\n"
                        "out['end'] = 1\n"
                        "print(doc.output_node == out, doc.ensure_output_node('x.exr') == out)\n"
                        "print([p.rsplit('/', 1)[-1] for p in doc.render_output()])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None\nTrue True\n['s.0000.exr', 's.0001.exr']\n");
    EXPECT_TRUE(std::filesystem::exists(folder / "s.0001.exr"));
    const std::string other = (folder / "t.$F4.exr").generic_string();
    result = runOn(document, "print([p.rsplit('/', 1)[-1] for p in doc.render_output(path='" + other + "', start=3, end=7, step=2)])\n"
                             "print(doc.output_node['end'], doc.output_node['path'] == '" + pattern + "')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['t.0003.exr', 't.0005.exr', 't.0007.exr']\n1.0 True\n") << "the overrides leave the node alone";
    document.addArtboard(BLRect(50.0, 0.0, 7.0, 5.0), "Back");
    result = runOn(document, "doc.render_output(path='" + other + "', start=0, end=0, artboard='Back')\n"
                             "doc.render_output(path='" + other + "', start=1, end=1, motion_blur=True, samples=2)\n"
                             "doc.render_output(path='" + other + "', start=2, end=2, renderer='8bit')\n"
                             "try:\n    doc.render_output(renderer='16bit')\nexcept ValueError as e:\n    print(e)\n"
                             "try:\n    doc.render_output(artboard='Nope')\nexcept RuntimeError as e:\n    print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "the renderer is '8bit' or 'float'\nthere is no artboard named \"Nope\"\n");
    EXPECT_EQ(jitnodes::ExrImage::read((folder / "t.0000.exr").u8string()).toFloatImage().width, 7);
    EXPECT_FALSE(runOn(document, "doc.output_node['step'] = 0\ndoc.render_output()").ok);
    std::filesystem::remove_all(folder);
}

namespace {

    // A registry and key map like the editor's, wired into curvy.commands for one test.
    class CommandHostFixture : public curvy::ScriptCommandHost {
    public:
        CommandHostFixture() {
            registry.add(commandOwner.component(), "edit.undo", "Undo", "Edit", [] {}).bindings = {{"global", newui::vkLetterZ, newui::kmCtrl}};
            registry.add(commandOwner.component(), "edit.redo", "Redo", "Edit", [] {}).bindings = {{"global", newui::vkLetterY, newui::kmCtrl}, {"global", newui::vkLetterZ, newui::kmCtrl | newui::kmShift}};
            registry.add(commandOwner.component(), "edit.selectAll", "Select all", "Select", [this] { ++selectAllRuns; }).bindings = {{"canvas", newui::vkLetterA, newui::kmCtrl}};
            curvy::CommandRegistry::Entry& needsDocument = registry.add(commandOwner.component(), "view.fitPage", "Fit page", "View", [this] { ++fitRuns; });
            needsDocument.enabled = [this] { return documentOpen; };
            keys.setDefaults(registry);
            curvy::setScriptCommandHost(this);
        }
        ~CommandHostFixture() override { curvy::clearScriptCommandHost(this); }

        curvy::CommandRegistry& commandRegistry() override { return registry; }
        curvy::KeyMap& keyMap() override { return keys; }
        bool runCommand(const std::string& id) override { return registry.run(id); }
        void keyMapChanged() override { ++keyChanges; }
        std::string addScriptCommand(const std::string& id, const std::string& title, const std::string& category, const std::string& context,
                                     const std::string& key) override {
            if (registry.has(id)) {
                return "'" + id + "' is a built-in command";
            }
            added.push_back(id + "|" + title + "|" + category + "|" + context + "|" + key);
            return {};
        }
        std::string removeScriptCommand(const std::string& id) override {
            if (registry.has(id)) {
                return "'" + id + "' is a built-in command";
            }
            const auto found = std::find_if(added.begin(), added.end(), [&id](const std::string& line) { return line.compare(0, id.size() + 1, id + "|") == 0; });
            if (found == added.end()) {
                return "no command '" + id + "'";
            }
            added.erase(found);
            removed.push_back(id);
            return {};
        }

        TestOwner commandOwner;
        curvy::CommandRegistry registry;
        curvy::KeyMap keys;
        std::vector<std::string> added;
        std::vector<std::string> removed;
        int selectAllRuns = 0, fitRuns = 0, keyChanges = 0;
        bool documentOpen = false;
    };

}

TEST(ScriptModule, commandsListAndDescribeTheRegistry) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.commands as commands\n"
                        "print([c.id for c in commands.list()])\n"
                        "print([c.id for c in commands.list('select')])\n"
                        "c = commands.get('edit.redo')\n"
                        "print(c.title, c.category, c.enabled, c.shortcuts)\n"
                        "print(commands.get('view.fitPage').enabled, commands.contexts()[:2])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "['edit.undo', 'edit.redo', 'edit.selectAll', 'view.fitPage']\n"
              "['edit.selectAll']\n"
              "Redo Edit True {'global': ['Ctrl+Y', 'Ctrl+Shift+Z']}\n"
              "False ['global', 'canvas']\n");
    EXPECT_FALSE(runOn(document, "curvy.commands.get('nope')").ok);
}

TEST(ScriptModule, commandsRunAndRefuseWhatCannotRun) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    EXPECT_TRUE(runOn(document, "curvy.commands.run('edit.selectAll')").ok);
    EXPECT_EQ(fixture.selectAllRuns, 1);
    auto disabled = runOn(document, "curvy.commands.run('view.fitPage')");
    EXPECT_FALSE(disabled.ok);
    EXPECT_NE(disabled.error.find("not available"), std::string::npos) << disabled.error;
    fixture.documentOpen = true;
    EXPECT_TRUE(runOn(document, "curvy.commands.run('view.fitPage')").ok);
    EXPECT_EQ(fixture.fitRuns, 1);
    EXPECT_FALSE(runOn(document, "curvy.commands.run('nope')").ok);
    auto undo = runOn(document, "curvy.commands.run('edit.undo')");
    EXPECT_FALSE(undo.ok) << "undo and redo go through doc.undo() so the run stays one step";
    EXPECT_NE(undo.error.find("doc.undo"), std::string::npos) << undo.error;
}

TEST(ScriptModule, commandsReadAndChangeShortcuts) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document,
                        "c = curvy.commands\n"
                        "print(c.shortcut('edit.redo'), c.shortcut('edit.selectAll'), c.shortcut('edit.selectAll', 'global'))\n"
                        "c.set_shortcut('view.fitPage', 'Ctrl+0')\n"
                        "c.set_shortcut('edit.redo', ['F5', 'Ctrl+Shift+R'])\n"
                        "print(c.shortcut('view.fitPage'), c.shortcut('edit.redo'))\n"
                        "c.set_shortcut('edit.selectAll', '', 'canvas')\n"
                        "print(c.shortcut('edit.selectAll'), c.get('edit.redo').shortcuts)\n"
                        "c.reset('edit.redo')\n"
                        "print(c.shortcut('edit.redo'))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "['Ctrl+Y', 'Ctrl+Shift+Z'] ['Ctrl+A'] []\n"
              "['Ctrl+0'] ['F5', 'Ctrl+Shift+R']\n"
              "[] {'global': ['F5', 'Ctrl+Shift+R']}\n"
              "['Ctrl+Y', 'Ctrl+Shift+Z']\n");
    EXPECT_EQ(fixture.keyChanges, 4) << "the window is told after each change (to re-bind and save)";
    EXPECT_TRUE(fixture.keys.isOverridden("view.fitPage"));
    EXPECT_FALSE(fixture.keys.isOverridden("edit.redo"));
}

TEST(ScriptModule, commandsRejectBadShortcuts) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    for (const char* code : {"curvy.commands.set_shortcut('edit.redo', 'Esc')", "curvy.commands.set_shortcut('edit.redo', 'Ctrl+')",
                             "curvy.commands.set_shortcut('edit.redo', 'Space')", "curvy.commands.set_shortcut('nope', 'F5')",
                             "curvy.commands.set_shortcut('edit.redo', 'F5', 'nowhere')", "curvy.commands.shortcut('edit.redo', 'nowhere')",
                             "curvy.commands.reset('nope')"}) {
        EXPECT_FALSE(runOn(document, code).ok) << code;
    }
    EXPECT_EQ(fixture.keyChanges, 0);
    EXPECT_FALSE(fixture.keys.isOverridden("edit.redo"));
}

TEST(ScriptModule, aCommandGivesTheLabelItReportsNow) {
    CommandHostFixture fixture;
    std::string reported = "Keys";
    fixture.registry.add(fixture.commandOwner.component(), "timeline.curves", "Curves / keys", "Timeline", [] {}).label = [&reported] { return reported; };
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document, "print(repr(curvy.commands.get('timeline.curves').label), repr(curvy.commands.get('edit.redo').label))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "'Keys' ''\n");
    reported = "Curves";
    result = runOn(document, "print(curvy.commands.get('timeline.curves').label)");
    EXPECT_EQ(result.output, "Curves\n");
}

namespace {

    // A ring set like the editor's, wired into curvy.rings for one test.
    class RingsHostFixture : public curvy::ScriptRings {
    public:
        RingsHostFixture() {
            rings.fromText(R"({ version: 1, contexts: { page: "ring.create", workspace: "ring.document" }, rings: [
                { id: "ring.create", title: "Create", caption: "Options...", hub: "dialog.shape", slots: [
                    { label: "Rect", key: "R", command: "tool.rect" }, null, { label: "Line", key: "L", command: "tool.line", options: "options.line" } ] },
                { id: "ring.document", title: "Document", slots: [ { label: "Open", key: "O", command: "file.open" } ] },
                { id: "ring.timeline", title: "{timeline}", openAt: "parent", bottomSlot: 0, dynamic: "assets", slots: [ { label: "Key", key: "K", command: "timeline.key" } ] } ] })");
            curvy::setScriptRingsHost(this);
        }
        ~RingsHostFixture() override { curvy::clearScriptRingsHost(this); }

        curvy::RingSet& ringSet() override { return rings; }
        void ringsChanged() override { ++changes; }

        curvy::RingSet rings;
        int changes = 0;
    };

}

TEST(ScriptModule, ringsListAndGetDescribeTheRings) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "print([r.id for r in rings.list()])\n"
                        "r = rings.get('ring.create')\n"
                        "print(r.title, r.caption, r.hub, r.open_at, r.bottom_slot, r.overridden)\n"
                        "print(r.slots)\n"
                        "s = r.slots[2]\n"
                        "print(s.label, s.key, s.command, s.options)\n"
                        "t = rings.get('ring.timeline')\n"
                        "print(t.title, t.open_at, t.bottom_slot, repr(t.dynamic), repr(r.dynamic))\n"
                        "print(rings.contexts())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "['ring.create', 'ring.document', 'ring.timeline']\n"
              "Create Options... dialog.shape pointer -1 False\n"
              "[Slot('Rect', 'tool.rect'), None, Slot('Line', 'tool.line')]\n"
              "Line L tool.line options.line\n"
              "{timeline} parent 0 'assets' ''\n"
              "{'page': 'ring.create', 'workspace': 'ring.document'}\n");
    EXPECT_FALSE(runOn(document, "curvy.rings.get('ring.nope')").ok);
    EXPECT_EQ(fixture.changes, 0);
}

TEST(ScriptModule, ringsSetSlotChangesOneSlotAndKeepsTheShippedOne) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "rings.set_slot('ring.create', 1, 'tool.ellipse', label='Ellipse', key='E')\n"
                        "rings.set_slot('ring.create', 0)\n"
                        "r = rings.get('ring.create')\n"
                        "print(r.slots, r.overridden)\n"
                        "print(rings.get('ring.create', shipped=True).slots)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "[None, Slot('Ellipse', 'tool.ellipse'), Slot('Line', 'tool.line')] True\n"
              "[Slot('Rect', 'tool.rect'), None, Slot('Line', 'tool.line')]\n");
    EXPECT_EQ(fixture.changes, 2);
    EXPECT_EQ(fixture.rings.find("ring.create")->slots[1].key, "E");
    for (const char* code : {"curvy.rings.set_slot('ring.nope', 0, 'a.b')", "curvy.rings.set_slot('ring.create', 12, 'a.b')",
                             "curvy.rings.set_slot('ring.create', 1, 'a.b', key='L')", "curvy.rings.set_slot('ring.create', 1, 'a.b', key='ab')"}) {
        EXPECT_FALSE(runOn(document, code).ok) << code;
    }
    EXPECT_EQ(fixture.changes, 2);
}

TEST(ScriptModule, ringsSetRingChangesTheHub) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "rings.set_ring('ring.create', title='Make', hub='dialog.other')\n"
                        "r = rings.get('ring.create')\n"
                        "print(r.title, r.caption, r.hub)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Make Options... dialog.other\n");
    EXPECT_EQ(fixture.changes, 1);
    EXPECT_FALSE(runOn(document, "curvy.rings.set_ring('ring.nope', title='X')").ok);
}

TEST(ScriptModule, ringsSetContextMakesAPlaceOpenAnotherRing) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "rings.set_context('page', 'ring.document')\n"
                        "print(rings.contexts()['page'])\n"
                        "rings.reset_context('page')\n"
                        "print(rings.contexts()['page'])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "ring.document\nring.create\n");
    EXPECT_EQ(fixture.changes, 2);
    for (const char* code : {"curvy.rings.set_context('nowhere', 'ring.create')", "curvy.rings.set_context('page', 'ring.nope')",
                             "curvy.rings.reset_context('nowhere')"}) {
        EXPECT_FALSE(runOn(document, code).ok) << code;
    }
}

TEST(ScriptModule, ringsResetPutsOneRingOrAllBack) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "rings.set_slot('ring.create', 0, 'tool.star', label='Star')\n"
                        "rings.set_slot('ring.document', 0, 'file.save', label='Save')\n"
                        "rings.reset('ring.create')\n"
                        "print(rings.get('ring.create').overridden, rings.get('ring.document').overridden)\n"
                        "rings.reset_all()\n"
                        "print(rings.get('ring.document').overridden)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "False True\nFalse\n");
    EXPECT_EQ(fixture.changes, 4);
    EXPECT_FALSE(runOn(document, "curvy.rings.reset('ring.nope')").ok);
}

TEST(ScriptModule, ringsProblemsListWhatReadingFound) {
    RingsHostFixture fixture;
    fixture.rings.overridesFromText(R"({ contexts: { nowhere: "ring.create" } })");
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document, "p = curvy.rings.problems()\nprint(len(p), p[0][2], 'nowhere' in p[0][1])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1 error True\n");
}

TEST(ScriptModule, ringsAddAndRemoveRingsOfYourOwn) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "rings.add_ring('ring.mine')\n"
                        "m = rings.get('ring.mine')\n"
                        "print(m.title, m.slots, m.user, rings.get('ring.create').user)\n"
                        "rings.set_slot('ring.mine', 0, 'tool.star', label='Star', key='S')\n"
                        "rings.add_ring('ring.copy', copy_of='ring.create', caption='More')\n"
                        "c = rings.get('ring.copy')\n"
                        "print(c.title, c.caption, c.hub, c.slots)\n"
                        "rings.set_slot('ring.document', 0, 'ring.mine', label='Mine')\n"
                        "rings.set_context('tracing', 'ring.mine')\n"
                        "rings.remove_ring('ring.mine')\n"
                        "print([r.id for r in rings.list()], rings.get('ring.document').slots, 'tracing' in rings.contexts())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "mine [] True False\n"
              "Create More dialog.shape [Slot('Rect', 'tool.rect'), None, Slot('Line', 'tool.line')]\n"
              "['ring.create', 'ring.document', 'ring.timeline', 'ring.copy'] [None] False\n");
    EXPECT_EQ(fixture.changes, 6);
    for (const char* code : {"curvy.rings.add_ring('mine')", "curvy.rings.add_ring('ring.create')", "curvy.rings.add_ring('ring.x', copy_of='ring.nope')",
                             "curvy.rings.remove_ring('ring.create')", "curvy.rings.remove_ring('ring.nope')"}) {
        EXPECT_FALSE(runOn(document, code).ok) << code;
    }
    EXPECT_EQ(fixture.changes, 6);
}

TEST(ScriptModule, ringsExportAndImportARingFileAndListTheDifferences) {
    RingsHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    const std::string file = (std::filesystem::temp_directory_path() / "curvyTests_scriptRingFile.json5").generic_u8string();
    auto result = runOn(document,
                        "import curvy.rings as rings\n"
                        "rings.set_context('page', 'ring.document')\n"
                        "rings.add_ring('ring.mine')\n"
                        "print([(k, i) for k, i, _ in rings.differences()])\n"
                        "rings.export_file('" + file + "')\n"
                        "rings.reset_all()\n"
                        "print(rings.differences())\n"
                        "rings.import_file('" + file + "')\n"
                        "print([(k, i) for k, i, _ in rings.differences()])\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "[('yours', 'ring.mine'), ('context', 'page')]\n"
              "[]\n"
              "[('yours', 'ring.mine'), ('context', 'page')]\n");
    EXPECT_EQ(fixture.changes, 4);
    std::filesystem::remove(std::filesystem::u8path(file));
    EXPECT_FALSE(runOn(document, "curvy.rings.import_file('" + file + "')").ok) << "the file is gone";
    EXPECT_EQ(fixture.changes, 4);
}

TEST(ScriptModule, aSwitchCommandSaysWhetherItIsOn) {
    CommandHostFixture fixture;
    bool on = true;
    fixture.registry.add(fixture.commandOwner.component(), "snap.toggle", "Snapping on / off", "Trace", [] {}).checked = [&on] { return on; };
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document, "print(curvy.commands.get('snap.toggle').checked, curvy.commands.get('edit.redo').checked)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True None\n");
    on = false;
    result = runOn(document, "print(curvy.commands.get('snap.toggle').checked)");
    EXPECT_EQ(result.output, "False\n");
}

TEST(ScriptModule, ringsWithoutAWindowSaySo) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Rings", 100.0f, 100.0f);
    const auto result = runOn(document, "curvy.rings.list()");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("ring menus are not available"), std::string::npos) << result.error;
}

namespace {

    // A scrub set like the editor's, wired into curvy.scrubs for one test. Make it after a document: making one registers the node types the
    // set checks its entries against. scrubsChanged gives the document the new entries, as the window does.
    class ScrubsHostFixture : public curvy::ScriptScrubs {
    public:
        explicit ScrubsHostFixture(curvy::SketchDocument& document) : document_(document) {
            scrubs.fromText(R"({ version: 1, types: {
                curvyStroke: [ { key: "O", param: "opacity", name: "Opacity", rate: 0.004, snaps: [0, 0.5, 1] }, { key: "H", group: "color", channel: "hue" },
                               { key: "W", param: "width", name: "Width", range: [0.5, 40], rate: 0.08, unit: " pt", digits: 1, part: "outline" } ],
                curvyFill: [ { key: "O", param: "opacity", name: "Opacity", rate: 0.004 } ],
                circle: [ { key: "R", param: "radius", name: "Radius", low: 0.5, rate: 0.5 } ] } })");
            document_.setScrubTypes(scrubs.shared());
            curvy::setScriptScrubsHost(this);
        }
        ~ScrubsHostFixture() override { curvy::clearScriptScrubsHost(this); }

        curvy::ScrubSet& scrubSet() override { return scrubs; }
        void scrubsChanged() override {
            ++changes;
            document_.setScrubTypes(scrubs.shared());
        }

        curvy::ScrubSet scrubs{jitnodes::NodeRegistry::instance()};
        int changes = 0;

    private:
        curvy::SketchDocument& document_;
    };

}

TEST(ScriptModule, scrubsTypesAndEntriesDescribeTheSet) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "print(scrubs.types())\n"
                        "print(scrubs.entries('curvyStroke'))\n"
                        "w = scrubs.entries('curvyStroke')[2]\n"
                        "print(w.id, w.key, w.param, repr(w.channel), w.name, w.low, w.high, w.rate, w.scale, repr(w.unit), w.digits, w.snaps, w.part, w.overridden)\n"
                        "h = scrubs.entries('curvyStroke')[1]\n"
                        "print(h.id, h.param, h.channel, h.name, h.low, repr(h.part))\n"
                        "r = scrubs.entries('circle')[0]\n"
                        "print(r.low, r.high)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "['circle', 'curvyFill', 'curvyStroke']\n"
              "[Entry('opacity', 'O'), Entry('color_hue', 'H'), Entry('width', 'W')]\n"
              "width W width '' Width 0.5 40.0 0.08 None ' pt' 1 None outline False\n"
              "color_hue color hue None None ''\n"
              "0.5 None\n");
    const auto unknown = runOn(document, "curvy.scrubs.entries('noSuchNode')");
    EXPECT_FALSE(unknown.ok);
    EXPECT_NE(unknown.error.find("no node type 'noSuchNode'"), std::string::npos) << unknown.error;
    EXPECT_EQ(fixture.changes, 0);
}

TEST(ScriptModule, scrubsSetEntryChangesTheGivenFieldsAndTheChipFollows) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "scrubs.set_entry('circle', 'radius', key='s', name='Size')\n"
                        "r = scrubs.entries('circle')[0]\n"
                        "print(r.key, r.name, r.rate, r.overridden)\n"
                        "print(scrubs.entries('circle', shipped=True)[0].key)\n"
                        "c = doc.add_layer('L').add_circle(50, 50, 10, (1, 0, 0, 1))\n"
                        "print([(s['key'], s['label']) for s in doc.scrubs(c, 'fill')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "S Size 0.5 True\n"
              "R\n"
              "[('S', 'Size'), ('O', 'Opacity')]\n");
    EXPECT_EQ(fixture.changes, 1);
    for (const char* refused : {"curvy.scrubs.set_entry('curvyStroke', 'width', key='O')", "curvy.scrubs.set_entry('curvyStroke', 'width', rate=0)",
                                "curvy.scrubs.set_entry('curvyStroke', 'width', key='WW')", "curvy.scrubs.set_entry('curvyStroke', 'width', colour=1)",
                                "curvy.scrubs.set_entry('curvyStroke', 'width', part='middle')", "curvy.scrubs.set_entry('curvyStroke', 'girth', key='G')",
                                "curvy.scrubs.set_entry('curvyStroke', 'width', name=None)"}) {
        const auto bad = runOn(document, refused);
        EXPECT_FALSE(bad.ok) << refused;
        EXPECT_NE(bad.error.find("ValueError"), std::string::npos) << refused << ": " << bad.error;
    }
    EXPECT_EQ(fixture.changes, 1) << "a refused change changes nothing";
}

TEST(ScriptModule, scrubsRemoveEntryTakesAnEntryAway) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "scrubs.remove_entry('curvyStroke', 'color_hue')\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['O', 'W']\n");
    EXPECT_FALSE(runOn(document, "curvy.scrubs.remove_entry('curvyStroke', 'color_hue')").ok);
    EXPECT_EQ(fixture.changes, 1);
}

TEST(ScriptModule, scrubsMoveEntryReordersTheChipAndAvailableListsWhatCanBeAdded) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "scrubs.move_entry('curvyStroke', 'width', 0)\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')])\n"
                        "a = scrubs.available('curvyStroke')\n"
                        "print('miter' in a, 'width' in a, 'color_saturation' in a, 'r' in a)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['W', 'O', 'H']\nTrue False True False\n");
    EXPECT_FALSE(runOn(document, "curvy.scrubs.move_entry('curvyStroke', 'nothing', 0)").ok);
    EXPECT_FALSE(runOn(document, "curvy.scrubs.move_entry('curvyStroke', 'width', 9)").ok);
    EXPECT_EQ(fixture.changes, 1);
}

TEST(ScriptModule, scrubsResetPutsATypeOrOneEntryBack) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "scrubs.set_entry('curvyStroke', 'width', key='T')\n"
                        "scrubs.set_entry('curvyStroke', 'miter', key='M')\n"
                        "scrubs.remove_entry('curvyStroke', 'opacity')\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')])\n"
                        "scrubs.reset('curvyStroke', 'width')\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')])\n"
                        "scrubs.reset('curvyStroke')\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['H', 'T', 'M']\n['H', 'W', 'M']\n['O', 'H', 'W']\n");
    EXPECT_FALSE(runOn(document, "curvy.scrubs.reset('noSuchNode')").ok);
}

TEST(ScriptModule, scrubsResetAllPutsEveryTypeBack) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "scrubs.set_entry('curvyStroke', 'width', key='T')\n"
                        "scrubs.remove_entry('circle', 'radius')\n"
                        "scrubs.reset_all()\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')], [e.key for e in scrubs.entries('circle')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['O', 'H', 'W'] ['R']\n");
    EXPECT_FALSE(fixture.scrubs.hasOverrides());
    EXPECT_EQ(fixture.changes, 3);
}

TEST(ScriptModule, scrubsDifferencesAndAScrubFileInAndOut) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    const std::string path = (std::filesystem::temp_directory_path() / "curvyTests_scriptScrubs.json5").generic_u8string();
    auto result = runOn(document,
                        "import curvy.scrubs as scrubs\n"
                        "scrubs.set_entry('curvyStroke', 'width', key='T')\n"
                        "print(scrubs.differences())\n"
                        "scrubs.export_file('" + path + "')\n"
                        "scrubs.reset_all()\n"
                        "print(scrubs.differences())\n"
                        "scrubs.import_file('" + path + "')\n"
                        "print([e.key for e in scrubs.entries('curvyStroke')])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('curvyStroke', '1 entry changed', 'curvyStroke: width key W becomes T')]\n[]\n['O', 'H', 'T']\n");
    EXPECT_EQ(fixture.changes, 3);
    std::filesystem::remove(std::filesystem::u8path(path));
    EXPECT_FALSE(runOn(document, "curvy.scrubs.import_file('" + path + "')").ok);
}

TEST(ScriptModule, scrubsProblemsListWhatTheFilesGetWrong) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    ScrubsHostFixture fixture(document);
    fixture.scrubs.overridesFromText(R"({ version: 1, types: { noSuchNode: [ { key: "Q", param: "x" } ], circle: { radius: { key: "O" } } } })");
    auto result = runOn(document, "print(curvy.scrubs.problems())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[('noSuchNode', 'is not a node type', 'error'), "
                             "('curvyFill', 'gives O to the fill as circle does: in one chain the one later hides the other', 'warning'), "
                             "('curvyStroke', 'gives O to the outline as circle does: in one chain the one later hides the other', 'warning')]\n");
}

TEST(ScriptModule, scrubsWithoutAWindowSaySo) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Scrubs", 100.0f, 100.0f);
    const auto result = runOn(document, "curvy.scrubs.types()");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("scrub keys are not available"), std::string::npos) << result.error;
}

TEST(ScriptModule, commandsTakeKeySequenceShortcuts) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document,
                        "c = curvy.commands\n"
                        "c.set_shortcut('view.fitPage', 'ctrl+k, shift+c')\n"
                        "print(c.shortcut('view.fitPage'))\n"
                        "c.set_shortcut('view.fitPage', ['Ctrl+K, Q', 'F5'])\n"
                        "print(c.get('view.fitPage').shortcuts)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Ctrl+K, Shift+C']\n{'global': ['Ctrl+K, Q', 'F5']}\n");
    for (const char* code : {"curvy.commands.set_shortcut('view.fitPage', 'Ctrl+K, Esc')", "curvy.commands.set_shortcut('view.fitPage', 'Ctrl+K, ')",
                             "curvy.commands.set_shortcut('view.fitPage', 'Ctrl+K, Q, W')", "curvy.commands.set_shortcut('view.fitPage', 'K, Ctrl+K')"}) {
        EXPECT_FALSE(runOn(document, code).ok) << code;
    }
}

TEST(ScriptModule, aScriptUnregistersItsOwnCommandButNotABuiltInOne) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    EXPECT_TRUE(runOn(document, "curvy.commands.register('my.temp', 'Temp', lambda d: None, shortcut='Ctrl+K')").ok);
    auto result = runOn(document,
                        "import curvy.commands as commands\n"
                        "commands.unregister('my.temp')\n"
                        "try:\n"
                        "    commands._invoke('my.temp', doc)\n"
                        "except ValueError as e:\n"
                        "    print('gone')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "gone\n");
    EXPECT_EQ(fixture.removed, std::vector<std::string>{"my.temp"});
    EXPECT_FALSE(runOn(document, "curvy.commands.unregister('my.temp')").ok) << "already removed";
    EXPECT_FALSE(runOn(document, "curvy.commands.unregister('edit.undo')").ok) << "a built-in command stays";
}

TEST(ScriptModule, commandsAreUnavailableWithoutAWindow) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document, "curvy.commands.list()");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("not available"), std::string::npos) << result.error;
}

TEST(ScriptModule, aScriptRegistersItsOwnCommandAndTheEditorRunsItsCallbackWithTheDocument) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    auto result = runOn(document,
                        "import curvy.commands as commands\n"
                        "calls = []\n"
                        "commands.register('my.mark', 'Mark the page', lambda d: calls.append(d.name), shortcut='Ctrl+K')\n"
                        "commands.register('my.plain', 'Plain', lambda d: None, category='Mine', shortcut='Q', context='canvas')\n"
                        "commands._invoke('my.mark', doc)\n"
                        "print(calls)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Commands']\n");
    EXPECT_EQ(fixture.added, (std::vector<std::string>{"my.mark|Mark the page|Script|canvas|Ctrl+K", "my.plain|Plain|Mine|canvas|Q"}));
    EXPECT_EQ(fixture.keyChanges, 2) << "the window re-binds after each registration";
}

TEST(ScriptModule, registeringRefusesBadIdsCallbacksKeysAndBuiltInCommands) {
    CommandHostFixture fixture;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Commands", 100.0f, 100.0f);
    for (const char* code : {"curvy.commands.register('', 'x', lambda d: None)", "curvy.commands.register('has space', 'x', lambda d: None)",
                             "curvy.commands.register('my.x', 'x', 'not callable')", "curvy.commands.register('my.x', 'x', lambda d: None, shortcut='Ctrl+')",
                             "curvy.commands.register('my.x', 'x', lambda d: None, shortcut='Esc')",
                             "curvy.commands.register('my.x', 'x', lambda d: None, shortcut='Q', context='global')",
                             "curvy.commands.register('my.x', 'x', lambda d: None, shortcut='Ctrl+K', context='nowhere')",
                             "curvy.commands.register('edit.undo', 'x', lambda d: None)", "curvy.commands._invoke('never.registered', doc)"}) {
        EXPECT_FALSE(runOn(document, code).ok) << code;
    }
    EXPECT_TRUE(fixture.added.empty());
    EXPECT_TRUE(runOn(document, "curvy.commands.register('my.ok', 'x', lambda d: None, shortcut='Ctrl+Q', context='global')").ok);
    EXPECT_TRUE(runOn(document, "curvy.commands.register('my.ok', 'again', lambda d: None)").ok) << "registering the same id again is allowed (the host replaces it)";
}

namespace {

    void installShippedInputAssets() {
        static const bool done = [] {
            curvy::userassetlibrary::load(curvy::executableDirectory() / "Resources" / "inputassets");
            return true;
        }();
        (void)done;
    }

}

TEST(ScriptModule, inputStrokesCarryTheirAttributesAsNumpyArrays) {
    installShippedInputAssets();
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Input", 612.0f, 792.0f);
    const auto result = runOn(document,
                              "s = curvy.input.Stroke.from_arrays([0, 10, 20, 30], [0, 0, 0, 0], t=[0, 0.1, 0.2, 0.3], pressure=[0.2, 0.4, 0.6, 0.8])\n"
                              "a = s.attributes()\n"
                              "print(len(s), s.pen, round(s.duration, 3), s.length, s.processed)\n"
                              "print(a['x'].dtype, a['x'].shape, round(float(a['s'][3]), 2), round(float(a['speed'][3])), round(float(a['w'][0]), 2))\n"
                              "print(any(name == 'heading' for name, unit, text in curvy.input.attributes()))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "4 True 0.3 30.0 False\nfloat32 (4,) 30.0 100 0.2\nTrue\n");
    EXPECT_FALSE(runOn(document, "curvy.input.Stroke.from_arrays([0, 1], [0])").ok) << "arrays of different lengths";
}

TEST(ScriptModule, processRunsAStrokeThroughAnInputAssetOnAScratchGraph) {
    installShippedInputAssets();
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Input", 612.0f, 792.0f);
    const auto result = runOn(document,
                              "names = [a.name for a in curvy.input.assets()]\n"
                              "print('inputPressureCurve' in names)\n"
                              "s = curvy.input.Stroke.from_arrays([0, 10, 20, 30], [0, 5, 0, 5], t=[0, 0.1, 0.2, 0.3], pressure=[0.1, 0.1, 0.1, 0.1])\n"
                              "raw = s.attributes()['w']\n"
                              "p = curvy.input.process(s, 'inputPressureCurve')\n"
                              "print(p.processed, len(p), float(p.attributes()['w'][0]) < float(raw[0]))\n"
                              "print(curvy.input.process(s).processed)\n"
                              "try:\n"
                              "    curvy.input.process(s, 'noSuchAsset')\n"
                              "except ValueError as e:\n"
                              "    print('refused')\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True\nTrue 4 True\nTrue\nrefused\n");
}

TEST(ScriptModule, theTestStrokesAreStrokesAScriptCanProcess) {
    installShippedInputAssets();
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Input", 612.0f, 792.0f);
    const auto result = runOn(document,
                              "names = curvy.input.test_strokes()\n"
                              "print(names[0], len(names))\n"
                              "s = curvy.input.test_stroke('Slow curve')\n"
                              "p = curvy.input.process(s, 'inputSpeedToWidth')\n"
                              "print(len(s) > 20, s.pen, len(p.attributes()['w']) == len(p))\n"
                              "print(curvy.input.test_stroke('Circle, mouse').pen)\n"
                              "try:\n"
                              "    curvy.input.test_stroke('nope')\n"
                              "except ValueError:\n"
                              "    print('refused')\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Slow curve 4\nTrue True True\nFalse\nrefused\n");
}

TEST(ScriptModule, addStrokePutsAnInputStrokeIntoTheDocumentInOneUndoStep) {
    installShippedInputAssets();
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Input", 612.0f, 792.0f);
    const auto result = runOn(document,
                              "layer = doc.add_layer()\n"
                              "xs = [10 * i for i in range(20)]\n"
                              "ys = [5 * (i % 3) for i in range(20)]\n"
                              "s = curvy.input.Stroke.from_arrays(xs, ys, pressure=[0.2 + 0.04 * i for i in range(20)])\n"
                              "layer.add_stroke(s, asset='inputPressureCurve', width=6, name='ink')\n"
                              "layer.add_stroke(curvy.input.process(s, 'inputCleanStroke'), width=3)\n"
                              "print('ok')\n"
                              "try:\n"
                              "    layer.add_stroke(s, asset='noSuchAsset')\n"
                              "except ValueError:\n"
                              "    print('refused')\n"
                              "try:\n"
                              "    layer.add_stroke(curvy.input.Stroke())\n"
                              "except ValueError:\n"
                              "    print('too short')\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "ok\nrefused\ntoo short\n");
    ASSERT_TRUE(document.artwork());
    EXPECT_GE(document.artwork()->primitiveCount(), 1u);
    document.undoStack().undo();
    EXPECT_TRUE(document.artwork() == nullptr || document.artwork()->primitiveCount() == 0u) << "the whole script run is one undo step";
}

TEST(ScriptModule, inputAssetsCanBePublishedRevertedDuplicatedAndRestoredFromAScript) {
    installShippedInputAssets();
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyScriptLibrary";
    std::filesystem::remove_all(folder);
    curvy::userassetlibrary::setFolders(folder, curvy::executableDirectory() / "Resources" / "inputassets");
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Input", 612.0f, 792.0f);
    const auto result = runOn(document,
                              "sn = doc.add_node('subnet', 'mine')\n"
                              "try:\n"
                              "    doc.assets.publish_input(sn, '9 bad name')\n"
                              "except ValueError:\n"
                              "    print('bad name')\n"
                              "doc.assets.revert_input(sn, 'inputSpeedToWidth')\n"
                              "print(doc.assets.publish_input(sn, 'scriptPublished'))\n"
                              "print('scriptPublished' in [a.name for a in curvy.input.assets()])\n"
                              "curvy.input.library.duplicate('scriptPublished', 'scriptCopy')\n"
                              "print('scriptCopy' in [a.name for a in curvy.input.assets()])\n"
                              "for bad in (lambda: curvy.input.library.duplicate('scriptPublished', 'scriptCopy'),\n"
                              "            lambda: curvy.input.library.duplicate('noSuchAsset', 'x'),\n"
                              "            lambda: curvy.input.library.restore_default('scriptPublished'),\n"
                              "            lambda: doc.assets.revert_input(sn, 'noSuchAsset')):\n"
                              "    try:\n"
                              "        bad()\n"
                              "    except ValueError:\n"
                              "        print('refused')\n"
                              "curvy.input.library.restore_default('inputSpeedToWidth')\n"
                              "layer = doc.add_layer()\n"
                              "s = curvy.input.Stroke.from_arrays([0, 10, 20, 30], [0, 5, 0, 5], t=[0, 0.1, 0.2, 0.3])\n"
                              "last = layer.add_stroke(s, asset='scriptPublished')\n"
                              "print(doc.assets.stroke_asset(last), repr(doc.assets.stroke_asset(layer)))\n"
                              "print(curvy.input.library.folder().endswith('curvyScriptLibrary'))\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "bad name\nscriptPublished\nTrue\nTrue\nrefused\nrefused\nrefused\nrefused\nscriptPublished ''\nTrue\n");
    EXPECT_TRUE(std::filesystem::exists(folder / "scriptPublished.asset.json"));
    EXPECT_TRUE(std::filesystem::exists(folder / "scriptCopy.asset.json"));
    jitnodes::AssetLibrary::instance().uninstall("scriptCopy");
    document.newBlank("Done", 612.0f, 792.0f);
    jitnodes::AssetLibrary::instance().uninstall("scriptPublished");
    curvy::userassetlibrary::setFolders({}, {});
    std::filesystem::remove_all(folder);
}

namespace {

    // IO-3: the standard formats as the window hands them to scripts, and a small SVG with a title, a layer and something not read.
    class ScriptFormats : public ::testing::Test {
    protected:
        void SetUp() override {
            curvy::addStandardFormats(formats_);
            curvy::setScriptFormatsHost(&formats_);
            document_.newBlank("Mine", 400.0f, 300.0f);
            std::ofstream(svg_) << R"~(<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100"><title>Boxes</title>)~"
                                   R"~(<rect id="box" x="20" y="20" width="40" height="40"/><foreignObject/></svg>)~";
        }
        void TearDown() override {
            curvytest::sharedConsole().setDocumentFileHook(nullptr);
            curvy::clearScriptFormatsHost(&formats_);
            std::filesystem::remove(svg_);
        }

        curvy::FormatRegistry formats_;
        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        const std::string svg_ = scriptPath("curvyScriptFormats.svg");
    };

}

TEST_F(ScriptFormats, theFormatsAreListedWithTheirOptions) {
    const auto result = runOn(document_, "f = [f for f in curvy.formats() if f['id'] == 'svg'][0]\n"
                                         "print(f['name'], f['extensions'], f['can_read'], f['can_write'], f['import_options'])\n"
                                         "o = {o['key']: o for o in f['export_options']}\n"
                                         "print(o['precision']['default'], o['structure']['choices'], o['metadata']['default'])\n"
                                         "print(o['text']['default'], o['text']['choices'])\n"
                                         "p = [f for f in curvy.formats() if f['id'] == 'pdf'][0]\n"
                                         "print([(o['key'], o['default']) for o in p['import_options']])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "SVG ['.svg'] True True []\n3 ['layers', 'flat'] True\noutlines ['outlines', 'live']\n"
                             "[('pages', []), ('text', 'live'), ('paragraphs', 'on')]\n");
}

TEST_F(ScriptFormats, importFileReplacesTheDocumentAndReturnsTheWarnings) {
    std::vector<bool> told;
    curvytest::sharedConsole().setDocumentFileHook([&told](bool replaced) { told.push_back(replaced); });
    ASSERT_TRUE(runOn(document_, "doc.add_layer('Old')").ok);
    auto result = runOn(document_, "doc.import_file('" + svg_ + "')");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("unsaved changes"), std::string::npos) << result.error;
    EXPECT_TRUE(told.empty());

    result = runOn(document_, "w = doc.import_file('" + svg_ + "', discard_changes=True)\n"
                              "print(doc.name, doc.path, doc.is_modified, doc.page_width, doc.meta.title, len(w), len(doc.layers))\n"
                              "doc.add_layer('A')\ndoc.add_layer('B')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "curvyScriptFormats None True 150.0 Boxes 1 1\n");
    EXPECT_EQ(told, std::vector<bool>{true});
    EXPECT_EQ(document_.undoStack().depth(), 1u) << "what the script did after the import";
}

TEST_F(ScriptFormats, thePagesOfAPdfAreChosenWithAListOfNumbers) {
    const std::string pdf = scriptPath("curvyScriptFormats.pdf");
    std::ofstream(pdf, std::ios::binary) << "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                                            "2 0 obj << /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 /MediaBox [0 0 90 80] >> endobj\n"
                                            "3 0 obj << /Type /Page /Parent 2 0 R >> endobj\n4 0 obj << /Type /Page /Parent 2 0 R >> endobj\n"
                                            "5 0 obj << /Type /Page /Parent 2 0 R >> endobj\ntrailer << /Root 1 0 R >>\n";
    const auto result = runOn(document_, "doc.import_file('" + pdf + "', pages=[1, 3], discard_changes=True)\n"
                                         "print([layer.name for layer in doc.layers], doc.page_width)");
    std::filesystem::remove(pdf);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['Page_1', 'Page_3'] 90.0\n");
}

TEST_F(ScriptFormats, aFileThatDoesNotReadOrAWrongOptionChangesNothing) {
    ASSERT_TRUE(runOn(document_, "doc.add_layer('Stay')").ok);
    const std::size_t depth = document_.undoStack().depth();
    for (const std::string& call : {std::string("doc.import_file('x:/no/such.svg', discard_changes=True)"), std::string("doc.place('x:/no/such.svg')"),
                                    "doc.import_file('" + svg_ + "', format='nope', discard_changes=True)", "doc.place('" + svg_ + "', nope=1)",
                                    "doc.place('" + svg_ + "', x=3)", "doc.place('" + svg_ + "', pages=['a'])",
                                    "doc.export_file('" + svg_ + ".xyz')", "doc.export_file('" + svg_ + "', precision='many')"}) {
        EXPECT_FALSE(runOn(document_, call).ok) << call;
    }
    ASSERT_EQ(document_.childrenOf().size(), 1u);
    EXPECT_EQ(document_.node(document_.childrenOf()[0]).name(), "Stay");
    EXPECT_EQ(document_.undoStack().depth(), depth);
}

TEST_F(ScriptFormats, placeAddsTheLayersWhereAskedAsOneStep) {
    ASSERT_TRUE(runOn(document_, "doc.add_layer('Mine')").ok);
    const std::size_t depth = document_.undoStack().depth();
    const auto result = runOn(document_, "layers, warnings = doc.place('" + svg_ + "', 200, 150)\n"
                                         "print(len(layers), len(warnings), doc.layers[-1].name == layers[0].name, doc.name, doc.meta.title == '')");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1 1 True Mine True\n");
    const std::vector<curvy::NodeRef> layers = document_.childrenOf();
    ASSERT_EQ(layers.size(), 2u);
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(document_.copyItems({layers[1]}), x0, y0, x1, y1));
    EXPECT_NEAR((x0 + x1) * 0.5, 200.0, 0.01);
    EXPECT_NEAR((y0 + y1) * 0.5, 150.0, 0.01);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    document_.undoStack().undo();
    EXPECT_EQ(document_.childrenOf().size(), 1u);
}

TEST_F(ScriptFormats, exportFileWritesWithTheOptionsAndLeavesTheDocumentAlone) {
    const std::string out = scriptPath("curvyScriptExport.svg");
    const auto result = runOn(document_, "doc.add_layer('L').add_circle(50, 50, 10)\nprint(doc.export_file('" + out + "', structure='flat', metadata=False))\n"
                                         "print(doc.path, doc.is_modified)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[]\nNone True\n");
    std::ifstream in(out);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    EXPECT_NE(text.find("<path"), std::string::npos);
    EXPECT_EQ(text.find("inkscape:groupmode"), std::string::npos);
    std::filesystem::remove(out);
}

TEST_F(ScriptFormats, checkExportListsThePicturesAndStrictRefusesThem) {
    const std::string out = scriptPath("curvyScriptStrict.svg");
    std::filesystem::remove(out);
    const auto result = runOn(document_, "s = doc.add_layer('L').add_rect(50, 50, 10, 10, fill=(1, 0, 0, 1), name='Halo')\n"
                                         "doc.fill_of(s).gradient = curvy.Gradient('conic', [(0, (1, 0, 0, 1)), (1, (0, 0, 1, 1))])\n"
                                         "found = doc.check_export('" + out + "')\n"
                                         "print([(f['object'].name == 'Halo', f['name'], f['what'], f['part']) for f in found])\n"
                                         "print(doc.check_export('a.pdf'))\n"
                                         "try:\n    doc.export_file('" + out + "', strict=True)\nexcept RuntimeError as e:\n    print('Halo' in str(e))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[(True, 'Halo', 'conic gradient', 'fill')]\n[]\nTrue\n");
    EXPECT_FALSE(std::filesystem::exists(out));
    EXPECT_EQ("['1 conic gradient, drawn as a picture: Halo']\n", runOn(document_, "print(doc.export_file('" + out + "', pictureResolution=72))").output);
    EXPECT_TRUE(std::filesystem::remove(out));
}

TEST_F(ScriptFormats, exportFileTakesTheArtboards) {
    document_.addArtboard(BLRect(500.0, 0.0, 30.0, 20.0), "Back");
    const std::string pdf = scriptPath("curvyScriptBoards.pdf");
    const std::string svg = scriptPath("curvyScriptBoards.svg");
    const auto result = runOn(document_, "doc.export_file('" + pdf + "', artboards=[2])\n"
                                         "doc.export_file('" + svg + "', artboard='each', fileName='{doc}_{artboard}')\n"
                                         "try:\n    doc.export_file('" + pdf + "', artboards=[9])\nexcept RuntimeError as e:\n    print('no artboard 9' in str(e))");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True\n");
    std::ifstream in(pdf, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    EXPECT_NE(text.find("[0 0 30 20]"), std::string::npos);
    EXPECT_NE(text.find("/Count 1"), std::string::npos);
    const std::string stem = svg.substr(0, svg.size() - 4);
    EXPECT_TRUE(std::filesystem::remove(stem + "_Artboard 1.svg"));
    EXPECT_TRUE(std::filesystem::remove(stem + "_Back.svg"));
    std::filesystem::remove(pdf);
}

TEST_F(ScriptFormats, withoutAWindowTheFormatsAreNotAvailable) {
    curvy::clearScriptFormatsHost(&formats_);
    const auto result = runOn(document_, "curvy.formats()");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("not available"), std::string::npos) << result.error;
}

TEST(ScriptModule, scriptsWriteToTheMessageLogAndReadTheBackgroundTasks) {
    curvy::MessageLog log;
    curvy::TaskCenter tasks(newui::RunLoop::current());
    curvy::ScriptActivityHost host;
    host.log = &log;
    host.tasks = &tasks;
    curvy::setScriptActivityHost(&host);
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Activity", 100.0f, 100.0f);

    curvytest::settleRunLoop();
    newui::RunLoop& loop = newui::RunLoop::current();
    loop.post([&]() {
        tasks.enqueue("render", "Rendering 3 frames", [](curvy::TaskProgress&) {
            curvy::TaskResult result;
            result.message = "Rendered 3 of 3 frames";
            return result;
        });
        loop.postDelayed(std::chrono::milliseconds(10), [&]() {
            if (tasks.pending() > 0) {
                return false;
            }
            loop.quit();
            return true;
        });
    });
    loop.run();

    auto result = runOn(document,
                        "curvy.log('frame 12 was slow', severity='warning')\n"
                        "curvy.log('hello')\n"
                        "m = curvy.messages()\n"
                        "print(len(m), m[0].severity, m[0].source, m[0].text, m[1].severity, m[1].time > 0)\n"
                        "t = curvy.tasks()\n"
                        "print(len(t), t[0].kind, t[0].label, t[0].state, t[0].fraction, t[0].message)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "2 warning script frame 12 was slow info True\n"
              "1 render Rendering 3 frames done 1.0 Rendered 3 of 3 frames\n");
    EXPECT_EQ(log.unseen(), 1u);
    EXPECT_FALSE(runOn(document, "curvy.log('x', severity='fatal')").ok);

    curvy::clearScriptActivityHost(&host);
    const curvy::ScriptResult missing = runOn(document, "curvy.messages()");
    EXPECT_FALSE(missing.ok);
    EXPECT_NE(missing.error.find("not available"), std::string::npos) << missing.error;
}

namespace {

    // A timeline that records what curvy.timeline asks of it: scripts reach the timeline only through ScriptTimeline.
    class RecordingTimeline : public curvy::ScriptTimeline {
    public:
        explicit RecordingTimeline(curvy::TimelineRowModel& rows) : rows_(rows) {}

        curvy::TimelineRowModel& rows() override { return rows_; }
        std::vector<curvy::KeyRef> selectedKeys() const override { return selected_; }
        void setSelectedKeys(const std::vector<curvy::KeyRef>& keys) override { selected_ = keys; }
        void copySelectedKeys() override { copied_.resize(3); }
        void pasteKeys(std::optional<int> frame) override { pastedAt = frame.value_or(-1); }
        const std::vector<curvy::KeyCopy>& copiedKeys() const override { return copied_; }
        bool isCurves() const override { return curves_; }
        void setCurves(bool on) override { curves_ = on; }
        bool isNormalised() const override { return normalised_; }
        void setNormalised(bool on) override { normalised_ = on; }
        void fitCurves() override { ++fits; }
        bool isFullView() const override { return false; }
        void setFullView(bool) override { ++fullViewTries; }
        bool isCurveShown(const curvy::CurveId& curve) const override { return hidden_.count(curve) == 0; }
        void setCurveShown(const curvy::CurveId& curve, bool shown) override {
            if (shown) {
                hidden_.erase(curve);
            } else {
                hidden_.insert(curve);
            }
        }
        std::optional<curvy::CurveId> editedCurve() const override { return edited_; }
        void setEditedCurve(std::optional<curvy::CurveId> curve) override { edited_ = curve; }

        int pastedAt = 0;
        int fits = 0;
        int fullViewTries = 0;

    private:
        curvy::TimelineRowModel& rows_;
        std::vector<curvy::KeyRef> selected_;
        std::vector<curvy::KeyCopy> copied_;
        std::set<curvy::CurveId> hidden_;
        std::optional<curvy::CurveId> edited_;
        bool curves_ = false;
        bool normalised_ = true;
    };

}

TEST(ScriptModule, theTimelineModuleWorksThroughTheScriptTimelineInterface) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Timeline", 100.0f, 100.0f);
    auto& selection = *owner.make<curvy::SelectionModel>(&document);
    auto& rows = *owner.make<curvy::TimelineRowModel>(document, selection);
    rows.rebuild();
    RecordingTimeline timeline(rows);
    curvy::ScriptTimelineHost host;
    host.timeline = &timeline;
    host.document = &document;

    EXPECT_FALSE(runOn(document, "curvy.timeline.mode()").ok) << "no timeline host yet";
    curvy::setScriptTimelineHost(&host);
    auto result = runOn(document,
                        "t = curvy.timeline\n"
                        "print(len(t.rows()) == " + std::to_string(rows.rows().size()) + ", t.mode(), t.normalised(), t.selected_keys())\n"
                        "t.set_mode('curves')\n"
                        "t.set_normalised(False)\n"
                        "t.fit_curves()\n"
                        "print(t.mode(), t.normalised(), t.copy_keys(), t.paste_keys(7), t.edited_curve())");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True keys True []\ncurves False 3 [] None\n");
    document.addCamera(document.activeArtboard());
    rows.rebuild();
    EXPECT_EQ(runOn(document, "print([r.kind for r in curvy.timeline.rows()])").output, "['document', 'camera']\n");
    EXPECT_EQ(timeline.pastedAt, 7);
    EXPECT_EQ(timeline.fits, 1);
    EXPECT_FALSE(runOn(document, "curvy.timeline.set_full_view(True)").ok) << "the timeline refused the full view";
    EXPECT_EQ(timeline.fullViewTries, 1);
    curvy::clearScriptTimelineHost(&host);
    EXPECT_FALSE(runOn(document, "curvy.timeline.mode()").ok) << "the host is cleared";
}

TEST(ScriptModule, pointsOfAShapeObjectAreThoseOfItsShape) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Points", 200.0f, 200.0f);
    const auto result = runOn(document,
                              "layer = doc.add_layer()\n"
                              "r = layer.add_rect(10, 10, 40, 20)\n"
                              "item = layer.items[0]\n"
                              "print(item.is_shape, doc.points(item) == doc.points(r), len(doc.points(item)))\n"
                              "try:\n"
                              "    doc.points(layer)\n"
                              "except RuntimeError as e:\n"
                              "    print('refused')\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True True 24\nrefused\n");
}

TEST(ScriptModule, texts) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer();
    auto result = runOn(document, "layer = doc.layers[0]\ngroup = layer.add_group('G')\nt = layer.add_text('Hi\\nyou', 10, 20, font='No Such Font', size=30)\n"
                                  "u = group.add_text('x', 1, 2, name='Title')\n"
                                  "print(t, repr(t.text), t.font, t.size, t.bold, t.italic, t.tracking, round(t.leading, 3), t.align, t.auto_kern)\n"
                                  "print(u, isinstance(u, curvy.Object), u.is_shape, u.size, doc.missing_fonts())\n"
                                  "u.text = 'caf\\u00e9'\nu.font = 'Other Missing'\nu.size = 12\nu.bold = True\nu.italic = True\nu.tracking = 40\nu.leading = 2\n"
                                  "u.align = 'centre'\nu.auto_kern = False\n"
                                  "print(u.text == 'caf\\u00e9', u.font, u.size, u.bold, u.italic, u.tracking, u.leading, u.align, u.auto_kern)\n"
                                  "print(doc.missing_fonts(), 'curvyText' in curvy.shape_types(), [type(i).__name__ for i in layer.items])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Text('text') 'Hi\\nyou' No Such Font 30.0 False False 0.0 1.2 left True\n"
                             "Text('Title') True True 48.0 ['No Such Font']\n"
                             "True Other Missing 12.0 True True 40.0 2.0 centre False\n"
                             "['No Such Font', 'Other Missing'] True ['Object', 'Text']\n");
    result = runOn(document, "t = doc.layers[0].items[1]\n"
                             "for bad in (lambda: setattr(t, 'size', 0), lambda: setattr(t, 'align', 'up'), lambda: setattr(t, 'leading', float('nan')),\n"
                             "            lambda: t.add_text('a', 0, 0), lambda: doc.set_point(t, 0, 1, 1)):\n"
                             "    try:\n        bad()\n    except (ValueError, RuntimeError) as e:\n        print(e)\n"
                             "n = len(doc.points(t))\np = doc.to_path(t)\nprint(p.type_name(), n > 10, len(doc.points(p)) == n)\n"
                             "t.remove()\ntry:\n    t.text\nexcept RuntimeError as e:\n    print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "a text's size is above 0\na text is aligned 'left', 'centre', 'right' or 'justify'\na text's values are finite numbers\n"
                             "a text goes into a layer or a group\nthe shape is a text, which has no points to edit; doc.to_path(shape) makes it a path\n"
                             "geometry True True\nthe object no longer exists\n");
}

TEST(ScriptModule, textKerningAndScrubs) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer();
    auto result = runOn(document, "t = doc.layers[0].add_text('AVA', 10, 100, size=40)\n"
                                  "print(t.kerning, t.baseline)\n"
                                  "t.kerning = {2: 25, 1: -40}\nt.baseline = 3\nprint(t.kerning, t.baseline)\n"
                                  "t.kerning = {1: 0}\nprint(t.kerning)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "{} 0.0\n{1: -40.0, 2: 25.0} 3.0\n{}\n");
    curvy::ScrubSet scrubs(jitnodes::NodeRegistry::instance());
    ASSERT_TRUE(scrubs.load((curvy::executableDirectory() / "Resources" / "scrubs.json5").u8string()));
    document.setScrubTypes(scrubs.shared());
    const std::size_t steps = document.undoStack().depth();
    result = runOn(document, "t = doc.layers[0].items[0]\n"
                             "print([s['key'] for s in doc.scrubs(t, 'gap')], [s['key'] for s in doc.scrubs(t, 'glyph')])\n"
                             "doc.scrub(t, 'gap', 'K', 60, character=2)\nprint(t.kerning)\n"
                             "print([s['value'] for s in doc.scrubs(t, 'gap', character=2) if s['key'] == 'K'])\n"
                             "for bad in (lambda: doc.scrub(t, 'gap', 'K', 60), lambda: doc.scrub(t, 'glyph', 'L', 2), lambda: setattr(t, 'kerning', {1: 5000})):\n"
                             "    try:\n        bad()\n    except ValueError as e:\n        print(e)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "['K', 'Y', 'B'] ['Y', 'K', 'L', 'E', 'N', 'F', 'O', 'H', 'B']\n{2: 60.0}\n[60.0]\n"
                             "kerning a pair needs `character`, the one after the gap\nLeading needs two lines\n"
                             "kerning is from -500 to 1000, in 1/1000 of the size\n");
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
}

TEST(ScriptModule, textFontsAndAxes) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer();
    auto result = runOn(document, "t = doc.layers[0].add_text('A', 10, 100, font='No Such Font', size=40)\nu = doc.layers[0].add_text('B', 10, 100, font='No Such Font')\n"
                                  "print(t.weight, t.font_width, t.slant, t.optical_size, t.axes)\n"
                                  "t.weight = 650\nt.font_width = 80\nt.slant = -5\nt.optical_size = 12\nt.axes = {'GRAD': 80, 'CASL': 0.5}\n"
                                  "print(t.weight, t.font_width, t.slant, t.optical_size, t.axes)\n"
                                  "for bad in ({'wght': 700}, {'toolong': 1}):\n    try:\n        t.axes = bad\n    except ValueError as e:\n        print(e)\n"
                                  "print(doc.fonts())\nfamily = curvy.font_families()[0]\nprint(doc.replace_font('No Such Font', family), t.font == family, u.font == family)\n"
                                  "print(doc.fonts() == [{'name': family, 'installed': True, 'texts': 2, 'in_assets': 0}], doc.missing_fonts())\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "400.0 100.0 0.0 0.0 {}\n650.0 80.0 -5.0 12.0 {'CASL': 0.5, 'GRAD': 80.0}\n"
                             "weight, font_width, slant and optical_size set the axes wght, wdth, slnt and opsz\n"
                             "an axis is named by its tag of four characters, such as 'GRAD'\n"
                             "[{'name': 'No Such Font', 'installed': False, 'texts': 2, 'in_assets': 0}]\n2 True True\nTrue []\n");
    if (curvy::textfonts::available("Bahnschrift")) {
        result = runOn(document, "t = doc.layers[0].items[0]\nt.font = 'Bahnschrift'\n"
                                 "print([(a['tag'], a['minimum'] < a['default'] or a['default'] < a['maximum']) for a in t.font_axes])\n");
        ASSERT_TRUE(result.ok) << result.error;
        EXPECT_EQ(result.output, "[('wght', True), ('wdth', True)]\n");
    }
}

TEST(ScriptModule, textRevealAndAnimators) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer();
    const std::size_t steps = document.undoStack().depth();
    auto result = runOn(document, "t = doc.layers[0].add_text('ab cd', 10, 100, size=40)\n"
                                  "print(t.reveal, t.reveal_by, t.cursor, t.cursor_blink, t.reveal_count(), t.reveal_count('words'), t.reveal_count('lines'))\n"
                                  "t.reveal = 2.5\nprint(t.reveal, t.reveal_by)\nt.reveal_by = 'words'\nt.reveal = 1\nprint(t.reveal, t.reveal_by)\n"
                                  "t.cursor = True\nt.cursor_blink = 6\nprint(t.cursor, t.cursor_blink)\nt.reveal = None\nprint(t.reveal)\n"
                                  "for bad in (lambda: setattr(t, 'reveal_by', 'pages'), lambda: setattr(t, 'reveal', -1), lambda: t.reveal_count('x')):\n"
                                  "    try:\n        bad()\n    except ValueError as e:\n        print(e)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None characters False 12.0 5 2 1\n2.5 characters\n1.0 words\nTrue 6.0\nNone\n"
                             "a text is revealed by 'characters', 'words' or 'lines'\nhow much of a text shows is 0 or more, or None for all of it\n"
                             "a text is revealed by 'characters', 'words' or 'lines'\n");
    EXPECT_EQ(document.undoStack().depth(), steps + 1) << "a run is one step";

    result = runOn(document, "t = doc.layers[0].items[0]\nmade = t.add_animator('bounce', start=6, duration=24)\n"
                             "print(len(made), [n.type_name() for n in made] == ['curvyTextAnimator'] * 3, doc.keys(made[0], 'offset')[0][0], doc.keys(made[0], 'offset')[1][0])\n"
                             "own = t.add_animator()[0]\nown['by'] = 2\nown['rotate'] = 15\nprint(len(t.animators), t.animators[3]['rotate'])\n"
                             "typed = t.add_animator(preset='typewriter')\nprint(typed[0].type_name(), [k[1] for k in doc.keys(typed[0], 'reveal')], t.cursor, len(t.animators))\n"
                             "try:\n    t.add_animator('explode')\nexcept RuntimeError as e:\n    print(e)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "3 True 6.0 30.0\n4 15.0\ncurvyText [0.0, 5.0] True 4\nthere is no text animation called 'explode'\n");
}

TEST(ScriptModule, areaTexts) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer();
    auto result = runOn(document, "layer = doc.layers[0]\nt = layer.add_text('one two three four five six', 10, 20, size=20, box=(80, 30))\n"
                                  "print(t.box, t.overflows, layer.add_text('x', 1, 2).box)\n"
                                  "t.box = (200, 150)\nt.align = 'justify'\nprint(t.box, t.overflows, t.align)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "(80.0, 30.0) True None\n(200.0, 150.0) False justify\n");
    const std::size_t steps = document.undoStack().depth();
    result = runOn(document, "t = doc.layers[0].items[0]\nt.box = None\nprint(t.box, t.overflows)\n"
                             "for bad in (lambda: setattr(t, 'box', (0, 5)), lambda: doc.layers[0].add_text('x', 0, 0, box=(5, -1))):\n"
                             "    try:\n        bad()\n    except (ValueError, RuntimeError) as e:\n        print(e)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None False\nthe sides of a text's box are above 0\nthe sides of a text's box are above 0\n");
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
}

TEST(ScriptModule, aTextsKerningGoesAlongWithItsLetters) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer("Layer");
    const std::string make = "layer = doc.layers[0]\nlayer.add_path([(10, 100), (210, 100)])\n"
                             "texts = [layer.add_text('AVATAR', 10, 20), layer.add_text('AVATAR', 10, 40, box=(300, 200)), layer.add_text('AVATAR', path=layer.items[0])]\n"
                             "for t in texts:\n    t.kerning = {1: -40, 4: 20}\n";
    const std::string read = "print([(t.text, t.kerning) for t in doc.layers[0].items if hasattr(t, 'kerning')])\n";
    auto result = runOn(document, make);
    ASSERT_TRUE(result.ok) << result.error;
    const std::string first = runOn(document, read).output;
    std::size_t steps = document.undoStack().depth();
    result = runOn(document, "for t in doc.layers[0].items[1:]:\n    t.text = 'Big ' + t.text\n    print(t.kerning)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "{5: -40.0, 8: 20.0}\n{5: -40.0, 8: 20.0}\n{5: -40.0, 8: 20.0}\n") << "point, area and path text";
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    const std::string moved = runOn(document, read).output;
    document.undoStack().undo();
    EXPECT_EQ(runOn(document, read).output, first) << "undo brings both back";
    document.undoStack().redo();
    EXPECT_EQ(runOn(document, read).output, moved);

    steps = document.undoStack().depth();
    result = runOn(document, "t = doc.layers[0].items[1]\nt.text = 'Hello'\nprint(t.kerning)\ndoc.undo()\nprint(t.text, t.kerning)\n"
                             "doc.set_string(doc.shape_node(t), 'text', 'Bi AVATAR')\nprint(t.kerning)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "{}\nBig AVATAR {5: -40.0, 8: 20.0}\n{4: -40.0, 7: 20.0}\n");
}

TEST(ScriptModule, textsOnAPath) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Texts", 300.0f, 200.0f);
    document.addLayer("Layer");
    auto result = runOn(document, "layer = doc.layers[0]\nlayer.add_path([(10, 100), (210, 100)])\ncurve = layer.items[0]\n"
                                  "t = layer.add_text('along', path=curve, path_offset=25)\n"
                                  "print(t.path.id == curve.id, t.path_offset, t.path_side, t.path_reverse, t.box)\n"
                                  "t.path_offset = 50\nt.path_side = 'below'\nt.path_reverse = True\nprint(t.path_offset, t.path_side, t.path_reverse)\n"
                                  "u = layer.add_text('free', 5, 6)\nprint(u.path)\nu.path = curve\nprint(u.path.id == curve.id)\nu.path = None\nprint(u.path)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True 25.0 above False None\n50.0 below True\nNone\nTrue\nNone\n");
    const std::size_t steps = document.undoStack().depth();
    result = runOn(document, "layer = doc.layers[0]\ncurve, t, u = layer.items\n"
                             "for bad in (lambda: setattr(t, 'path', 'curve'), lambda: setattr(t, 'path', layer), lambda: setattr(t, 'path', u), lambda: setattr(t, 'path_side', 'left'),\n"
                             "            lambda: layer.add_text('x', path=curve, box=(5, 5)), lambda: setattr(t, 'box', (5, 5)), lambda: setattr(t, 'box', None) or print(t.path.id == curve.id)):\n"
                             "    try:\n        bad()\n        print('taken')\n    except (TypeError, ValueError, RuntimeError) as e:\n        print(e)\n");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "a text's path is a shape object, or None\nthere is no curve there for a text to follow\nthere is no curve there for a text to follow\n"
                             "a text is 'above' or 'below' its path\na text is in a box or on a path, not both\na text is in a box or on a path, not both: set its path to None first\nTrue\ntaken\n");
    EXPECT_EQ(document.undoStack().depth(), steps);
}

TEST(ScriptModule, lights) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Lights", 100.0f, 80.0f);
    document.addLayer();
    auto result = runOn(document, "layer = doc.layers[0]\ngroup = layer.add_group('G')\na = layer.add_light(10, 20)\n"
                                  "b = group.add_light(30, 40, colour=(1, 0.5, 0, 1), brightness=2, depth=50, name='Lamp post')\n"
                                  "print(a, a.label, a.x, a.y, a.brightness, a.depth, isinstance(a, curvy.Object), a.is_shape)\n"
                                  "print(b, b.label, b.colour, b.brightness, b.depth)\n"
                                  "b.x = 35\nb.colour = (0, 0, 1, 0)\nb.brightness = 40\nb.depth = -5\nprint(b.x, b.y, b.colour, b.brightness, b.depth)\n"
                                  "print([type(i).__name__ for i in layer.items])");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Light('Light_1') Light 1 10.0 20.0 0.0 0.0 True True\n"
                             "Light('Lamp_post') Lamp post (1.0, 0.5, 0.0, 1.0) 2.0 50.0\n"
                             "35.0 40.0 (0.0, 0.0, 1.0, 1.0) 10.0 -5.0\n"
                             "['Object', 'Light']\n");
    result = runOn(document, "a = doc.layers[0].items[1]\nfor bad in (lambda: setattr(a, 'x', float('nan')), lambda: a.add_light(0, 0)):\n"
                             "    try:\n        bad()\n    except (ValueError, RuntimeError) as e:\n        print(e)\n"
                             "a.remove()\ntry:\n    a.x\nexcept RuntimeError as e:\n    print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "a light's values are finite numbers\na light goes into a layer or a group\nthe object no longer exists\n");
}

// DG-53.
TEST(ScriptModule, images) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Images", 100.0f, 80.0f);
    document.addLayer();
    const std::filesystem::path folder = curvytest::tempFile("curvyScriptImages");
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    BLImage image(40, 20, BL_FORMAT_PRGB32);
    {
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(0xFF3366CCu));
    }
    std::ofstream(folder / "photo.png", std::ios::binary) << curvy::encodePng(image);
    const std::string head = "import os\nfolder = r'" + folder.u8string() + "'\nphoto = os.path.join(folder, 'photo.png')\nlayer = doc.layers[0]\n";
    auto result = runOn(document, head + "a = layer.add_image(photo, 5, 6)\nb = layer.add_image(photo, 0, 0, width=80, linked=True, name='Sky')\n"
                                         "print(a, a.label, a.x, a.y, a.width, a.height, a.file, a.pixel_size, a.missing)\n"
                                         "print(b, b.width, b.height, b.file == photo, isinstance(b, curvy.Object), len(doc.images))\n"
                                         "a.opacity = 0.5\na.crop = (0.25, 0, 0, 0.5)\na.smoothing = False\nprint(a.opacity, a.crop, a.smoothing)\n"
                                         "print(b.embed(), b.file, b.embed(), doc.missing_pictures(), doc.pictures_in_folder)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Image('photo') photo 5.0 6.0 40.0 20.0 None (40, 20) False\n"
                             "Image('Sky') 80.0 40.0 True True 2\n"
                             "0.5 (0.25, 0.0, 0.0, 0.5) False\n"
                             "True None False [] False\n");
    result = runOn(document, head + "c = layer.add_image(photo, linked=True)\nos.rename(photo, photo + '.png')\ndoc.pictures_in_folder = True\n"
                                    "doc.save(os.path.join(folder, 'drawing.curvy'))\ndoc.open(os.path.join(folder, 'drawing.curvy'))\n"
                                    "print(doc.missing_pictures() == [photo], doc.images[2].missing, doc.images[2].pixel_size, os.path.isdir(os.path.join(folder, 'drawing.assets')))\n"
                                    "print(doc.relink_picture(photo, photo + '.png'), doc.missing_pictures())\n"
                                    "for bad in (lambda: doc.layers[0].add_image('nowhere.png'), lambda: setattr(doc.images[0], 'crop', (0.5, 0, 0.5, 0)), lambda: setattr(doc.images[0], 'width', 0)):\n"
                                    "    try:\n        bad()\n    except (ValueError, RuntimeError) as e:\n        print(e)");
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "True True None True\n1 []\ncannot read the picture nowhere.png: the file could not be opened\n"
                             "crop is (left, top, right, bottom), shares of the picture that leave some of it\nan image's width and height are above 0\n");
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

TEST(ScriptModule, pointSelection) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Points", 612.0f, 792.0f);
    auto& selection = *owner.make<curvy::SelectionModel>();
    selection.setDocument(&document);
    const auto result = curvytest::sharedConsole().run("layer = doc.add_layer('a')\n"
                                                       "layer.add_path([(0, 0), (10, 0), (10, 10)], closed=True)\n"
                                                       "p = layer.items[0]\n"
                                                       "print(doc.point_selection)\n"
                                                       "doc.point_selection = [(p, [0, -1])]\n"
                                                       "print([(type(o).__name__, i) for o, i in doc.point_selection], len(doc.selection))\n"
                                                       "try:\n"
                                                       "    doc.point_selection = [(layer, [0])]\n"
                                                       "except ValueError as e:\n"
                                                       "    print(e)\n"
                                                       "p.delete_points([1])\n"
                                                       "print(doc.point_selection[0][1])\n"
                                                       "doc.point_selection = []\n"
                                                       "print(doc.point_selection)\n",
                                                       &document, &selection);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[]\n[('Path', [0, 2])] 1\npoints are selected on shapes\n[0]\n[]\n");
}
