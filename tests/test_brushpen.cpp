#include "coveragecompare.h"

#include <jitnodes/geo/nibBrush.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

// Pen-like strokes (pressure ramps, a light touch, fast and slow movement, a scribble, a noisy pen) through the calligraphy node, measured
// against the exact union of per-step hulls: how many points it costs and how far the outline strays. No GUI: the synthetic pen of
// tests/gui/curvyPen.py only delivers the same samples through the window.
namespace {

    struct Sample {
        double x, y, w;
    };

    class Noise {
    public:
        double next() {
            state_ = state_ * 6364136223846793005ull + 1442695040888963407ull;
            return double((state_ >> 33) & 0xFFFFFF) / double(0x1000000) - 0.5;
        }

    private:
        std::uint64_t state_ = 12345;
    };

    jitnodes::Geometry strokeOf(const std::vector<Sample>& samples) {
        jitnodes::Geometry g;
        g.resizePoints(samples.size());
        for (std::size_t i = 0; i < samples.size(); ++i) {
            g.x()[i] = float(samples[i].x);
            g.y()[i] = float(samples[i].y);
            g.pointAttrib("w")[i] = float(samples[i].w);
        }
        jitnodes::Primitive prim;
        prim.start = 0;
        prim.count = std::uint32_t(samples.size());
        g.addPrimitive(prim);
        return g;
    }

    std::vector<Sample> along(const std::function<void(double, double&, double&)>& path, double length, double spacing, const std::function<double(double)>& pressure,
                              double jitter = 0.0, double pressureNoise = 0.0) {
        Noise noise;
        std::vector<Sample> out;
        const int n = std::max(2, int(length / spacing));
        for (int i = 0; i <= n; ++i) {
            const double t = double(i) / n;
            double x = 0.0, y = 0.0;
            path(t, x, y);
            const double p = std::clamp(pressure(t) + pressureNoise * noise.next(), 0.05, 1.0);
            out.push_back({x + jitter * noise.next(), y + jitter * noise.next(), p});
        }
        return out;
    }

    struct Result {
        std::size_t points = 0, prims = 0;
        double worst = 0.0, areaRatio = 0.0, wx = 0.0, wy = 0.0;
    };

    class BrushPen : public ::testing::Test {
    protected:
        static jitnodes::Geometry reference(const jitnodes::Geometry& src, const jitnodes::NibBrush& nib) {
            jitnodes::Geometry out;
            std::vector<std::pair<float, float>> pts;
            std::vector<jitnodes::Primitive> prims;
            const jitnodes::AlignedArray<float>& w = *src.findPointAttrib("w");
            for (std::uint32_t k = 0; k + 1 < src.pointCount(); ++k) {
                const double sa = std::max(double(w[k]), 0.02), sb = std::max(double(w[k + 1]), 0.02);
                if (std::hypot(double(src.x()[k + 1] - src.x()[k]), double(src.y()[k + 1] - src.y()[k])) < 0.05) {
                    continue;
                }
                std::vector<std::pair<double, double>> both;
                for (const jitnodes::CurveFit::Point& c : nib.corners) {
                    both.push_back({c.x * sa + src.x()[k], c.y * sa + src.y()[k]});
                    both.push_back({c.x * sb + src.x()[k + 1], c.y * sb + src.y()[k + 1]});
                }
                std::sort(both.begin(), both.end());
                std::vector<std::pair<double, double>> hull(both.size() * 2);
                std::size_t m = 0;
                auto cross = [](const std::pair<double, double>& o, const std::pair<double, double>& a, const std::pair<double, double>& b) {
                    return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
                };
                for (std::size_t i = 0; i < both.size(); ++i) {
                    while (m >= 2 && cross(hull[m - 2], hull[m - 1], both[i]) <= 0.0) {
                        --m;
                    }
                    hull[m++] = both[i];
                }
                for (std::size_t i = both.size() - 1, t = m + 1; i > 0; --i) {
                    while (m >= t && cross(hull[m - 2], hull[m - 1], both[i - 1]) <= 0.0) {
                        --m;
                    }
                    hull[m++] = both[i - 1];
                }
                hull.resize(m > 1 ? m - 1 : m);
                if (hull.size() < 3) {
                    continue;
                }
                jitnodes::Primitive made;
                made.start = std::uint32_t(pts.size());
                made.count = std::uint32_t(hull.size());
                made.closed = true;
                for (const auto& p : hull) {
                    pts.push_back({float(p.first), float(p.second)});
                }
                prims.push_back(made);
            }
            out.resizePoints(pts.size());
            for (std::size_t i = 0; i < pts.size(); ++i) {
                out.x()[i] = pts[i].first;
                out.y()[i] = pts[i].second;
            }
            for (const jitnodes::Primitive& p : prims) {
                out.addPrimitive(p);
            }
            return out;
        }

