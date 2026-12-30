#include "curvy/document/pathoperations.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/ui/workspace/radialmenu.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

    using curvy::NodeRef;
    using curvy::PathAnchor;
    using curvy::PathContour;
    using curvy::PathOperation;
    using curvy::PathPoints;
    using curvy::PointSelection;
    using curvy::PointType;

    PathAnchor anchorAt(double x, double y) {
        PathAnchor anchor;
        anchor.at = anchor.in = anchor.out = BLPoint(x, y);
        return anchor;
    }

    PathAnchor anchorAt(double x, double y, double inX, double inY, double outX, double outY) {
        PathAnchor anchor = anchorAt(x, y);
        anchor.in = BLPoint(inX, inY);
        anchor.out = BLPoint(outX, outY);
        anchor.type = PathPoints::typeOf(anchor);
        return anchor;
    }

    PathPoints pathOf(std::vector<PathAnchor> anchors, bool closed = false) {
        PathContour contour;
        contour.closed = closed;
        contour.cubic = true;
        contour.anchors = std::move(anchors);
        return PathPoints(std::vector<PathContour>{contour});
    }

    std::vector<BLPoint> sampled(const PathPoints& points, int perSegment) {
        std::vector<BLPoint> samples;
        for (const PathContour& contour : points.contours()) {
            for (std::size_t s = 0; s < contour.segmentCount(); ++s) {
                BLPoint c[4];
                contour.curve(s, c);
                for (int i = 0; i <= perSegment; ++i) {
                    const double t = double(i) / perSegment, u = 1.0 - t;
                    const double a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
                    samples.push_back(BLPoint(a * c[0].x + b * c[1].x + d * c[2].x + e * c[3].x, a * c[0].y + b * c[1].y + d * c[2].y + e * c[3].y));
                }
            }
        }
        return samples;
    }

    // The furthest a point of `from` is from the lines through `to`.
    double furthest(const std::vector<BLPoint>& from, const std::vector<BLPoint>& to) {
        double worst = 0.0;
        for (const BLPoint& a : from) {
            double nearest = 1e30;
            for (std::size_t i = 0; i + 1 < to.size(); ++i) {
                const BLPoint way(to[i + 1].x - to[i].x, to[i + 1].y - to[i].y);
                const double length = way.x * way.x + way.y * way.y;
                const double t = length > 0.0 ? std::clamp(((a.x - to[i].x) * way.x + (a.y - to[i].y) * way.y) / length, 0.0, 1.0) : 0.0;
                nearest = std::min(nearest, std::hypot(a.x - to[i].x - t * way.x, a.y - to[i].y - t * way.y));
            }
            worst = std::max(worst, nearest);
        }
        return worst;
    }

    // A sine wave of `count` anchors with their tangent handles, as an imported tracing has.
    std::vector<PathAnchor> wave(int count) {
        std::vector<PathAnchor> anchors;
        const double step = 400.0 / (count - 1);
        for (int i = 0; i < count; ++i) {
            const double x = i * step, y = 40.0 * std::sin(x / 40.0), slope = std::cos(x / 40.0), reach = step / 3.0;
            anchors.push_back(anchorAt(x, y, x - reach, y - slope * reach, x + reach, y + slope * reach));
        }
        anchors.front().in = anchors.front().at;
        anchors.back().out = anchors.back().at;
        return anchors;
    }

    void expectPoint(const BLPoint& got, double x, double y, double within = 1e-6) {
        EXPECT_NEAR(got.x, x, within);
        EXPECT_NEAR(got.y, y, within);
    }

    // ---- The document ----

    // An open line through (100, 100), (200, 100), (300, 100), (400, 200); a closed square from (100, 300) to (200, 400).
    class PathOperationsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Paths", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = document().addLayer();
            curvy::SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            look.strokeWidth = 3.0f;
            line_ = add({{100.0f, 100.0f}, {200.0f, 100.0f}, {300.0f, 100.0f}, {400.0f, 200.0f}}, false, look);
            square_ = add({{100, 300}, {200, 300}, {200, 400}, {100, 400}}, true, curvy::SketchDocument::PathLook());
            window().runCommand("tool.directSelect");
        }

        NodeRef add(const std::vector<std::pair<float, float>>& at, bool closed, const curvy::SketchDocument::PathLook& look) {
            std::vector<curvy::SketchDocument::PathPoint> points;
            for (const auto& [x, y] : at) {
                points.push_back({x, y});
            }
            return curvy::storedPathOf(document(), document().addPath(layer_, points, closed, false, look));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::DirectSelectTool& tool() { return static_cast<curvy::DirectSelectTool&>(*window().tools().find("directSelect")); }
        newui::UndoStack& undo() { return document().undoStack(); }
        std::string said() { return window().workspace().hintKeys(); }
        std::string refusal(const std::string& command) { return window().commands().refusal(command); }

        void select(const std::vector<PointSelection>& points) {
            std::vector<NodeRef> items;
            for (const PointSelection& part : points) {
                items.push_back(document().itemOf(part.node));
            }
            selection().setPoints(points);
            selection().replace(items);
        }
        curvy::PathShape shape(const NodeRef& node) { return curvy::pathShapeOf(document(), node).value(); }
        std::size_t anchors(const NodeRef& node) { return shape(node).points.anchorCount(); }
        PathAnchor anchor(const NodeRef& node, std::size_t number) {
            const curvy::PathShape found = shape(node);
            return found.points.anchor(*found.points.find(number));
        }
        std::size_t shapes() { return document().itemsOf(layer_).size(); }
        // Runs the command and expects one undo step that takes it back.
        void runOnce(const std::string& command) {
            const std::size_t before = undo().depth();
            window().runCommand(command);
            EXPECT_EQ(undo().depth(), before + 1) << command << ": " << said();
        }
        using LookKind = curvy::SketchDocument::LookKind;
        std::optional<std::map<std::string, float>> look(const NodeRef& item, LookKind kind) { return document().shapeLook(curvy::shapeOf(document(), item), kind); }
        const curvy::RingSet& rings() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::RingsController*>(component)) {
                    return found->rings();
                }
            }
            throw std::runtime_error("the window has no RingsController");
        }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        curvy::ToolOption option(const std::string& id) {
            for (const curvy::ToolOption& one : tool().options()) {
                if (one.id == id) {
                    return one;
                }
            }
            ADD_FAILURE() << "no option " << id;
            return {};
        }

        NodeRef layer_, line_, square_;
    };

}

