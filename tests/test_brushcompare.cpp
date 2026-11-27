#include "coveragecompare.h"

#include "curvy/objectnode.h"
#include "curvy/shapegeometry.h"
#include "curvy/sketchdocument.h"

#include <jitnodes/geo/nibBrush.h>
#include <jitnodes/geo/trajectoryFit.h>
#include <jitnodes/graph/assetLibrary.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

namespace {

    // The calligraphy node as it was until 2026-11-25, kept here as the reference the new node is measured against: for every pair of
    // consecutive samples the convex hull of the nib at both, one closed polygon each, so filling them non-zero is the swept area.
    class OldCalligraphy {
    public:
        explicit OldCalligraphy(const jitnodes::NibBrush& nib) : nib_(nib) {}

        void add(const jitnodes::Geometry& src) {
            const jitnodes::AlignedArray<float>* w = src.findPointAttrib("w");
            bool scaled = false;
            for (std::uint32_t i = 0; w != nullptr && i < src.pointCount() && !scaled; ++i) {
                scaled = (*w)[i] > 0.0f;
            }
            for (const jitnodes::Primitive& prim : src.primitives()) {
                for (std::uint32_t k = 0; k + 1 < prim.count; ++k) {
                    const std::uint32_t a = prim.start + k, b = a + 1;
                    const double sa = scaled ? std::max(double((*w)[a]), 0.02) : 1.0;
                    const double sb = scaled ? std::max(double((*w)[b]), 0.02) : 1.0;
                    if (std::hypot(double(src.x()[b] - src.x()[a]), double(src.y()[b] - src.y()[a])) < 0.05) {
                        continue;
                    }
                    std::vector<std::pair<double, double>> both;
                    for (const jitnodes::CurveFit::Point& c : nib_.corners) {
                        both.push_back({c.x * sa + src.x()[a], c.y * sa + src.y()[a]});
                        both.push_back({c.x * sb + src.x()[b], c.y * sb + src.y()[b]});
                    }
                    const std::vector<std::pair<double, double>> hull = hullOf(std::move(both));
                    if (hull.size() < 3) {
                        continue;
                    }
                    jitnodes::Primitive made;
                    made.start = std::uint32_t(xs_.size());
                    made.count = std::uint32_t(hull.size());
                    made.closed = true;
                    for (const auto& p : hull) {
                        xs_.push_back(float(p.first));
                        ys_.push_back(float(p.second));
                    }
                    prims_.push_back(made);
                }
            }
        }

        jitnodes::Geometry geometry() const {
            jitnodes::Geometry g;
            g.resizePoints(xs_.size());
            for (std::size_t i = 0; i < xs_.size(); ++i) {
                g.x()[i] = xs_[i];
                g.y()[i] = ys_[i];
            }
            for (const jitnodes::Primitive& p : prims_) {
                g.addPrimitive(p);
            }
            return g;
        }

    private:
        static double cross(const std::pair<double, double>& o, const std::pair<double, double>& a, const std::pair<double, double>& b) {
            return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
        }

