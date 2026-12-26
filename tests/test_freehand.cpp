#include "curvy/base/curvefit.h"
#include "curvy/ui/tools/freehandtool.h"
#include "curvy/document/scattershapes.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/tools/tooloptionspanel.h"

#include "testsupport.h"

#include <newui/controls.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {

    std::vector<BLPoint> arcSamples(int count) {
        std::vector<BLPoint> points;
        for (int i = 0; i <= count; ++i) {
            const double angle = 3.14159265358979 * double(i) / double(count);
            points.push_back(BLPoint(200.0 * std::cos(angle), 200.0 * std::sin(angle)));
        }
        return points;
    }

}

TEST(CurveFit, aSmoothArcBecomesAFewCurvesThroughItsEnds) {
    const std::vector<BLPoint> samples = arcSamples(120);
    const std::vector<curvy::curvefit::Anchor> anchors = curvy::curvefit::fit(samples, 1.0);
    ASSERT_GE(anchors.size(), 2u);
    EXPECT_LT(anchors.size(), 8u);
    EXPECT_NEAR(samples.front().x, anchors.front().point.x, 1e-9);
    EXPECT_NEAR(samples.back().y, anchors.back().point.y, 1e-9);
    EXPECT_EQ(3u * (anchors.size() - 1) + 1u, curvy::curvefit::controlPoints(anchors).size());
}

TEST(CurveFit, aSharpCornerStaysAnAnchor) {
    std::vector<BLPoint> samples;
    for (int i = 0; i <= 30; ++i) {
        samples.push_back(BLPoint(double(i) * 5.0, 0.0));
    }
    for (int i = 1; i <= 30; ++i) {
        samples.push_back(BLPoint(150.0, double(i) * 5.0));
    }
    const std::vector<curvy::curvefit::Anchor> anchors = curvy::curvefit::fit(samples, 1.0);
    bool atCorner = false;
    for (const curvy::curvefit::Anchor& anchor : anchors) {
        if (std::hypot(anchor.point.x - 150.0, anchor.point.y) < 6.0) {
            atCorner = true;
        }
    }
    EXPECT_TRUE(atCorner);
}

TEST(CurveFit, tooFewPointsGiveWhatThereIs) {
    EXPECT_TRUE(curvy::curvefit::fit({}, 1.0).empty());
    EXPECT_EQ(1u, curvy::curvefit::fit({BLPoint(1.0, 1.0), BLPoint(1.0, 1.0)}, 1.0).size());
    EXPECT_EQ(2u, curvy::curvefit::fit({BLPoint(0.0, 0.0), BLPoint(5.0, 5.0)}, 1.0).size());
}

TEST(CurveFit, smoothingKeepsTheEnds) {
    const std::vector<BLPoint> zigzag = {BLPoint(0.0, 0.0), BLPoint(10.0, 10.0), BLPoint(20.0, 0.0), BLPoint(30.0, 10.0)};
    const std::vector<BLPoint> smoothed = curvy::curvefit::smooth(zigzag, 2);
    EXPECT_EQ(0.0, smoothed.front().x);
    EXPECT_EQ(30.0, smoothed.back().x);
    EXPECT_LT(smoothed[1].y, 10.0);
}

namespace {

    class FreehandToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Freehand", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().runCommand("tool.pencil");
        }

        newui::PenState pen_;
        curvy::CanvasView& canvas() { return window().canvas(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        // Presses at the first point, moves through the rest and releases at the last.
        void stroke(const std::vector<BLPoint>& points) {
            window().pressed(pen_, at(points[0].x, points[0].y), newui::mbmLeftButton, 0);
            for (std::size_t i = 1; i < points.size(); ++i) {
                canvas().onMouseMove(canvas(), at(points[i].x, points[i].y), newui::mbmLeftButton, 0);
            }
            canvas().onMouseUp(canvas(), at(points.back().x, points.back().y), newui::mbmLeftButton, 0);
        }
        std::vector<BLPoint> line(double x0, double y0, double x1, double y1, int steps) {
            std::vector<BLPoint> points;
            for (int i = 0; i <= steps; ++i) {
                const double t = double(i) / double(steps);
                points.push_back(BLPoint(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t + 3.0 * std::sin(double(i))));
            }
            return points;
        }
    };

}