// ---- Convert ----

TEST(PathConvert, aCornerGetsHandlesAThirdOfTheWayToEachNeighbour) {
    PathPoints points = pathOf({anchorAt(0, 0), anchorAt(30, 30), anchorAt(120, 0)});
    points.convert({0, 1}, PointType::Smooth);
    const PathAnchor smooth = points.anchor({0, 1});
    EXPECT_EQ(smooth.type, PointType::Smooth);
    expectPoint(smooth.in, 30 - std::hypot(30, 30) / 3, 30);
    expectPoint(smooth.out, 30 + std::hypot(90, 30) / 3, 30);
    points = pathOf({anchorAt(0, 0), anchorAt(30, 30), anchorAt(120, 0)});
    points.convert({0, 1}, PointType::Symmetric);
    const PathAnchor even = points.anchor({0, 1});
    EXPECT_EQ(even.type, PointType::Symmetric);
    EXPECT_NEAR(even.at.x - even.in.x, even.out.x - even.at.x, 1e-9);
    EXPECT_GT(even.out.x, even.at.x);
}

TEST(PathConvert, aSmoothPointKeepsItsLineBecomesEvenOrLosesItsHandles) {
    const PathPoints from = pathOf({anchorAt(0, 0), anchorAt(50, 50, 50, 40, 50, 80), anchorAt(100, 0)});
    PathPoints points = from;
    points.convert({0, 1}, PointType::Smooth);
    expectPoint(points.anchor({0, 1}).out, 50, 80);
    points.convert({0, 1}, PointType::Symmetric);
    expectPoint(points.anchor({0, 1}).in, 50, 30);
    expectPoint(points.anchor({0, 1}).out, 50, 70);
    points = from;
    points.convert({0, 1}, PointType::Corner);
    EXPECT_FALSE(points.anchor({0, 1}).hasIn());
    EXPECT_FALSE(points.anchor({0, 1}).hasOut());
    EXPECT_EQ(points.anchor({0, 1}).type, PointType::Corner);
}

TEST(PathConvert, aSymmetricPointStaysAsItIsWhenSmoothAndLosesItsHandlesAsACorner) {
    PathPoints points = pathOf({anchorAt(0, 0), anchorAt(50, 50, 30, 50, 70, 50), anchorAt(100, 0)});
    ASSERT_EQ(points.anchor({0, 1}).type, PointType::Symmetric);
    points.convert({0, 1}, PointType::Smooth);
    EXPECT_EQ(points.anchor({0, 1}).type, PointType::Smooth);
    expectPoint(points.anchor({0, 1}).in, 30, 50);
    expectPoint(points.anchor({0, 1}).out, 70, 50);
    points.convert({0, 1}, PointType::Corner);
    EXPECT_FALSE(points.anchor({0, 1}).hasIn() || points.anchor({0, 1}).hasOut());
}