        static std::vector<std::pair<double, double>> hullOf(std::vector<std::pair<double, double>> pts) {
            std::sort(pts.begin(), pts.end());
            std::vector<std::pair<double, double>> hull(pts.size() * 2);
            std::size_t k = 0;
            for (std::size_t i = 0; i < pts.size(); ++i) {
                while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0.0) {
                    --k;
                }
                hull[k++] = pts[i];
            }
            for (std::size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
                while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0.0) {
                    --k;
                }
                hull[k++] = pts[i - 1];
            }
            hull.resize(k > 1 ? k - 1 : k);
            return hull;
        }

        jitnodes::NibBrush nib_;
        std::vector<float> xs_, ys_;
        std::vector<jitnodes::Primitive> prims_;
    };

    class BrushCompare : public ::testing::Test {
    protected:
        // Picture pixels per unit when one stroke is compared. A light stroke running along the nib is about an eighth of a unit thick: at 2
        // pixels per unit such a sliver is drawn in one picture and not the other, which reads as a distance of tens of units.
        static constexpr double kStrokeScale = 4.0;

        // A definition an earlier test left installed would replace the input asset embedded in perf2.curvy.
        void SetUp() override { forgetInstalledAsset(); }
        void TearDown() override { forgetInstalledAsset(); }

        static void forgetInstalledAsset() {
            jitnodes::AssetLibrary& library = jitnodes::AssetLibrary::instance();
            if (library.has("inputPressureCurve")) {
                library.uninstall("inputPressureCurve");
            }
        }

        static std::string sample(const char* name) {
            return (std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / name).u8string();
        }

        // The page at 2 pixels to the unit, so a boundary position is good to a quarter of a unit.
        static curvytest::CoverageMask mask(const jitnodes::Geometry& geometry, curvy::SketchDocument& document) {
            return curvytest::CoverageMask(geometry, int(document.pageWidth() * 2.0f), int(document.pageHeight() * 2.0f), 2.0);
        }

        static curvytest::CoverageMask mask(curvy::SketchDocument& document) { return mask(*document.artwork(), document); }
    };

    // The parameter: true measures with the Pressure curve that ships in Resources/inputassets, false with the one embedded in the sample.
    class BrushCompareCurve : public BrushCompare, public ::testing::WithParamInterface<bool> {
    protected:
        void SetUp() override {
            BrushCompare::SetUp();
            if (GetParam()) {
                std::ifstream in(std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "inputassets" / "inputPressureCurve.asset.json");
                ASSERT_TRUE(in) << "the shipped asset is there";
                std::stringstream text;
                text << in.rdbuf();
                jitnodes::AssetLibrary::instance().apply(jitnodes::AssetDefinition::fromText(text.str()));
            }
        }
    };

    INSTANTIATE_TEST_SUITE_P(Curves, BrushCompareCurve, ::testing::Bool(),
                             [](const ::testing::TestParamInfo<bool>& info) { return std::string(info.param ? "shipped" : "embedded"); });

}

TEST_F(BrushCompare, twoRenderingsOfTheSameDocumentDoNotDiffer) {
    curvy::SketchDocument first, second;
    ASSERT_TRUE(first.load(sample("perf2.curvy"))) << first.lastError();
    ASSERT_TRUE(second.load(sample("perf2.curvy"))) << second.lastError();
    const curvytest::CoverageMask a = mask(first), b = mask(second);
    const curvytest::CoverageDifference diff = curvytest::CoverageMask::compare(a, b);
    EXPECT_GT(diff.areaA, 100.0) << "the scribble is drawn";
    EXPECT_EQ(diff.differing, 0u);
    EXPECT_EQ(diff.maxDistance, 0.0);
    EXPECT_DOUBLE_EQ(diff.areaA, diff.areaB);
}

TEST_F(BrushCompare, aMovedPictureIsReportedWithItsDistance) {
    curvy::SketchDocument first, second;
    ASSERT_TRUE(first.load(sample("perf2.curvy"))) << first.lastError();
    ASSERT_TRUE(second.load(sample("perf2.curvy"))) << second.lastError();
    const curvytest::CoverageMask a = mask(first);
    const jitnodes::GeometryHandle artwork = second.artwork();
    jitnodes::Geometry moved = *artwork;
    for (std::uint32_t i = 0; i < moved.pointCount(); ++i) {
        moved.x()[i] += 3.0f;
    }
    const curvytest::CoverageMask b(moved, a.width(), a.height(), a.scale());
    const curvytest::CoverageDifference diff = curvytest::CoverageMask::compare(a, b);
    EXPECT_GT(diff.differing, 1000u);
    EXPECT_GT(diff.maxDistance, 2.0);
    EXPECT_LT(diff.maxDistance, 4.0) << "a move of 3 units shows as at most about that distance between the boundaries";
}