TEST_F(FreehandToolTest, aDragMakesOnePathInTheTopLayerInOneUndoStep) {
    EXPECT_EQ("pencil", window().tools().current()->id());
    curvy::SketchDocument& document = window().document();
    const std::size_t layersBefore = document.childrenOf().size();
    stroke(line(100.0, 100.0, 400.0, 300.0, 40));
    EXPECT_FALSE(window().tools().current()->busy());
    ASSERT_EQ(1u, document.childrenOf().size());
    EXPECT_LE(layersBefore, 1u);

    document.undoStack().undo();
    if (layersBefore == 0u) {
        document.undoStack().undo();
        EXPECT_TRUE(document.childrenOf().empty());
    }
    document.undoStack().redo();
    if (layersBefore == 0u) {
        document.undoStack().redo();
    }
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_TRUE(art);
    EXPECT_GE(art->primitives().size(), 1u);
}

TEST_F(FreehandToolTest, aClickAddsNothing) {
    curvy::SketchDocument& document = window().document();
    const bool undoable = document.undoStack().canUndo();
    window().pressed(pen_, at(200.0, 200.0), newui::mbmLeftButton, 0);
    EXPECT_TRUE(window().tools().current()->busy());
    canvas().onMouseUp(canvas(), at(200.0, 200.0), newui::mbmLeftButton, 0);
    EXPECT_FALSE(window().tools().current()->busy());
    EXPECT_EQ(undoable, document.undoStack().canUndo());
}

TEST_F(FreehandToolTest, escapeDropsTheStrokeInProgress) {
    window().pressed(pen_, at(100.0, 100.0), newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), at(200.0, 150.0), newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), at(300.0, 120.0), newui::mbmLeftButton, 0);
    EXPECT_TRUE(window().tools().current()->busy());
    EXPECT_TRUE(window().tools().current()->keyDown({newui::vkEscape, 0}));
    EXPECT_FALSE(window().tools().current()->busy());
    canvas().onMouseUp(canvas(), at(300.0, 120.0), newui::mbmLeftButton, 0);
    EXPECT_TRUE(window().document().childrenOf().empty());
}

TEST_F(FreehandToolTest, theOptionsHoldSmoothingAndWidthWithinTheirLimits) {
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    tool->setSmoothing(500);
    EXPECT_EQ(100, tool->smoothing());
    tool->setStrokeWidth(-1.0);
    EXPECT_GT(tool->strokeWidth(), 0.0);
    EXPECT_EQ(4u, tool->options().size());
}

TEST_F(FreehandToolTest, smoothingIsGreyedWhileAnInputAssetIsChosen) {
    window().panels().setDockCollapsed(curvy::DockSide::Right, false);
    frame_.rootView().updateLayout();
    window().runCommand("tool.paintbrush");
    ASSERT_TRUE(window().showToolOptions("paintbrush", at(10.0, 10.0)));
    curvy::ToolOptionsPanel& panel = window().toolOptionsPanel();
    const std::vector<curvy::ToolOption> options = window().tools().find("paintbrush")->options();
    ASSERT_EQ("smoothing", options[0].id);
    ASSERT_EQ("inputAsset", options[4].id);
    const auto choice = std::find(options[4].choices.begin(), options[4].choices.end(), "Pressure curve");
    ASSERT_NE(options[4].choices.end(), choice);
    const auto smoothingEnabled = [&panel]() {
        const auto* control = dynamic_cast<newui::Control*>(panel.controlOf(0));
        return control != nullptr && control->isEnabled();
    };

    panel.apply(4, 0.0);
    EXPECT_TRUE(smoothingEnabled());
    panel.apply(4, double(choice - options[4].choices.begin()));
    EXPECT_FALSE(smoothingEnabled());
    const double kept = panel.value(0);
    panel.apply(0, kept + 10.0);
    EXPECT_EQ(kept, panel.value(0));
    panel.apply(4, 0.0);
    EXPECT_TRUE(smoothingEnabled());
}