// ---- Simplify and smooth ----

TEST(PathSimplify, aDensePathKeepsItsCurveWithinTheToleranceWithFarFewerPoints) {
    const PathPoints dense = pathOf(wave(201));
    for (const double tolerance : {0.1, 0.5, 2.0}) {
        curvy::SimplifyOptions options;
        options.tolerance = tolerance;
        const PathPoints made = curvy::simplified(dense, {}, options);
        EXPECT_LT(made.anchorCount(), 40u) << tolerance;
        EXPECT_GE(made.anchorCount(), 2u);
        const std::vector<BLPoint> before = sampled(dense, 10), after = sampled(made, 400);
        EXPECT_LE(furthest(before, after), tolerance) << tolerance;
        EXPECT_LE(furthest(after, before), tolerance) << tolerance;
        expectPoint(made.anchor({0, 0}).at, dense.anchor({0, 0}).at.x, dense.anchor({0, 0}).at.y);
        expectPoint(made.contours()[0].anchors.back().at, 400, dense.contours()[0].anchors.back().at.y);
    }
}

TEST(PathSimplify, cornersSharperThanTheAngleStay) {
    // Two waves that meet in a point at x = 400, the second going back down steeply.
    std::vector<PathAnchor> anchors = wave(101);
    anchors.back().out = anchors.back().at;
    const BLPoint corner = anchors.back().at;
    for (int i = 1; i <= 50; ++i) {
        anchors.push_back(anchorAt(corner.x - i * 2.0, corner.y + 200.0 + i * 3.0));
    }
    const PathPoints path = pathOf(anchors);
    const auto has = [](const PathPoints& points, const BLPoint& at) {
        const std::vector<PathAnchor>& all = points.contours()[0].anchors;
        return std::any_of(all.begin(), all.end(), [&at](const PathAnchor& one) { return std::hypot(one.at.x - at.x, one.at.y - at.y) < 1e-6; });
    };
    curvy::SimplifyOptions options;
    options.tolerance = 5.0;
    const PathPoints made = curvy::simplified(path, {}, options);
    EXPECT_TRUE(has(made, corner));
    EXPECT_TRUE(has(made, anchors[101].at)) << "where the steep line turns";
    EXPECT_LT(made.anchorCount(), 20u);
    // A shallow zigzag of 20 degrees at each point: gone with the angle over it, kept with the angle under it.
    std::vector<PathAnchor> zigzag;
    for (int i = 0; i < 21; ++i) {
        zigzag.push_back(anchorAt(i * 10.0, i % 2 == 0 ? 0.0 : 10.0 * std::tan(10.0 * 3.14159265 / 180.0)));
    }
    options.cornerAngle = 15.0;
    EXPECT_EQ(curvy::simplified(pathOf(zigzag), {}, options).anchorCount(), 21u);
    options.cornerAngle = 25.0;
    EXPECT_LT(curvy::simplified(pathOf(zigzag), {}, options).anchorCount(), 21u);
}

TEST(PathSimplify, straightLinesStayStraightAndAClosedPathKeepsTwoPoints) {
    std::vector<PathAnchor> line;
    for (int i = 0; i <= 10; ++i) {
        line.push_back(anchorAt(i * 10.0, i * 5.0));
    }
    const PathPoints made = curvy::simplified(pathOf(line), {}, curvy::SimplifyOptions());
    ASSERT_EQ(made.anchorCount(), 2u);
    EXPECT_FALSE(made.anchor({0, 0}).hasOut());
    EXPECT_FALSE(made.anchor({0, 1}).hasIn());
    std::vector<PathAnchor> circle;
    for (int i = 0; i < 72; ++i) {
        const double a = i * 3.14159265358979 / 36.0, k = 100.0 * 4.0 / 3.0 * std::tan(3.14159265358979 / 144.0);
        const double x = 100 * std::cos(a), y = 100 * std::sin(a), dx = -std::sin(a) * k, dy = std::cos(a) * k;
        circle.push_back(anchorAt(x, y, x - dx, y - dy, x + dx, y + dy));
    }
    curvy::SimplifyOptions options;
    options.tolerance = 0.5;
    const PathPoints round = curvy::simplified(pathOf(circle, true), {}, options);
    EXPECT_LE(round.anchorCount(), 8u);
    EXPECT_TRUE(round.contours()[0].closed);
    EXPECT_LE(furthest(sampled(pathOf(circle, true), 8), sampled(round, 300)), 0.5);
    options.tolerance = 1000.0;
    EXPECT_GE(curvy::simplified(pathOf(circle, true), {}, options).anchorCount(), 2u);
}