TEST_P(BrushCompareCurve, everyStrokeOfPerf2StaysCloseToItsOldHullUnionInOneOutline) {
    curvy::SketchDocument document;
    ASSERT_TRUE(document.load(sample("perf2.curvy"))) << document.lastError();

    double worst = 0.0, oldArea = 0.0, newArea = 0.0;
    std::size_t strokes = 0, oldPrims = 0, newPrims = 0, oldPoints = 0, newPoints = 0, taps = 0;
    std::function<void(const curvy::NodeRef&)> walk = [&](const curvy::NodeRef& parent) {
        for (const curvy::NodeRef& ref : document.childrenOf(parent)) {
            if (auto* object = dynamic_cast<curvy::ObjectNode*>(&document.node(ref))) {
                jitnodes::Network& net = object->network();
                for (const jitnodes::NodeId id : net.nodeIds()) {
                    const jitnodes::Node& node = net.node(id);
                    if (node.typeName() != "calligraphy") {
                        continue;
                    }
                    OldCalligraphy old(jitnodes::NibBrush::oval(node.getFloat("width"), node.getFloat("angle"), node.getFloat("roundness")));
                    old.add(*net.cook(net.inputOf(id, 0)));
                    const jitnodes::Geometry reference = old.geometry();
                    const jitnodes::GeometryHandle made = net.cook(id);
                    EXPECT_GE(made->primitiveCount(), 1u) << "every stroke is drawn";
                    newPrims += made->primitiveCount();
                    newPoints += made->pointCount();
                    if (reference.primitiveCount() == 0) {
                        ++taps;   // two samples on the same spot: the old node drew nothing, the new one a dot
                        continue;
                    }
                    ++strokes;
                    oldPrims += reference.primitiveCount();
                    oldPoints += reference.pointCount();
                    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
                    for (const jitnodes::Geometry* g : {&reference, made.get()}) {
                        for (std::uint32_t i = 0; i < g->pointCount(); ++i) {
                            x0 = std::min(x0, double(g->x()[i]));
                            y0 = std::min(y0, double(g->y()[i]));
                            x1 = std::max(x1, double(g->x()[i]));
                            y1 = std::max(y1, double(g->y()[i]));
                        }
                    }
                    x0 -= 5.0;
                    y0 -= 5.0;
                    const int w = int((x1 - x0 + 5.0) * kStrokeScale) + 1, h = int((y1 - y0 + 5.0) * kStrokeScale) + 1;
                    const curvytest::CoverageDifference diff = curvytest::CoverageMask::compare(curvytest::CoverageMask(reference, w, h, kStrokeScale, x0, y0),
                                                                                                curvytest::CoverageMask(*made, w, h, kStrokeScale, x0, y0));
                    worst = std::max(worst, diff.maxDistance);
                    oldArea += diff.areaA;
                    newArea += diff.areaB;
                }
            }
            walk(ref);
        }
    };
    walk(curvy::kNoNode);

    std::printf("perf2: %zu strokes (+%zu taps); old hull union %zu prims / %zu points, new node %zu prims / %zu points; area %.1f vs %.1f; worst boundary distance %.3f units\n",
                strokes, taps, oldPrims, oldPoints, newPrims, newPoints, oldArea, newArea, worst);
    EXPECT_EQ(strokes + taps, 23u);
    EXPECT_EQ(taps, 1u);
    EXPECT_EQ(newPrims, 23u) << "one closed cubic outline per stroke";
    EXPECT_LT(worst, 4.0) << "measured 2.83 (5.04 before the outline was fitted forward), at the thin tip of one stroke where the fitted trajectory smooths the raw samples' kink; the old skipping patch was 4.21";
    EXPECT_LT(std::abs(oldArea - newArea) / oldArea, 0.02);
    EXPECT_LT(newPoints, 4000u) << "3732 measured (2454 with a fixed outline tolerance, which let thin light-pressure stretches drop out); 4818 before the tolerance tuning, 67886 before the redesign";
    EXPECT_EQ(document.artwork()->shapes().size(), 23u);
}