TEST_F(FreehandToolTest, aPenStrokeIsTakenStraightFromThePointerMessages) {
    newui::RootView& root = frame_.rootView();
    const auto pen = [&](double x, double y, bool touching) {
        newui::PenState state;
        state.inRange = true;
        state.inContact = touching;
        const newui::Point onScreen = canvas().localToScreen(at(x, y));
        const newui::Point origin = root.localToScreen(newui::Point(0.0f, 0.0f));
        state.position = newui::Point(onScreen.x - origin.x, onScreen.y - origin.y);
        return state;
    };

    window().runCommand("tool.pencil");
    newui::PenState barrel = pen(100.0, 100.0, true);
    barrel.barrel = true;
    EXPECT_FALSE(root.penMessage(WM_POINTERDOWN, barrel));
    EXPECT_FALSE(root.penMessage(WM_POINTERUPDATE, pen(110.0, 110.0, false))) << "a hovering pen stays with Windows";

    ASSERT_TRUE(root.penMessage(WM_POINTERDOWN, pen(100.0, 100.0, true)));
    EXPECT_TRUE(window().tools().current()->busy());
    // Windows can still send mouse moves during the contact, at a place the pen is not.
    const newui::Point stray = pen(560.0, 700.0, true).position;
    for (const BLPoint& p : line(102.0, 101.0, 400.0, 300.0, 40)) {
        EXPECT_TRUE(root.penMessage(WM_POINTERUPDATE, pen(p.x, p.y, true)));
        ::SendMessageW(newui::win32::toHWND(root.windowHandle()), WM_MOUSEMOVE, 0, MAKELPARAM(int(stray.x), int(stray.y)));
    }
    EXPECT_TRUE(root.penMessage(WM_POINTERUP, pen(400.0, 300.0, false)));
    EXPECT_FALSE(window().tools().current()->busy());
    EXPECT_EQ(1u, window().document().childrenOf().size());
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    ASSERT_TRUE(tool->lastPath().valid());
    curvy::SketchDocument& document = window().document();
    for (const curvy::SketchDocument::PathPoint& point : document.pathPoints(document.pathNodeOf(tool->lastPath()))) {
        EXPECT_LT(point.y, 330.0f);
    }
    EXPECT_FALSE(root.penMessage(WM_POINTERUPDATE, pen(410.0, 310.0, false)));
}

TEST_F(FreehandToolTest, penPressureWidensTheLineInTheGraphAndAMouseKeepsAPlainStroke) {
    curvy::SketchDocument& document = window().document();
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    const auto draw = [&](bool pressed) {
        curvy::ToolEvent event;
        event.view = at(100.0, 100.0);
        event.document = BLPoint(100.0, 100.0);
        event.pressure = pressed ? 0.2f : 1.0f;
        ASSERT_TRUE(tool->inputDown(event));
        for (int i = 1; i <= 40; ++i) {
            event.document = BLPoint(100.0 + double(i) * 8.0, 100.0 + 20.0 * std::sin(double(i) / 6.0));
            event.pressure = pressed ? 0.2f + 0.8f * float(i) / 40.0f : 1.0f;
            tool->inputMove(event);
        }
        tool->inputUp(event);
    };
    draw(true);
    ASSERT_TRUE(tool->lastPath().valid());
    const std::vector<curvy::SketchDocument::PathPoint> points = document.pathPoints(document.pathNodeOf(tool->lastPath()));
    ASSERT_GE(points.size(), 4u);
    EXPECT_LT(points.front().w, 0.5f);
    EXPECT_GT(points.back().w, 0.8f);

    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_TRUE(art);
    EXPECT_EQ(1u, art->primitiveCount()) << "one closed cubic outline, made by the calligraphy node";
    EXPECT_FALSE(art->hasPointAttrib("w")) << "the cooked result is plain polygons: nothing for the canvas to widen";
    const jitnodes::AttribArray* fill = art->findAttrib(jitnodes::AttribClass::primitive, "fill.a");
    ASSERT_NE(nullptr, fill);
    EXPECT_GT(fill->floats()[0], 0.0f);

    document.undoStack().undo();
    draw(false);
    const std::vector<curvy::SketchDocument::PathPoint> plain = document.pathPoints(document.pathNodeOf(tool->lastPath()));
    for (const curvy::SketchDocument::PathPoint& p : plain) {
        EXPECT_EQ(1.0f, p.w);
    }
    art = document.artwork();
    ASSERT_TRUE(art);
    EXPECT_EQ(1u, art->primitiveCount()) << "an even pressure stays one stroked path";
}