TEST(PathSimplify, onlyTheChosenPointsGo) {
    const PathPoints dense = pathOf(wave(101));
    std::set<std::size_t> chosen;
    for (std::size_t i = 50; i < 101; ++i) {
        chosen.insert(i);
    }
    const PathPoints made = curvy::simplified(dense, chosen, curvy::SimplifyOptions());
    ASSERT_GT(made.anchorCount(), 50u);
    EXPECT_LT(made.anchorCount(), 65u);
    for (std::size_t i = 0; i < 49; ++i) {
        expectPoint(made.anchor({0, i}).out, dense.anchor({0, i}).out.x, dense.anchor({0, i}).out.y);
    }
}

TEST(PathSmooth, keepsTheCountAndThePlacesAndMakesEveryPointSmooth) {
    const PathPoints zigzag = pathOf({anchorAt(0, 0), anchorAt(50, 50), anchorAt(100, 0), anchorAt(150, 50)});
    const PathPoints made = curvy::smoothed(zigzag, {});
    ASSERT_EQ(made.anchorCount(), 4u);
    for (std::size_t i = 0; i < 4; ++i) {
        const PathAnchor& anchor = made.anchor({0, i});
        expectPoint(anchor.at, zigzag.anchor({0, i}).at.x, zigzag.anchor({0, i}).at.y);
        EXPECT_EQ(anchor.type, PointType::Smooth) << i;
    }
    EXPECT_TRUE(made.anchor({0, 0}).hasOut());
    const PathPoints one = curvy::smoothed(zigzag, {1});
    EXPECT_TRUE(one.anchor({0, 1}).hasIn());
    EXPECT_FALSE(one.anchor({0, 2}).hasIn()) << "not chosen";
}

// ---- The commands ----

TEST_F(PathOperationsTest, eachConvertIsOneStep) {
    select({{line_, {1, 2}}});
    runOnce("path.smooth");
    EXPECT_EQ(anchor(line_, 1).type, PointType::Smooth);
    EXPECT_TRUE(anchor(line_, 2).hasIn());
    runOnce("path.symmetric");
    EXPECT_EQ(anchor(line_, 2).type, PointType::Symmetric);
    runOnce("path.corner");
    EXPECT_FALSE(anchor(line_, 2).hasIn());
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{line_, {1, 2}}})) << "still selected";
}

TEST_F(PathOperationsTest, deleteAndAddMidpoints) {
    select({{line_, {0, 1}}});
    runOnce("path.addMidpoints");
    ASSERT_EQ(anchors(line_), 6u);
    expectPoint(anchor(line_, 1).at, 150, 100);
    expectPoint(anchor(line_, 3).at, 250, 100);
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{line_, {1, 3}}})) << "the new points";
    runOnce("path.deletePoints");
    EXPECT_EQ(anchors(line_), 4u);
    select({{line_, {3}}});
    EXPECT_NE(refusal("path.addMidpoints"), "") << "nothing after the last point";
    select({{square_, {3}}});
    runOnce("path.addMidpoints");
    expectPoint(anchor(square_, 4).at, 100, 350);
}

TEST_F(PathOperationsTest, cuttingAnOpenPathMakesTwoObjectsWithTheSameLookAndTransform) {
    const NodeRef item = document().itemOf(line_);
    const std::size_t before = shapes();
    const jitnodes::Matrix2D placed = shape(line_).toDocument;
    select({{line_, {1}}});
    runOnce("path.cut");
    ASSERT_EQ(shapes(), before + 1);
    ASSERT_EQ(selection().points().size(), 2u) << "both ends of the cut";
    const NodeRef other = selection().points()[1].node;
    EXPECT_EQ(anchors(line_), 2u);
    EXPECT_EQ(anchors(other), 3u);
    expectPoint(anchor(line_, 1).at, 200, 100);
    expectPoint(anchor(other, 0).at, 200, 100);
    expectPoint(anchor(other, 2).at, 400, 200);
    const NodeRef copy = document().itemOf(other);
    EXPECT_EQ(look(copy, LookKind::Stroke), look(item, LookKind::Stroke));
    EXPECT_EQ(look(copy, LookKind::Fill), look(item, LookKind::Fill));
    const auto [x, y] = shape(other).toDocument.apply(10.0, 20.0);
    const auto [wasX, wasY] = placed.apply(10.0, 20.0);
    EXPECT_DOUBLE_EQ(x, wasX);
    EXPECT_DOUBLE_EQ(y, wasY);
    runOnce("path.join");
    EXPECT_EQ(shapes(), before) << "joined again";
    EXPECT_EQ(anchors(line_), 4u);
    undo().undo();
    undo().undo();
    EXPECT_EQ(shapes(), before);
    EXPECT_EQ(anchors(line_), 4u);
}