TEST_F(BrushCompare, perf2PointsAndErrorForTheTwoTolerances) {
    struct Setting {
        float trajectory, outline;
    };
    const Setting settings[] = {{1.0f, 0.25f}, {1.5f, 0.25f}, {2.0f, 0.25f}, {1.0f, 0.4f}, {1.0f, 0.6f}, {1.5f, 0.4f}, {2.0f, 0.5f}, {2.0f, 0.6f}};
    for (const Setting& s : settings) {
        curvy::SketchDocument document;
        ASSERT_TRUE(document.load(sample("perf2.curvy"))) << document.lastError();
        double worst = 0.0, oldArea = 0.0, newArea = 0.0;
        std::size_t points = 0, strokeIndex = 0;
        std::function<void(const curvy::NodeRef&)> walk = [&](const curvy::NodeRef& parent) {
            for (const curvy::NodeRef& ref : document.childrenOf(parent)) {
                if (auto* object = dynamic_cast<curvy::ObjectNode*>(&document.node(ref))) {
                    jitnodes::Network& net = object->network();
                    for (const jitnodes::NodeId id : net.nodeIds()) {
                        jitnodes::Node& node = net.node(id);
                        if (node.typeName() != "calligraphy") {
                            continue;
                        }
                        node.setFloat("trajectoryTolerance", s.trajectory);
                        node.setFloat("outlineTolerance", s.outline);
                        OldCalligraphy old(jitnodes::NibBrush::oval(node.getFloat("width"), node.getFloat("angle"), node.getFloat("roundness")));
                        old.add(*net.cook(net.inputOf(id, 0)));
                        const jitnodes::Geometry reference = old.geometry();
                        const jitnodes::GeometryHandle made = net.cook(id);
                        points += made->pointCount();
                        if (reference.primitiveCount() == 0) {
                            continue;
                        }
                        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
                        for (const jitnodes::Geometry* g : {&reference, made.get()}) {
                            for (std::uint32_t i = 0; i < g->pointCount(); ++i) {
                                x0 = std::min(x0, double(g->x()[i]));
                                y0 = std::min(y0, double(g->y()[i]));
                                x1 = std::max(x1, double(g->x()[i]));
                                y1 = std::max(y1, double(g->y()[i]));
                            }
                        }
                        x0 -= 5.0;
                        y0 -= 5.0;
                        const int w = int((x1 - x0 + 5.0) * kStrokeScale) + 1, h = int((y1 - y0 + 5.0) * kStrokeScale) + 1;
                        const curvytest::CoverageDifference diff = curvytest::CoverageMask::compare(
                            curvytest::CoverageMask(reference, w, h, kStrokeScale, x0, y0), curvytest::CoverageMask(*made, w, h, kStrokeScale, x0, y0));
                        worst = std::max(worst, diff.maxDistance);
                        if (diff.maxDistance > 3.5) {
                            std::printf("  stroke %zu (%u old hulls, %u points out): distance %.2f at %.1f,%.1f\n", strokeIndex, reference.primitiveCount(),
                                        made->pointCount(), diff.maxDistance, diff.worstX + x0, diff.worstY + y0);
                        }
                        ++strokeIndex;
                        oldArea += diff.areaA;
                        newArea += diff.areaB;
                    }
                }
                walk(ref);
            }
        };
        walk(curvy::kNoNode);
        std::printf("tolerance trajectory %.2f outline %.2f: %zu points, worst boundary distance %.3f, area %+.2f%%\n", s.trajectory, s.outline, points,
                    worst, (newArea - oldArea) / oldArea * 100.0);
    }
}