        static Result measure(const std::vector<Sample>& samples, double width = 8.0, double angle = 45.0, double roundness = 25.0, double trajectoryTolerance = 0.0,
                              double outlineTolerance = 0.0) {
            const jitnodes::Geometry src = strokeOf(samples);
            jitnodes::Network net(1);
            const jitnodes::NodeId source = net.addNode("geometry");
            net.node(source).setGeometryParam("geometry", std::make_shared<jitnodes::Geometry>(src));
            const jitnodes::NodeId brush = net.addNode("calligraphy");
            net.node(brush).setFloat("width", float(width));
            net.node(brush).setFloat("angle", float(angle));
            net.node(brush).setFloat("roundness", float(roundness));
            net.node(brush).setFloat("trajectoryTolerance", float(trajectoryTolerance));
            net.node(brush).setFloat("outlineTolerance", float(outlineTolerance));
            net.connect(source, brush);
            const jitnodes::GeometryHandle made = net.cook(brush);
            const jitnodes::Geometry ref = reference(src, jitnodes::NibBrush::oval(width, angle, roundness));
            double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
            for (const jitnodes::Geometry* g : {&ref, made.get()}) {
                for (std::uint32_t i = 0; i < g->pointCount(); ++i) {
                    x0 = std::min(x0, double(g->x()[i]));
                    y0 = std::min(y0, double(g->y()[i]));
                    x1 = std::max(x1, double(g->x()[i]));
                    y1 = std::max(y1, double(g->y()[i]));
                }
            }
            x0 -= 5.0;
            y0 -= 5.0;
            const int w = int((x1 - x0 + 5.0) * 2.0) + 1, h = int((y1 - y0 + 5.0) * 2.0) + 1;
            const curvytest::CoverageDifference diff =
                curvytest::CoverageMask::compare(curvytest::CoverageMask(ref, w, h, 2.0, x0, y0), curvytest::CoverageMask(*made, w, h, 2.0, x0, y0));
            Result r;
            r.points = made->pointCount();
            r.prims = made->primitiveCount();
            r.worst = diff.maxDistance;
            r.wx = diff.worstX + x0;
            r.wy = diff.worstY + y0;
            r.areaRatio = diff.areaA > 0.0 ? diff.areaB / diff.areaA : 0.0;
            return r;
        }

        // Red: filled only by the node, blue: only by the hull union, black: both. 8 pixels to the unit around (cx, cy).
        static void snapshot(const std::vector<Sample>& samples, const std::string& file, double width, double angle, double roundness, double tolerance, double cx, double cy) {
            const jitnodes::Geometry src = strokeOf(samples);
            jitnodes::Network net(1);
            const jitnodes::NodeId source = net.addNode("geometry");
            net.node(source).setGeometryParam("geometry", std::make_shared<jitnodes::Geometry>(src));
            const jitnodes::NodeId brush = net.addNode("calligraphy");
            net.node(brush).setFloat("width", float(width));
            net.node(brush).setFloat("angle", float(angle));
            net.node(brush).setFloat("roundness", float(roundness));
            net.node(brush).setFloat("trajectoryTolerance", float(tolerance));
            net.connect(source, brush);
            const jitnodes::GeometryHandle made = net.cook(brush);
            const jitnodes::Geometry ref = reference(src, jitnodes::NibBrush::oval(width, angle, roundness));
            const int size = 640;
            const double scale = 5.0, x0 = cx - size / scale / 2.0, y0 = cy - size / scale / 2.0;
            const curvytest::CoverageMask a(*made, size, size, scale, x0, y0), b(ref, size, size, scale, x0, y0);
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
            image.write_to_file(file.c_str());
        }

        static void report(const char* name, std::size_t samples, const Result& r) {
            std::printf("pen %-28s %4zu samples -> %2zu prims, %4zu points, worst %.2f units at (%.0f, %.0f), area ratio %.3f\n", name, samples, r.prims, r.points, r.worst, r.wx, r.wy, r.areaRatio);
        }
    };

    const auto line = [](double t, double& x, double& y) {
        x = 50.0 + 400.0 * t;
        y = 100.0;
    };
    const auto wave = [](double t, double& x, double& y) {
        x = 50.0 + 400.0 * t;
        y = 100.0 + 40.0 * std::sin(t * 6.28318 * 2.0);
    };
    const auto scribble = [](double t, double& x, double& y) {
        const double a = t * 6.28318 * 3.0;
        x = 100.0 + 120.0 * t * 3.0 + 30.0 * std::cos(a * 1.0);
        y = 100.0 + 45.0 * std::sin(a * 1.5) + 20.0 * std::sin(a * 4.0);
    };

}

TEST_F(BrushPen, aPressureRampIsFollowedByTheOutline) {
    const auto samples = along(line, 400.0, 3.0, [](double t) { return 0.3 + 0.7 * t; });
    const Result r = measure(samples);
    report("pressure ramp", samples.size(), r);
    EXPECT_EQ(1u, r.prims);
    EXPECT_LT(r.points, 80u);
    EXPECT_LT(r.worst, 1.0);
    EXPECT_NEAR(1.0, r.areaRatio, 0.05);
}