TEST_F(PathOperationsTest, anEndIsNotCutAndAClosedPathOpens) {
    const std::size_t before = shapes(), steps = undo().depth();
    select({{line_, {0}}});
    EXPECT_EQ(refusal("path.cut"), "An open path cannot be cut at its end");
    window().runCommand("path.cut");
    EXPECT_EQ(said(), "An open path cannot be cut at its end");
    EXPECT_EQ(undo().depth(), steps);
    select({{square_, {2}}});
    runOnce("path.cut");
    EXPECT_EQ(shapes(), before);
    EXPECT_FALSE(shape(square_).points.contours()[0].closed);
    ASSERT_EQ(anchors(square_), 5u);
    expectPoint(anchor(square_, 0).at, 200, 400);
    expectPoint(anchor(square_, 4).at, 200, 400);
}

TEST_F(PathOperationsTest, severalCutsMakeAPieceEach) {
    const std::size_t before = shapes();
    select({{line_, {1, 2}}, {square_, {0, 2}}});
    runOnce("path.cut");
    EXPECT_EQ(shapes(), before + 3) << "two more of the line, one of the square";
    undo().undo();
    EXPECT_EQ(shapes(), before);
}

TEST_F(PathOperationsTest, joiningTheEndsOfOnePathClosesItWithASegmentOrMergesThem) {
    select({{line_, {0, 3}}});
    runOnce("path.join");
    EXPECT_TRUE(shape(line_).points.contours()[0].closed);
    EXPECT_EQ(anchors(line_), 4u) << "a segment between them";
    const NodeRef close = add({{10, 10}, {60, 10}, {60, 60}, {10.4f, 10.4f}}, false, curvy::SketchDocument::PathLook());
    select({{close, {0, 3}}});
    runOnce("path.join");
    EXPECT_TRUE(shape(close).points.contours()[0].closed);
    EXPECT_EQ(anchors(close), 3u) << "merged into one";
}

TEST_F(PathOperationsTest, joiningTwoPathsKeepsTheFirstSelected) {
    curvy::SketchDocument::PathLook thick;
    thick.hasFill = false;
    thick.hasStroke = true;
    thick.strokeWidth = 9.0f;
    const NodeRef other = add({{400, 500}, {450, 200}}, false, thick);
    const std::size_t before = shapes();
    const NodeRef otherItem = document().itemOf(other);
    select({{other, {1}}, {line_, {3}}});
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(newui::UIInputManager::instance().routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterJ));
    EXPECT_EQ(said(), "Joined into one path");
    EXPECT_EQ(shapes(), before - 1);
    ASSERT_TRUE(document().hasNode(other)) << "the first selected stays";
    EXPECT_FALSE(document().hasNode(line_));
    EXPECT_EQ(anchors(other), 6u) << "a segment from (450, 200) to (400, 200)";
    EXPECT_EQ(look(otherItem, LookKind::Stroke)->at("width"), 9.0f);
    undo().undo();
    EXPECT_EQ(shapes(), before);
}

TEST_F(PathOperationsTest, joinNeedsTwoEnds) {
    const std::string reason = "Select two end points of open paths to join them";
    for (const std::vector<PointSelection>& points :
         std::vector<std::vector<PointSelection>>{{{line_, {0}}}, {{line_, {0, 1}}}, {{square_, {0, 1}}}, {{line_, {0, 3}}, {square_, {0}}}}) {
        select(points);
        EXPECT_EQ(refusal("path.join"), reason);
    }
}

TEST_F(PathOperationsTest, closeAndOpen) {
    select({{line_, {1}}});
    EXPECT_NE(refusal("path.open"), "");
    runOnce("path.close");
    EXPECT_TRUE(shape(line_).points.contours()[0].closed);
    EXPECT_NE(refusal("path.close"), "");
    select({{line_, {2}}});
    runOnce("path.open");
    EXPECT_FALSE(shape(line_).points.contours()[0].closed);
    EXPECT_EQ(anchors(line_), 4u);
    expectPoint(anchor(line_, 0).at, 300, 100);
    // Whole paths, by the ring's one slot.
    selection().clearPoints();
    selection().replace({document().itemOf(square_)});
    EXPECT_EQ(window().commands().find("path.closeOrOpen")->label(), "Open");
    runOnce("path.closeOrOpen");
    EXPECT_FALSE(shape(square_).points.contours()[0].closed);
    expectPoint(anchor(square_, 0).at, 100, 300);
}