TEST_F(FreehandToolTest, thePaintbrushMakesAFilledCalligraphicOutlineInsteadOfAStroke) {
    window().runCommand("tool.paintbrush");
    ASSERT_EQ("paintbrush", window().tools().current()->id());
    curvy::SketchDocument& document = window().document();
    stroke(line(100.0, 100.0, 400.0, 300.0, 40));
    ASSERT_EQ(1u, document.childrenOf().size());
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_TRUE(art);
    EXPECT_GE(art->primitiveCount(), 1u) << "the nib swept along the path";
    const jitnodes::AttribArray* fill = art->findAttrib(jitnodes::AttribClass::primitive, "fill.a");
    ASSERT_NE(nullptr, fill);
    EXPECT_GT(fill->floats()[0], 0.0f);
    const jitnodes::AttribArray* stroke = art->findAttrib(jitnodes::AttribClass::primitive, "stroke.a");
    EXPECT_TRUE(stroke == nullptr || stroke->floats()[0] == 0.0f);
    EXPECT_EQ(1u, art->shapes().size()) << "the pieces are one shape";

    document.undoStack().undo();
    EXPECT_TRUE(document.childrenOf().empty() || document.artwork() == nullptr || document.artwork()->primitiveCount() == 0u);
}

TEST_F(FreehandToolTest, manyPaintbrushStrokesCanAllBeSelectedWithAMarquee) {
    window().runCommand("tool.paintbrush");
    for (int n = 0; n < 25; ++n) {
        const double left = 40.0 + 90.0 * double(n % 6);
        const double top = 200.0 + 80.0 * double(n / 6);
        std::vector<BLPoint> points;
        for (int i = 0; i <= 150; ++i) {
            points.push_back(BLPoint(left + 0.5 * double(i), top + 12.0 * std::sin(double(i) * 0.1 + double(n)) + 2.0 * std::sin(double(i) * 1.3)));
        }
        stroke(points);
    }
    curvy::SketchDocument& document = window().document();
    ASSERT_TRUE(document.artwork());
    EXPECT_EQ(25u, document.artwork()->shapes().size());

    window().runCommand("tool.select");
    ASSERT_EQ("select", window().tools().current()->id());
    window().pressed(pen_, at(30.0, 180.0), newui::mbmLeftButton, 0);
    for (int i = 1; i <= 40; ++i) {
        canvas().onMouseMove(canvas(), at(30.0 + 560.0 * double(i) / 40.0, 180.0 + 420.0 * double(i) / 40.0), newui::mbmLeftButton, 0);
    }
    canvas().onMouseUp(canvas(), at(590.0, 600.0), newui::mbmLeftButton, 0);
    EXPECT_EQ(25u, window().graph().selectionModel().items().size()) << "the marquee takes every stroke it contains";

    window().graph().selectionModel().clear();
    window().settings().selectRegion = curvy::Settings::SelectRegion::Freehand;
    std::vector<std::pair<double, double>> loop;
    for (int i = 0; i <= 600; ++i) {
        const double angle = 6.283185307 * double(i) / 600.0;
        loop.push_back({310.0 + 450.0 * std::cos(angle), 400.0 + 330.0 * std::sin(angle)});
    }
    const auto started = std::chrono::steady_clock::now();
    window().pressed(pen_, at(loop.front().first, loop.front().second), newui::mbmLeftButton, 0);
    for (std::size_t i = 1; i < loop.size(); ++i) {
        canvas().onMouseMove(canvas(), at(loop[i].first, loop[i].second), newui::mbmLeftButton, 0);
    }
    canvas().onMouseUp(canvas(), at(loop.back().first, loop.back().second), newui::mbmLeftButton, 0);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    EXPECT_EQ(25u, window().graph().selectionModel().items().size()) << "a freehand loop takes every stroke it encloses";
    EXPECT_LT(seconds, 3.0) << "a loop of 600 moves took " << seconds << " s";
}

