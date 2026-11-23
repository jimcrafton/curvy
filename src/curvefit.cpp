#include "curvy/curvefit.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace curvy {

    namespace {
        constexpr double kPi = 3.141592653589793;

        struct Vec {
            double x = 0.0, y = 0.0;
        };
        Vec operator+(const Vec& a, const Vec& b) { return Vec{a.x + b.x, a.y + b.y}; }
        Vec operator-(const Vec& a, const Vec& b) { return Vec{a.x - b.x, a.y - b.y}; }
        Vec operator*(const Vec& a, double s) { return Vec{a.x * s, a.y * s}; }
        double dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y; }
        double length(const Vec& a) { return std::sqrt(dot(a, a)); }
        Vec unit(const Vec& a) {
            const double l = length(a);
            return l > 1e-12 ? a * (1.0 / l) : Vec{0.0, 0.0};
        }

        using Bezier = std::array<Vec, 4>;

        Vec bezierAt(const Bezier& b, double t) {
            const double s = 1.0 - t;
            return b[0] * (s * s * s) + b[1] * (3.0 * s * s * t) + b[2] * (3.0 * s * t * t) + b[3] * (t * t * t);
        }
        Vec bezierDerivative(const Bezier& b, double t) {
            const double s = 1.0 - t;
            return (b[1] - b[0]) * (3.0 * s * s) + (b[2] - b[1]) * (6.0 * s * t) + (b[3] - b[2]) * (3.0 * t * t);
        }
        Vec bezierSecond(const Bezier& b, double t) {
            return (b[2] - b[1] * 2.0 + b[0]) * (6.0 * (1.0 - t)) + (b[3] - b[2] * 2.0 + b[1]) * (6.0 * t);
        }

        std::vector<double> chordLength(const std::vector<Vec>& d, std::size_t first, std::size_t last) {
            std::vector<double> u(last - first + 1, 0.0);
            for (std::size_t i = first + 1; i <= last; ++i) {
                u[i - first] = u[i - first - 1] + length(d[i] - d[i - 1]);
            }
            const double total = u.back();
            for (double& value : u) {
                value = total > 0.0 ? value / total : 0.0;
            }
            return u;
        }

        // The cubic from d[first] to d[last] with the given end tangents whose handle lengths best fit the samples (least squares).
        Bezier generateBezier(const std::vector<Vec>& d, std::size_t first, std::size_t last, const std::vector<double>& u, const Vec& tangent1,
            const Vec& tangent2) {
            const std::size_t count = last - first + 1;
            double c00 = 0.0, c01 = 0.0, c11 = 0.0, x0 = 0.0, x1 = 0.0;
            for (std::size_t i = 0; i < count; ++i) {
                const double t = u[i], s = 1.0 - t;
                const double b0 = s * s * s, b1 = 3.0 * t * s * s, b2 = 3.0 * t * t * s, b3 = t * t * t;
                const Vec a0 = tangent1 * b1, a1 = tangent2 * b2;
                c00 += dot(a0, a0);
                c01 += dot(a0, a1);
                c11 += dot(a1, a1);
                const Vec tmp = d[first + i] - (d[first] * (b0 + b1) + d[last] * (b2 + b3));
                x0 += dot(a0, tmp);
                x1 += dot(a1, tmp);
            }
            const double det = c00 * c11 - c01 * c01;
            const double alphaLeft = det == 0.0 ? 0.0 : (x0 * c11 - x1 * c01) / det;
            const double alphaRight = det == 0.0 ? 0.0 : (c00 * x1 - c01 * x0) / det;
            const double segment = length(d[last] - d[first]);
            const double epsilon = 1e-6 * segment;
            Bezier out;
            out[0] = d[first];
            out[3] = d[last];
            // A handle longer than its chord swings the curve out past its end and back (a small hook at a corner): treat that, like a negative
            // length, as a failed fit and use the usual third of the chord.
            if (alphaLeft < epsilon || alphaRight < epsilon || alphaLeft > segment || alphaRight > segment) {
                out[1] = d[first] + tangent1 * (segment / 3.0);
                out[2] = d[last] + tangent2 * (segment / 3.0);
            } else {
                out[1] = d[first] + tangent1 * alphaLeft;
                out[2] = d[last] + tangent2 * alphaRight;
            }
            return out;
        }

        // The largest squared distance from a sample to the curve, and which sample it is.
        double maxError(const std::vector<Vec>& d, std::size_t first, std::size_t last, const Bezier& b, const std::vector<double>& u, std::size_t& split) {
            double worst = 0.0;
            split = (last - first + 1) / 2 + first;
            for (std::size_t i = first + 1; i < last; ++i) {
                const Vec diff = bezierAt(b, u[i - first]) - d[i];
                const double distance = dot(diff, diff);
                if (distance >= worst) {
                    worst = distance;
                    split = i;
                }
            }
            return worst;
        }

        // One Newton-Raphson step moving each parameter toward the closest point of the curve.
        std::vector<double> reparameterize(const std::vector<Vec>& d, std::size_t first, const std::vector<double>& u, const Bezier& b) {
            std::vector<double> better(u.size());
            for (std::size_t i = 0; i < u.size(); ++i) {
                const Vec diff = bezierAt(b, u[i]) - d[first + i];
                const Vec d1 = bezierDerivative(b, u[i]), d2 = bezierSecond(b, u[i]);
                const double numerator = dot(diff, d1);
                const double denominator = dot(d1, d1) + dot(diff, d2);
                better[i] = denominator == 0.0 ? u[i] : std::max(0.0, std::min(1.0, u[i] - numerator / denominator));
            }
            return better;
        }

        // The direction in which the polyline leaves d[from] toward d[toward]: the principal axis of the samples within a few tolerances of the
        // end (a least-squares line), pointing along the stroke.
        Vec endTangent(const std::vector<Vec>& d, std::size_t from, std::size_t toward, double tolerance) {
            const bool forward = toward > from;
            const std::size_t span = forward ? toward - from : from - toward;
            const std::size_t cap = std::max<std::size_t>(2, span / 3);
            std::vector<Vec> near;
            near.push_back(d[from]);
            for (std::size_t k = 1; k <= cap; ++k) {
                const Vec p = forward ? d[from + k] : d[from - k];
                near.push_back(p);
                if (length(p - d[from]) > 6.0 * tolerance && near.size() >= 4) {
                    break;
                }
            }
            Vec mean{0.0, 0.0};
            for (const Vec& p : near) {
                mean = mean + p;
            }
            mean = mean * (1.0 / double(near.size()));
            double sxx = 0.0, sxy = 0.0, syy = 0.0;
            for (const Vec& p : near) {
                const Vec q = p - mean;
                sxx += q.x * q.x;
                sxy += q.x * q.y;
                syy += q.y * q.y;
            }
            const double angle = 0.5 * std::atan2(2.0 * sxy, sxx - syy);
            const Vec axis{std::cos(angle), std::sin(angle)};
            const Vec along = near.back() - d[from];
            return dot(axis, along) >= 0.0 ? axis : axis * -1.0;
        }

        // Of the samples within `reach` of d[around], the one farthest from the straight line between the samples `reach` before and after: the
        // tip of the turn, even when smoothing has rounded the corner a little.
        std::size_t apexNear(const std::vector<Vec>& d, std::size_t around, std::size_t reach) {
            const std::size_t from = around > reach ? around - reach : 0;
            const std::size_t to = std::min(d.size() - 1, around + reach);
            const Vec a = d[from], b = d[to];
            const Vec ab = b - a;
            const double abLength = length(ab);
            std::size_t best = around;
            double bestDistance = -1.0;
            for (std::size_t i = from; i <= to; ++i) {
                const Vec ap = d[i] - a;
                const double distance = abLength > 1e-12 ? std::fabs(ap.x * ab.y - ap.y * ab.x) / abLength : length(ap);
                if (distance > bestDistance) {
                    bestDistance = distance;
                    best = i;
                }
            }
            return best;
        }

        void fitCubic(const std::vector<Vec>& d, std::size_t first, std::size_t last, const Vec& tangent1, const Vec& tangent2, double errorSquared,
            std::vector<Bezier>& out, int depth) {
            if (last - first == 1) {
                const double dist = length(d[last] - d[first]) / 3.0;
                out.push_back({d[first], d[first] + tangent1 * dist, d[last] + tangent2 * dist, d[last]});
                return;
            }
            std::vector<double> u = chordLength(d, first, last);
            Bezier b = generateBezier(d, first, last, u, tangent1, tangent2);
            std::size_t split = 0;
            double error = maxError(d, first, last, b, u, split);
            if (error < errorSquared) {
                out.push_back(b);
                return;
            }
            if (error < errorSquared * 16.0) {   // close: a few refinements of the parameters may be enough
                for (int pass = 0; pass < 4; ++pass) {
                    u = reparameterize(d, first, u, b);
                    b = generateBezier(d, first, last, u, tangent1, tangent2);
                    error = maxError(d, first, last, b, u, split);
                    if (error < errorSquared) {
                        out.push_back(b);
                        return;
                    }
                }
            }
            if (depth > 40 || split <= first || split >= last) {
                out.push_back(b);
                return;
            }
            // Split where the fit is worst, with one smooth tangent at the join.
            const Vec center = unit(d[split - 1] - d[split + 1]);
            fitCubic(d, first, split, tangent1, center, errorSquared, out, depth + 1);
            fitCubic(d, split, last, center * -1.0, tangent2, errorSquared, out, depth + 1);
        }

        CurveFit::Anchor anchorAt(const Vec& v) {
            CurveFit::Anchor a;
            a.point = BLPoint(v.x, v.y);
            return a;
        }
    }

    std::vector<CurveFit::Anchor> CurveFit::fit(const std::vector<BLPoint>& points, double tolerance) {
        std::vector<Vec> d;
        for (const BLPoint& p : points) {
            const Vec v{p.x, p.y};
            if (d.empty() || length(v - d.back()) > 1e-9) {
                d.push_back(v);
            }
        }
        std::vector<Anchor> anchors;
        if (d.size() < 3) {
            for (const Vec& v : d) {
                anchors.push_back(anchorAt(v));
            }
            return anchors;
        }

        // Sharp corners: where the direction coming in and the direction going out (a few samples either side) differ by 60 degrees or more,
        // and nowhere nearer a sharper one, the line is cut and each part fitted on its own.
        const std::size_t span = 4;
        std::vector<std::size_t> cuts;
        cuts.push_back(0);
        if (d.size() > 2 * span + 1) {
            double bestTurn = 0.0;
            std::size_t bestAt = 0;
            for (std::size_t i = span; i + span < d.size(); ++i) {
                const Vec in = unit(d[i] - d[i - span]), out = unit(d[i + span] - d[i]);
                const double turn = std::acos(std::max(-1.0, std::min(1.0, dot(in, out))));
                const bool corner = turn >= kPi / 3.0;
                if (corner && turn > bestTurn) {
                    bestTurn = turn;
                    bestAt = i;
                }
                if (!corner && bestAt != 0) {   // the run of corner-like samples ended: keep its apex
                    const std::size_t apex = apexNear(d, bestAt, span);
                    if (apex > cuts.back() + span) {
                        cuts.push_back(apex);
                    }
                    bestTurn = 0.0;
                    bestAt = 0;
                }
            }
            if (bestAt != 0 && bestAt + span < d.size()) {
                const std::size_t apex = apexNear(d, bestAt, span);
                if (apex > cuts.back() + span) {
                    cuts.push_back(apex);
                }
            }
        }
        cuts.push_back(d.size() - 1);

        const double errorSquared = tolerance * tolerance;
        anchors.push_back(anchorAt(d[cuts[0]]));
        for (std::size_t c = 0; c + 1 < cuts.size(); ++c) {
            const std::size_t first = cuts[c], last = cuts[c + 1];
            // End tangents come from a line fitted to the first (and last) few samples, so the jitter of a hand does not decide which way the
            // curve leaves its end.
            const Vec tangent1 = endTangent(d, first, last, tolerance);
            const Vec tangent2 = endTangent(d, last, first, tolerance);
            std::vector<Bezier> curves;
            fitCubic(d, first, last, tangent1, tangent2, errorSquared, curves, 0);
            for (const Bezier& b : curves) {
                anchors.back().out = BLPoint(b[1].x, b[1].y);
                anchors.back().hasOut = true;
                Anchor next = anchorAt(b[3]);
                next.in = BLPoint(b[2].x, b[2].y);
                next.hasIn = true;
                anchors.push_back(next);
            }
        }
        return anchors;
    }

    std::vector<BLPoint> CurveFit::smooth(const std::vector<BLPoint>& points, int passes) {
        std::vector<BLPoint> current = points;
        for (int pass = 0; pass < passes && current.size() > 2; ++pass) {
            std::vector<BLPoint> next = current;
            for (std::size_t i = 1; i + 1 < current.size(); ++i) {
                next[i] = BLPoint((current[i - 1].x + 2.0 * current[i].x + current[i + 1].x) / 4.0,
                    (current[i - 1].y + 2.0 * current[i].y + current[i + 1].y) / 4.0);
            }
            current = next;
        }
        return current;
    }

    std::vector<BLPoint> CurveFit::controlPoints(const std::vector<Anchor>& anchors) {
        std::vector<BLPoint> points;
        if (anchors.empty()) {
            return points;
        }
        points.push_back(anchors[0].point);
        for (std::size_t i = 1; i < anchors.size(); ++i) {
            const Anchor& from = anchors[i - 1];
            const Anchor& to = anchors[i];
            points.push_back(from.hasOut ? from.out : from.point);
            points.push_back(to.hasIn ? to.in : to.point);
            points.push_back(to.point);
        }
        return points;
    }

}