TEST_F(PathOperationsTest, reverseKeepsTheDrawingAndTheTypes) {
    select({{line_, {1}}});
    window().runCommand("path.symmetric");
    const std::vector<BLPoint> before = sampled(shape(line_).points, 16);
    runOnce("path.reverse");
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{line_, {2}}})) << "the same point under its new number";
    EXPECT_EQ(anchor(line_, 2).type, PointType::Symmetric);
    expectPoint(anchor(line_, 0).at, 400, 200);
    std::vector<BLPoint> after = sampled(shape(line_).points, 16);
    std::reverse(after.begin(), after.end());
    ASSERT_EQ(before.size(), after.size());
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectPoint(after[i], before[i].x, before[i].y, 1e-3);
    }
}

TEST_F(PathOperationsTest, averageAndAlignMoveTheHandlesToo) {
    select({{line_, {1}}});
    window().runCommand("path.symmetric");
    const double reach = anchor(line_, 1).out.x - anchor(line_, 1).at.x;
    select({{line_, {1, 3}}});
    runOnce("path.alignH");
    expectPoint(anchor(line_, 1).at, 200, 150, 1e-3);
    expectPoint(anchor(line_, 3).at, 400, 150, 1e-3);
    expectPoint(anchor(line_, 1).out, 200 + reach, 150, 1e-3);
    undo().undo();
    runOnce("path.alignV");
    expectPoint(anchor(line_, 1).at, 300, 100, 1e-3);
    expectPoint(anchor(line_, 3).at, 300, 200, 1e-3);
    undo().undo();
    select({{line_, {1}}, {square_, {1}}});
    runOnce("path.average");
    expectPoint(anchor(line_, 1).at, 200, 200, 1e-3);
    expectPoint(anchor(square_, 1).at, 200, 200, 1e-3);
    select({{line_, {1}}});
    EXPECT_EQ(refusal("path.average"), "Select two or more points");
}

TEST_F(PathOperationsTest, simplifyAndSmoothPathWorkOnAWholePath) {
    curvy::SketchDocument::PathLook look;
    const NodeRef dense = curvy::storedPathOf(document(), document().addPath(layer_, pathOf(wave(201)), look, "Dense"));
    selection().clearPoints();
    selection().replace({document().itemOf(dense)});
    const std::vector<BLPoint> before = sampled(shape(dense).points, 10);
    runOnce("path.simplify");
    const std::size_t left = anchors(dense);
    EXPECT_LT(left, 40u);
    EXPECT_EQ(said(), "Simplify: 201 to " + std::to_string(left) + " points");
    EXPECT_LE(furthest(before, sampled(shape(dense).points, 400)), 1.0);
    runOnce("path.smoothPath");
    EXPECT_EQ(anchors(dense), left);
    const std::size_t steps = undo().depth();
    selection().replace({document().itemOf(line_)});
    window().runCommand("path.simplify");
    EXPECT_EQ(undo().depth(), steps + 1) << "(200, 100) lies on the line";
    EXPECT_EQ(anchors(line_), 3u) << "the bend stays";
}

TEST_F(PathOperationsTest, disabledCommandsSayWhy) {
    selection().clearPoints();
    selection().clear();
    for (const char* command : {"path.smooth", "path.corner", "path.symmetric", "path.deletePoints", "path.addMidpoints", "path.cut", "path.join", "path.close",
                                "path.open", "path.reverse", "path.average", "path.alignH", "path.alignV", "path.simplify", "path.smoothPath", "path.closeOrOpen"}) {
        EXPECT_FALSE(window().commands().enabled(command)) << command;
        window().runCommand(command);
        EXPECT_EQ(said(), "Select points first, with Direct Select (A)") << command;
    }
    const NodeRef star = document().addShape(layer_, "star", {}, curvy::SketchDocument::PathLook());
    const NodeRef text = document().addText(layer_, "Words", 100.0f, 600.0f, "Arial", 24.0f, curvy::SketchDocument::PathLook());
    for (const NodeRef& node : {star, text}) {
        selection().replace({document().itemOf(node)});
        EXPECT_TRUE(window().commands().enabled("path.simplify")) << "it asks to make a path first";
        EXPECT_TRUE(window().commands().enabled("path.makePath"));
        selection().setPoints({{curvy::pathShapeOf(document(), node)->node, {0}}});
        EXPECT_TRUE(window().commands().enabled("path.smooth"));
        selection().clearPoints();
    }
    selection().replace({document().itemOf(line_)});
    EXPECT_EQ(refusal("path.makePath"), "Select a shape or a text that is no path yet");
    document().setObjectLocked(layer_, true);
    selection().setPoints({{line_, {1}}});
    EXPECT_NE(refusal("path.smooth").find("is locked"), std::string::npos) << refusal("path.smooth");
}