// While a stroke is drawn the node is cooked on the samples so far; this measures how far the start of the fitted trajectory moves as samples are added.
TEST_F(BrushCompare, perf2StartOfTheTrajectoryHoldsStillWhileTheStrokeGrows) {
    curvy::SketchDocument document;
    ASSERT_TRUE(document.load(sample("perf2.curvy"))) << document.lastError();
    double worstOverall = 0.0;
    std::size_t strokes = 0, holds = 0, stillCount = 0;
    std::function<void(const curvy::NodeRef&)> walk = [&](const curvy::NodeRef& parent) {
        for (const curvy::NodeRef& ref : document.childrenOf(parent)) {
            if (auto* object = dynamic_cast<curvy::ObjectNode*>(&document.node(ref))) {
                jitnodes::Network& net = object->network();
                for (const jitnodes::NodeId id : net.nodeIds()) {
                    if (net.node(id).typeName() != "calligraphy") {
                        continue;
                    }
                    const jitnodes::GeometryHandle src = net.cook(net.inputOf(id, 0));
                    std::vector<jitnodes::CurveFit::Point> all;
                    for (std::uint32_t i = 0; i < src->pointCount(); ++i) {
                        all.push_back({src->x()[i], src->y()[i]});
                    }
                    if (all.size() < 40) {
                        continue;
                    }
                    jitnodes::TrajectoryParams params;
                    params.forward = true;
                    params.tolerance = net.node(id).getFloat("width") / 4.0;
                    // The first 40 units of the trajectory at every prefix, as a polyline, against the same stretch of the final trajectory.
                    auto head = [&](std::size_t count) {
                        std::vector<jitnodes::CurveFit::Point> prefix(all.begin(), all.begin() + count);
                        const jitnodes::Trajectory t = jitnodes::TrajectoryFit::fit(prefix, {}, params);
                        std::vector<jitnodes::CurveFit::Point> out;
                        double along = 0.0;
                        for (std::size_t i = 0; i < t.vertices.size() && along <= 40.0; ++i) {
                            out.push_back(t.vertices[i]);
                            if (i > 0) {
                                along += std::hypot(t.vertices[i].x - t.vertices[i - 1].x, t.vertices[i].y - t.vertices[i - 1].y);
                            }
                        }
                        return out;
                    };
                    const std::vector<jitnodes::CurveFit::Point> finalHead = head(all.size());
                    auto distanceToFinal = [&](const jitnodes::CurveFit::Point& p) {
                        double best = 1e18;
                        for (std::size_t i = 0; i + 1 < finalHead.size(); ++i) {
                            const double ax = finalHead[i].x, ay = finalHead[i].y, bx = finalHead[i + 1].x - ax, by = finalHead[i + 1].y - ay;
                            const double len2 = bx * bx + by * by;
                            const double t = len2 > 0.0 ? std::clamp(((p.x - ax) * bx + (p.y - ay) * by) / len2, 0.0, 1.0) : 0.0;
                            best = std::min(best, std::hypot(p.x - (ax + bx * t), p.y - (ay + by * t)));
                        }
                        return best;
                    };
                    double worst = 0.0;
                    std::size_t worstAt = 0;
                    for (std::size_t count = 30; count < all.size(); count += 3) {
                        for (const jitnodes::CurveFit::Point& p : head(count)) {
                            const double d = distanceToFinal(p);
                            if (d > worst) {
                                worst = d;
                                worstAt = count;
                            }
                        }
                    }
                    std::printf("  stroke %zu: %zu samples, start of the trajectory moved up to %.2f units (at %zu samples)\n", strokes, all.size(), worst,
                                worstAt);
                    worstOverall = std::max(worstOverall, worst);
                    ++holds;
                    stillCount += worst < 0.01 ? 1 : 0;
                    ++strokes;
                }
            }
            walk(ref);
        }
    };
    walk(curvy::kNoNode);
    std::printf("perf2: worst movement of a stroke's first 40 units while it grows %.2f units\n", worstOverall);
    EXPECT_EQ(holds, 19u);
    EXPECT_GE(stillCount, 17u) << "the start of 18 of the 19 strokes does not move at all; the fast U-turn of stroke 9 moves 6.5 while its first curve is the live tip (was 9 strokes, up to 8.1)";
    EXPECT_LT(worstOverall, 7.0);
}