TEST_F(FreehandToolTest, thePaintbrushNibOptionsStayInRange) {
    window().runCommand("tool.paintbrush");
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    tool->setNibRoundness(500.0);
    tool->setNibAngle(900.0);
    tool->setNibWidth(-4.0);
    EXPECT_EQ(100.0, tool->nibRoundness());
    EXPECT_EQ(180.0, tool->nibAngle());
    EXPECT_GT(tool->nibWidth(), 0.0);
    EXPECT_EQ(6u, tool->options().size());
}

TEST_F(FreehandToolTest, theHintBarNamesTheCurrentTool) {
    EXPECT_EQ("Freehand", window().workspace().hintTool());
    window().runCommand("tool.paintbrush");
    EXPECT_EQ("Paintbrush", window().workspace().hintTool());
    window().runCommand("tool.select");
    EXPECT_EQ("Select", window().workspace().hintTool());
    window().runCommand("tool.traceLine");
    EXPECT_EQ("Trace line", window().workspace().hintTool());
}

TEST_F(FreehandToolTest, theScatterBrushStandsFilledCopiesAlongTheStrokeAsOneShape) {
    window().runCommand("tool.scatter");
    ASSERT_EQ("scatter", window().tools().current()->id());
    curvy::SketchDocument& document = window().document();
    stroke(line(100.0, 100.0, 400.0, 300.0, 40));
    ASSERT_EQ(1u, document.childrenOf().size());
    jitnodes::GeometryHandle art = document.artwork();
    ASSERT_TRUE(art);
    EXPECT_GT(art->primitiveCount(), 5u) << "many copies of the shape";
    EXPECT_EQ(1u, art->shapes().size()) << "the stroke is one shape";
    const jitnodes::AttribArray* fill = art->findAttrib(jitnodes::AttribClass::primitive, "fill.a");
    ASSERT_NE(nullptr, fill);
    EXPECT_GT(fill->floats()[0], 0.0f);

    document.undoStack().undo();
    EXPECT_TRUE(document.childrenOf().empty() || document.artwork() == nullptr || document.artwork()->primitiveCount() == 0u);
}

TEST_F(FreehandToolTest, theScatterOptionsChangeTheCopiesAndStayInRange) {
    window().runCommand("tool.scatter");
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    tool->setScatterSpacing(1.0);
    tool->setScatterSize(-3.0);
    tool->setScatterRotation(900.0);
    tool->setScatterShape(99);
    EXPECT_EQ(10.0, tool->scatterSpacing());
    EXPECT_GT(tool->scatterSize(), 0.0);
    EXPECT_EQ(180.0, tool->scatterRotation());
    EXPECT_EQ(curvy::scattershapes::count() - 1, tool->scatterShape());
    EXPECT_EQ(10u, tool->options().size());

    tool->setScatterShape(0);
    tool->setScatterSpacing(170.0);
    tool->setScatterSize(1.0);
    stroke(line(100.0, 100.0, 400.0, 100.0, 40));
    const std::size_t sparse = window().document().artwork()->primitiveCount();
    window().document().undoStack().undo();
    tool->setScatterSpacing(60.0);
    stroke(line(100.0, 100.0, 400.0, 100.0, 40));
    EXPECT_GT(window().document().artwork()->primitiveCount(), sparse);
}