// ---- The ring, the menu, the card, the eraser ----

TEST_F(PathOperationsTest, thePointRingOpensOverAPointOrWithPointsSelected) {
    const auto open = [this](double x, double y) {
        canvas().onMouseMove(canvas(), at(x, y), 0, 0);
        window().openRing(false);
        return window().menu().isOpen() ? window().menu().ring().id : std::string();
    };
    for (const char* command : {"tool.directSelect", "tool.pen"}) {
        window().runCommand(command);
        selection().clearPoints();
        EXPECT_EQ(open(200, 100), "ring.points") << command;
        EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{line_, {1}}})) << "the point under the pointer";
        window().menu().handleEscape();
        EXPECT_EQ(open(500, 700), "ring.points") << "points are selected";
        window().menu().handleEscape();
        selection().clearPoints();
        EXPECT_NE(open(500, 700), "ring.points");
        window().menu().handleEscape();
    }
    window().runCommand("tool.select");
    selection().setPoints({{line_, {1}}});
    EXPECT_NE(open(500, 700), "ring.points") << "another tool";
}

TEST_F(PathOperationsTest, theRingsSlotsAndKeys) {
    const curvy::RadialRing* ring = rings().find("ring.points");
    ASSERT_NE(ring, nullptr);
    std::vector<std::string> slots;
    for (const curvy::RadialSlot& slot : ring->slots) {
        slots.push_back(slot.label + " " + slot.key);
    }
    EXPECT_EQ(slots, (std::vector<std::string>{"Smooth S", "Corner C", "Symmetric Y", "Delete X", "Add A", "Cut T", "Close O", "Reverse R", "Make path M"}));
    canvas().onMouseMove(canvas(), at(200, 100), 0, 0);
    window().openRing(false);
    ASSERT_TRUE(window().menu().isOpen());
    window().menu().handleKey("S");
    EXPECT_EQ(anchor(line_, 1).type, PointType::Smooth);
    EXPECT_FALSE(window().menu().isOpen());
    selection().setPoints({{line_, {0}}});
    canvas().onMouseMove(canvas(), at(100, 100), 0, 0);
    window().openRing(false);
    window().menu().handleKey("T");
    EXPECT_TRUE(window().menu().isOpen()) << "it cannot be cut there";
    EXPECT_EQ(said(), "Ring: Points - An open path cannot be cut at its end");
}

TEST_F(PathOperationsTest, theEditMenusPathLinesFollowTheSelection) {
    const auto path = [this]() {
        const std::vector<curvy::PanelMenuEntry> entries = window().editMenuEntries();
        return entries.back();
    };
    EXPECT_EQ(path().text, "Path");
    select({{line_, {0, 3}}});
    std::vector<std::string> on;
    std::size_t lines = 0;
    for (const curvy::PanelMenuEntry& entry : path().children) {
        if (entry.separator) {
            continue;
        }
        ++lines;
        EXPECT_TRUE(window().commands().has(entry.command)) << entry.command;
        if (entry.enabled) {
            on.push_back(entry.command);
        }
        if (entry.command == "path.join") {
            EXPECT_EQ(entry.shortcut, "Ctrl+J");
        }
    }
    EXPECT_EQ(lines, 16u);
    EXPECT_NE(std::find(on.begin(), on.end(), "path.join"), on.end());
    EXPECT_EQ(std::find(on.begin(), on.end(), "path.cut"), on.end());
    EXPECT_EQ(std::find(on.begin(), on.end(), "path.open"), on.end());
}