// The same movement measured on what the node draws: the outline of the prefix within 30 units of the stroke's first sample, against the final
// outline.
TEST_P(BrushCompareCurve, perf2StartOfTheOutlineHoldsStillWhileTheStrokeGrows) {
    curvy::SketchDocument document;
    ASSERT_TRUE(document.load(sample("perf2.curvy"))) << document.lastError();
    double worstOverall = 0.0;
    std::size_t strokes = 0, still = 0;
    std::function<void(const curvy::NodeRef&)> walk = [&](const curvy::NodeRef& parent) {
        for (const curvy::NodeRef& ref : document.childrenOf(parent)) {
            if (auto* object = dynamic_cast<curvy::ObjectNode*>(&document.node(ref))) {
                jitnodes::Network& net = object->network();
                for (const jitnodes::NodeId id : net.nodeIds()) {
                    const jitnodes::Node& original = net.node(id);
                    if (original.typeName() != "calligraphy") {
                        continue;
                    }
                    const jitnodes::GeometryHandle src = net.cook(net.inputOf(id, 0));
                    if (src->pointCount() < 40) {
                        continue;
                    }
                    const jitnodes::AlignedArray<float>* w = src->findPointAttrib("w");
                    auto outlineOf = [&](std::uint32_t count) {
                        auto source = std::make_shared<jitnodes::Geometry>();
                        source->resizePoints(count);
                        float* pressure = w != nullptr ? source->attrib(jitnodes::AttribClass::point, "w").floats().data() : nullptr;
                        for (std::uint32_t i = 0; i < count; ++i) {
                            source->x()[i] = src->x()[i];
                            source->y()[i] = src->y()[i];
                            if (pressure != nullptr) {
                                pressure[i] = (*w)[i];
                            }
                        }
                        jitnodes::Primitive prim;
                        prim.start = 0;
                        prim.count = count;
                        source->addShapePrimitive(prim, "s");
                        jitnodes::Network scratch(1);
                        const jitnodes::NodeId s = scratch.addNode("geometry");
                        scratch.node(s).setGeometryParam("geometry", source);
                        const jitnodes::NodeId pen = scratch.addNode("calligraphy");
                        scratch.connect(s, pen);
                        scratch.node(pen).setFloat("width", original.getFloat("width"));
                        scratch.node(pen).setFloat("angle", original.getFloat("angle"));
                        scratch.node(pen).setFloat("roundness", original.getFloat("roundness"));
                        const jitnodes::GeometryHandle out = scratch.cook(pen);
                        std::vector<BLPoint> flat;
                        for (const jitnodes::Primitive& p : out->primitives()) {
                            for (std::uint32_t k = 0; k + 3 <= p.count + 0 && k < p.count; k += 3) {
                                std::uint32_t idx[4];
                                for (int j = 0; j < 4; ++j) {
                                    idx[j] = p.start + (k + j) % p.count;
                                }
                                for (int step = 0; step < 12; ++step) {
                                    const double t = step / 12.0, u = 1.0 - t;
                                    flat.push_back(BLPoint(u * u * u * out->x()[idx[0]] + 3 * u * u * t * out->x()[idx[1]] + 3 * u * t * t * out->x()[idx[2]] + t * t * t * out->x()[idx[3]],
                                                           u * u * u * out->y()[idx[0]] + 3 * u * u * t * out->y()[idx[1]] + 3 * u * t * t * out->y()[idx[2]] + t * t * t * out->y()[idx[3]]));
                                }
                            }
                        }
                        return flat;
                    };
                    const std::vector<BLPoint> finalOutline = outlineOf(src->pointCount());
                    const double sx = src->x()[0], sy = src->y()[0];
                    auto distanceToFinal = [&](const BLPoint& p) {
                        double best = 1e18;
                        for (std::size_t i = 0; i < finalOutline.size(); ++i) {
                            // To the segment, not just the flattened point: long cubics leave gaps between those.
                            const BLPoint& a = finalOutline[i];
                            const BLPoint& b = finalOutline[(i + 1) % finalOutline.size()];
                            const double bx = b.x - a.x, by = b.y - a.y, len2 = bx * bx + by * by;
                            const double t = len2 > 0.0 ? std::clamp(((p.x - a.x) * bx + (p.y - a.y) * by) / len2, 0.0, 1.0) : 0.0;
                            best = std::min(best, std::hypot(p.x - (a.x + bx * t), p.y - (a.y + by * t)));
                        }
                        return best;
                    };
                    double worst = 0.0;
                    std::uint32_t worstAt = 0;
                    for (std::uint32_t count = 30; count + 3 < src->pointCount(); count += 3) {
                        for (const BLPoint& p : outlineOf(count)) {
                            if (std::hypot(p.x - sx, p.y - sy) > 30.0) {
                                continue;
                            }
                            const double d = distanceToFinal(p);
                            if (d > worst) {
                                worst = d;
                                worstAt = count;
                            }
                        }
                    }
                    std::printf("  stroke %zu: %u samples, outline near the start moved up to %.2f units (at %u samples)\n", strokes, src->pointCount(), worst, worstAt);
                    worstOverall = std::max(worstOverall, worst);
                    still += worst < 0.5 ? 1 : 0;
                    ++strokes;
                }
            }
            walk(ref);
        }
    };
    walk(curvy::kNoNode);
    std::printf("perf2: worst movement of the outline within 30 units of a stroke's start %.2f units; %zu of %zu strokes under 0.5\n", worstOverall, still,
                strokes);
    EXPECT_EQ(strokes, 19u);
    // Since the Paintbrush draws a proxy while the pen is down the node only runs on release, so this stability is no longer needed. Measured
    // 19 of 19 under 0.5 with either curve (worst 0.43 embedded, 0.23 shipped). Kept to notice a gross change.
    EXPECT_GE(still, 18u);
    EXPECT_LT(worstOverall, 1.0);
}