TEST_F(BrushPen, aLightConstantTouchKeepsTheFloorWidth) {
    // A 0.8 unit wide hairline is below what the 2 px per unit mask resolves (its boundary pixels come and go), so only the area is compared.
    const auto samples = along(wave, 600.0, 3.0, [](double) { return 0.1; }, 0.2, 0.02);
    const Result r = measure(samples);
    report("light touch (0.1)", samples.size(), r);
    EXPECT_EQ(1u, r.prims);
    // Where the nib runs along its long axis the stroke is about 1 unit wide; the automatic outline tolerance follows the thinnest pressure so
    // the two borders do not fit into one (area 0.74 when it did not).
    EXPECT_NEAR(1.0, r.areaRatio, 0.05);
}

TEST_F(BrushPen, aSlowStrokeWithDenseSamples) {
    const auto samples = along(wave, 600.0, 0.8, [](double t) { return 0.55 + 0.35 * std::sin(t * 6.28318); }, 0.3, 0.03);
    const Result r = measure(samples);
    report("slow dense (0.8 u)", samples.size(), r);
    EXPECT_EQ(1u, r.prims);
    EXPECT_LT(r.points, 150u);
    // The steep stretch of the wave (nib parallel to the stroke, 1 to 1.5 units wide) dropped out with a fixed tolerance: 22.8 units of boundary missing.
    EXPECT_LT(r.worst, 2.5);
    EXPECT_NEAR(1.0, r.areaRatio, 0.15);
}

TEST_F(BrushPen, aFastStrokeWithSparseSamples) {
    const auto samples = along(wave, 600.0, 25.0, [](double t) { return 0.2 + 0.7 * t; });
    const Result r = measure(samples);
    report("fast sparse (25 u)", samples.size(), r);
    EXPECT_EQ(1u, r.prims);
    EXPECT_LT(r.worst, 4.0);
}

TEST_F(BrushPen, aScribbleWithChangingPressure) {
    const auto samples = along(scribble, 1400.0, 2.5, [](double t) { return 0.3 + 0.65 * std::fabs(std::sin(t * 9.0)); }, 0.3, 0.04);
    const Result r = measure(samples);
    report("scribble", samples.size(), r);
    EXPECT_EQ(1u, r.prims);
    EXPECT_LT(r.points, 700u);
    EXPECT_LT(r.worst, 5.5);
    EXPECT_NEAR(1.0, r.areaRatio, 0.05);
}

TEST_F(BrushPen, aWideNibOnTheScribble) {
    const auto samples = along(scribble, 1400.0, 2.5, [](double t) { return 0.3 + 0.65 * std::fabs(std::sin(t * 9.0)); }, 0.3, 0.04);
    const Result r = measure(samples, 24.0, 30.0, 40.0);
    report("scribble, nib 24", samples.size(), r);
    EXPECT_EQ(1u, r.prims);
    // The default trajectory tolerance (a quarter of the width, 6 here) is loose for a wide nib on a tight scribble: 9.9 units and 8.4 percent
    // of the area off; at tolerance 1 it is 3.2 and 1.4 percent for 10 percent more points (see the sweep test).
    EXPECT_LT(r.worst, 10.5);
    EXPECT_NEAR(1.0, r.areaRatio, 0.09);
}

TEST_F(BrushPen, sweepOfTheTrajectoryToleranceOnTheScribble) {
    const auto samples = along(scribble, 1400.0, 2.5, [](double t) { return 0.3 + 0.65 * std::fabs(std::sin(t * 9.0)); }, 0.3, 0.04);
    for (const double width : {8.0, 24.0}) {
        for (const double tolerance : {0.0, 0.5, 1.0, 2.0, 3.0}) {
            const Result r = measure(samples, width, 30.0, 40.0, tolerance);
            std::printf("sweep nib %2.0f trajectory tolerance %.1f (default %.1f): %4zu points, worst %.2f, area ratio %.3f\n", width, tolerance, width / 4.0, r.points,
                        r.worst, r.areaRatio);
        }
    }
}

TEST_F(BrushPen, sweepOfTheTrajectoryToleranceOnTheSlowWave) {
    const auto samples = along(wave, 600.0, 0.8, [](double t) { return 0.55 + 0.35 * std::sin(t * 6.28318); }, 0.3, 0.03);
    for (const double tolerance : {0.3, 0.5, 0.75, 1.0, 1.5, 2.0}) {
        const Result r = measure(samples, 8.0, 45.0, 25.0, tolerance);
        std::printf("wave sweep trajectory tolerance %.2f: %4zu points, worst %.2f at (%.0f, %.0f), area ratio %.3f\n", tolerance, r.points, r.worst, r.wx, r.wy, r.areaRatio);
        const char* dir = std::getenv("CURVY_SNAPSHOT_DIR");
        if (dir != nullptr && tolerance == 1.0) {
            snapshot(samples, std::string(dir) + "/wave_tol1.png", 8.0, 45.0, 25.0, tolerance, r.wx, r.wy);
        }
    }
}