TEST_F(PathOperationsTest, theCardPreviewsSimplifyWithoutChangingTheDocument) {
    const NodeRef dense = curvy::storedPathOf(document(), document().addPath(layer_, pathOf(wave(201)), curvy::SketchDocument::PathLook(), "Dense"));
    selection().clearPoints();
    selection().replace({document().itemOf(dense)});
    const std::size_t steps = undo().depth();
    EXPECT_EQ(option("simplifyCount").text(), "");
    EXPECT_TRUE(option("simplifyTolerance").setText("2 pt"));
    EXPECT_DOUBLE_EQ(settings_.simplifyTolerance, 2.0);
    EXPECT_TRUE(tool().simplifyPreview());
    const std::size_t after = tool().simplifyCounts().second;
    EXPECT_EQ(option("simplifyCount").text(), "201 to " + std::to_string(after));
    EXPECT_TRUE(option("simplifyTolerance").setText("0.05 pt"));
    EXPECT_GT(tool().simplifyCounts().second, after) << "a finer tolerance keeps more";
    option("simplifyCorner").set(60.0);
    EXPECT_DOUBLE_EQ(settings_.simplifyCornerAngle, 60.0);
    EXPECT_EQ(undo().depth(), steps);
    EXPECT_EQ(anchors(dense), 201u);
    canvas().filterKey(0, newui::vkEscape);
    EXPECT_FALSE(tool().simplifyPreview());
    option("simplifyPreview").set(1.0);
    const std::size_t shown = tool().simplifyCounts().second;
    option("simplifyRun").set(0.0);
    EXPECT_EQ(anchors(dense), shown) << "what the preview showed";
    EXPECT_FALSE(tool().simplifyPreview());
    EXPECT_EQ(undo().depth(), steps + 1);
}

TEST_F(PathOperationsTest, theCardFollowsAPathSelectedElsewhere) {
    selection().clearPoints();
    selection().clear();
    auto* preview = dynamic_cast<newui::Control*>(frame_.rootView().findView("option_simplifyPreview"));
    ASSERT_NE(preview, nullptr);
    EXPECT_FALSE(preview->isEnabled());
    selection().replace({document().itemOf(line_)});
    preview = dynamic_cast<newui::Control*>(frame_.rootView().findView("option_simplifyPreview"));
    ASSERT_NE(preview, nullptr);
    EXPECT_TRUE(preview->isEnabled()) << "as from the Outline: no click on the canvas";
}

TEST_F(PathOperationsTest, theEraserEndDeletesTheAnchorItTouches) {
    newui::PenState eraser;
    eraser.inRange = eraser.eraser = true;
    settings_.eraserEnd = curvy::Settings::EraserAction::Erase;
    const std::size_t steps = undo().depth();
    window().pressed(eraser, at(200, 100), newui::mbmLeftButton, 0);
    EXPECT_EQ(anchors(line_), 3u);
    EXPECT_EQ(undo().depth(), steps + 1);
    window().runCommand("tool.pen");
    window().pressed(eraser, at(200, 300), newui::mbmLeftButton, 0);
    EXPECT_EQ(anchors(square_), 3u);
    EXPECT_EQ(undo().depth(), steps + 2);
    window().pressed(eraser, at(500, 700), newui::mbmLeftButton, 0);
    EXPECT_EQ(undo().depth(), steps + 2) << "nothing there, and the Pen draws nothing";
}

// ---- Python ----

TEST(PathOperationsPython, cutJoinReverseSimplifyAndSmooth) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Paths", 400.0f, 400.0f);
    const auto run = [&document](const std::string& code) { return curvytest::sharedConsole().run(code, &document); };
    auto result = run("layer = doc.add_layer()\n"
                      "P = curvy.PathPoint\n"
                      "p = layer.add_path([P(0, 0), P(100, 0), P(200, 0), P(200, 100)])\n"
                      "q = p.cut(1)\n"
                      "print(len(p.points), len(q.points), p.cut(0))\n"
                      "j = doc.join(p, -1, q, 0)\n"
                      "print(len(j.points), len(layer.items))\n"
                      "j.reverse()\n"
                      "print(j.points[0].x, j.points[0].y)\n"
                      "print(j.simplify(0.5), len(j.points))\n"
                      "j.smooth()\n"
                      "print([a.type for a in j.points])\n"
                      "j.set_point(1, type='corner')\n"
                      "print(j.points[1].type, j.points[1].in_, j.points[1].out)\n"
                      "doc.join(j, 0, j, -1)\n"
                      "print(j.points[0].closed)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "2 3 None\n4 1\n200.0 100.0\n1 3\n['smooth', 'smooth', 'smooth']\ncorner None None\nTrue\n");
    EXPECT_FALSE(run("doc.join(j, 0, j, 1)").ok) << "closed";
    EXPECT_FALSE(run("j.simplify(0)").ok);
    EXPECT_FALSE(run("j.simplify(1, corner_angle=200)").ok);
    EXPECT_FALSE(run("j.cut(9)").ok);
}