TEST_F(BrushCompare, snapshotOfTheWorstSpotsAtTwoOutlineTolerances) {
    const char* dir = std::getenv("CURVY_SNAPSHOT_DIR");
    if (dir == nullptr) {
        GTEST_SKIP() << "set CURVY_SNAPSHOT_DIR to write the pictures";
    }
    // Strokes 3 and 12 of perf2 at the spots where the looser outline tolerance moves the boundary most, zoomed: red is filled only by the new
    // node, blue only by the old hull union, black by both.
    struct Spot {
        std::size_t stroke;
        double x, y;
    };
    const Spot spots[] = {{3, 288.3, 493.1}, {12, 647.3, 337.1}};
    const float outlines[] = {0.5f, 0.6f};
    for (const float outline : outlines) {
        curvy::SketchDocument document;
        ASSERT_TRUE(document.load(sample("perf2.curvy"))) << document.lastError();
        std::size_t index = 0;
        std::function<void(const curvy::NodeRef&)> walk = [&](const curvy::NodeRef& parent) {
            for (const curvy::NodeRef& ref : document.childrenOf(parent)) {
                if (auto* object = dynamic_cast<curvy::ObjectNode*>(&document.node(ref))) {
                    jitnodes::Network& net = object->network();
                    for (const jitnodes::NodeId id : net.nodeIds()) {
                        jitnodes::Node& node = net.node(id);
                        if (node.typeName() != "calligraphy") {
                            continue;
                        }
                        node.setFloat("trajectoryTolerance", 2.0f);
                        node.setFloat("outlineTolerance", outline);
                        for (const Spot& spot : spots) {
                            if (spot.stroke != index) {
                                continue;
                            }
                            OldCalligraphy old(jitnodes::NibBrush::oval(node.getFloat("width"), node.getFloat("angle"), node.getFloat("roundness")));
                            old.add(*net.cook(net.inputOf(id, 0)));
                            const jitnodes::Geometry reference = old.geometry();
                            const jitnodes::GeometryHandle made = net.cook(id);
                            const int size = 480;
                            const double scale = 8.0, x0 = spot.x - size / scale / 2.0, y0 = spot.y - size / scale / 2.0;
                            const curvytest::CoverageMask a(*made, size, size, scale, x0, y0), b(reference, size, size, scale, x0, y0);
                            BLImage image(size, size, BL_FORMAT_PRGB32);
                            BLImageData data;
                            image.get_data(&data);
                            for (int y = 0; y < size; ++y) {
                                std::uint32_t* row = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
                                for (int x = 0; x < size; ++x) {
                                    const bool in = a.inside(x, y), was = b.inside(x, y);
                                    row[x] = in ? (was ? 0xFF000000u : 0xFFD02020u) : (was ? 0xFF2040FFu : 0xFFFFFFFFu);
                                }
                            }
                            char name[64];
                            std::snprintf(name, sizeof(name), "/stroke%zu_outline%.1f.png", spot.stroke, double(outline));
                            image.write_to_file((std::string(dir) + name).c_str());
                        }
                        ++index;
                    }
                }
                walk(ref);
            }
        };
        walk(curvy::kNoNode);
    }
}

namespace {

    jitnodes::Geometry brushedFigureOfEight(std::vector<BLPoint>& trajectory) {
        auto source = std::make_shared<jitnodes::Geometry>();
        const int n = 120;
        source->resizePoints(n + 1);
        float* t = source->attrib(jitnodes::AttribClass::point, "t").floats().data();
        for (int i = 0; i <= n; ++i) {
            const double a = 6.283185307179586 * i / n;
            const double x = 100.0 + 60.0 * std::sin(a), y = 100.0 + 40.0 * std::sin(2.0 * a);
            source->x()[i] = float(x);
            source->y()[i] = float(y);
            t[i] = float(i) * 0.01f;
            trajectory.push_back(BLPoint(x, y));
        }
        jitnodes::Primitive prim;
        prim.start = 0;
        prim.count = std::uint32_t(n + 1);
        source->addShapePrimitive(prim, "eight");

        jitnodes::Network net(1);
        const jitnodes::NodeId src = net.addNode("geometry");
        net.node(src).setGeometryParam("geometry", source);
        const jitnodes::NodeId pen = net.addNode("calligraphy");
        net.connect(src, pen);
        net.node(pen).setFloat("width", 8.0f);
        net.node(pen).setFloat("roundness", 100.0f);
        jitnodes::Geometry out = *net.cook(pen);
        for (std::size_t i = 0; i < out.primitiveCount(); ++i) {
            out.attrib(jitnodes::AttribClass::primitive, "fill.a", jitnodes::AttribType::float32).floats()[i] = 1.0f;
        }
        return out;
    }

}

TEST(BrushedOutline, aFigureOfEightIsHitAlongItsWholePathAndNotOutsideIt) {
    std::vector<BLPoint> path;
    const jitnodes::Geometry g = brushedFigureOfEight(path);
    ASSERT_GE(g.primitiveCount(), 1u);
    const curvy::ShapeGeometry shapes(g);
    for (const BLPoint& p : path) {
        EXPECT_TRUE(shapes.hitAt(float(p.x), float(p.y), 1.0f).has_value()) << p.x << "," << p.y;
    }
    EXPECT_FALSE(shapes.hitAt(100.0f, 100.0f + 60.0f, 1.0f).has_value());
    EXPECT_FALSE(shapes.hitAt(10.0f, 10.0f, 1.0f).has_value());
}

TEST(BrushedOutline, aMarqueeTakesTheBrushedFigureOfEightByItsOutline) {
    std::vector<BLPoint> path;
    const jitnodes::Geometry g = brushedFigureOfEight(path);
    const curvy::ShapeGeometry shapes(g);
    EXPECT_EQ(shapes.keysInRegion(curvy::ShapeGeometry::rectRegion(0, 0, 200, 200), curvy::RegionMode::Inside).size(), 1u);
    EXPECT_EQ(shapes.keysInRegion(curvy::ShapeGeometry::rectRegion(0, 0, 100, 200), curvy::RegionMode::Inside).size(), 0u) << "half of it is outside";
    EXPECT_EQ(shapes.keysInRegion(curvy::ShapeGeometry::rectRegion(0, 0, 100, 200), curvy::RegionMode::Touches).size(), 1u);
    EXPECT_EQ(shapes.keysInRegion(curvy::ShapeGeometry::rectRegion(95, 95, 105, 105), curvy::RegionMode::Touches).size(), 1u) << "the crossing";
    EXPECT_EQ(shapes.keysInRegion(curvy::ShapeGeometry::rectRegion(0, 0, 20, 20), curvy::RegionMode::Touches).size(), 0u);
}

TEST_F(BrushCompare, perf2MarqueeAndHitTestTimeOnTheNewOutlines) {
    curvy::SketchDocument document;
    ASSERT_TRUE(document.load(sample("perf2.curvy"))) << document.lastError();
    const jitnodes::GeometryHandle artwork = document.artwork();
    const curvy::ShapeGeometry shapes(*artwork);
    const auto region = curvy::ShapeGeometry::rectRegion(0, 0, document.pageWidth(), document.pageHeight());
    const auto start = std::chrono::steady_clock::now();
    std::size_t inside = 0, touches = 0, hits = 0;
    for (int i = 0; i < 20; ++i) {
        inside = shapes.keysInRegion(region, curvy::RegionMode::Inside).size();
        touches = shapes.keysInRegion(region, curvy::RegionMode::Touches).size();
    }
    const auto mid = std::chrono::steady_clock::now();
    for (int y = 0; y < 50; ++y) {
        for (int x = 0; x < 50; ++x) {
            hits += shapes.hitAt(float(x) * document.pageWidth() / 50.0f, float(y) * document.pageHeight() / 50.0f, 1.0f).has_value() ? 1 : 0;
        }
    }
    const auto end = std::chrono::steady_clock::now();
    std::printf("perf2 marquee: inside %zu touches %zu, %.2f ms per pair; 2500 hit tests %.2f ms (%zu hits)\n", inside, touches,
                std::chrono::duration<double, std::milli>(mid - start).count() / 20.0, std::chrono::duration<double, std::milli>(end - mid).count(), hits);
    EXPECT_EQ(inside, 22u) << "one of the 23 strokes lies off the page";
    EXPECT_EQ(touches, 22u);
    EXPECT_EQ(shapes.keysInRegion(curvy::ShapeGeometry::rectRegion(-500, -500, 3000, 3000), curvy::RegionMode::Inside).size(), 23u);
}
