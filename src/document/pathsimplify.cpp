#include "curvy/document/pathsimplify.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace curvy {

    namespace {

        constexpr std::size_t kSamples = 8;       // of each segment
        constexpr double kKept = 0.95;            // of the tolerance: the curve is measured at samples and lies a little further off between them
        constexpr int kRounds = 5;
        constexpr double kHopeless = 6.0;         // tolerances off after the first round: more rounds do not help
        constexpr double kPi = 3.14159265358979323846;

        using Curve = std::array<BLPoint, 4>;

        BLPoint plus(const BLPoint& a, const BLPoint& b, double scale) { return BLPoint(a.x + b.x * scale, a.y + b.y * scale); }
        BLPoint minus(const BLPoint& a, const BLPoint& b) { return BLPoint(a.x - b.x, a.y - b.y); }
        double dot(const BLPoint& a, const BLPoint& b) { return a.x * b.x + a.y * b.y; }
        double size(const BLPoint& a) { return std::hypot(a.x, a.y); }

        BLPoint unit(const BLPoint& a) {
            const double length = size(a);
            return length > 1e-12 ? BLPoint(a.x / length, a.y / length) : BLPoint(0.0, 0.0);
        }

        std::array<double, 4> weights(double t) {
            const double u = 1.0 - t;
            return {u * u * u, 3.0 * u * u * t, 3.0 * u * t * t, t * t * t};
        }

        BLPoint pointOn(const Curve& c, double t) {
            const std::array<double, 4> w = weights(t);
            return BLPoint(w[0] * c[0].x + w[1] * c[1].x + w[2] * c[2].x + w[3] * c[3].x, w[0] * c[0].y + w[1] * c[1].y + w[2] * c[2].y + w[3] * c[3].y);
        }

        // The direction of travel at the start of a curve, and at its end.
        BLPoint leaving(const Curve& c) {
            for (int i = 1; i < 4; ++i) {
                if (const BLPoint way = minus(c[i], c[0]); size(way) > 1e-9) {
                    return unit(way);
                }
            }
            return BLPoint(0.0, 0.0);
        }

        BLPoint arriving(const Curve& c) {
            for (int i = 2; i >= 0; --i) {
                if (const BLPoint way = minus(c[3], c[i]); size(way) > 1e-9) {
                    return unit(way);
                }
            }
            return BLPoint(0.0, 0.0);
        }

        // One contour, measured in the space of the tolerance.
        class ContourFit {
        public:
            ContourFit(const PathContour& contour, const std::vector<bool>& removable, const SimplifyOptions& options)
                : contour_(contour), tolerance_(options.tolerance * kKept) {
                const std::size_t count = contour.anchors.size();
                const std::size_t segments = contour.segmentCount();
                for (std::size_t s = 0; s < segments; ++s) {
                    Curve curve;
                    contour.curve(s, curve.data());
                    for (BLPoint& point : curve) {
                        const auto [x, y] = options.space.apply(point.x, point.y);
                        point = BLPoint(x, y);
                    }
                    curves_.push_back(curve);
                    for (std::size_t i = 0; i < kSamples; ++i) {
                        samples_.push_back(pointOn(curve, double(i) / double(kSamples)));
                    }
                }
                samples_.push_back(curves_.back()[3]);
                const double limit = std::cos(std::clamp(options.cornerAngle, 0.0, 180.0) * kPi / 180.0);
                for (std::size_t i = 0; i < count; ++i) {
                    const bool end = !contour.closed && (i == 0 || i + 1 == count);
                    const BLPoint in = i > 0 ? arriving(curves_[i - 1]) : contour.closed ? arriving(curves_.back()) : BLPoint(0.0, 0.0);
                    const BLPoint out = i < segments ? leaving(curves_[i]) : BLPoint(0.0, 0.0);
                    const bool known = size(in) > 0.0 && size(out) > 0.0;
                    const bool corner = !end && known && dot(in, out) < limit - 1e-9;
                    // Where it stays as it is, each side keeps its own direction; elsewhere both sides share one.
                    const bool shared = !end && known && !corner && removable[i];
                    const BLPoint along = unit(plus(in, out, 1.0));
                    in_.push_back(shared && size(along) > 0.0 ? along : in);
                    out_.push_back(shared && size(along) > 0.0 ? along : out);
                    stays_.push_back(end || i == 0 || corner || !removable[i]);
                }
            }

            // The anchors that stay, with the curve after each where it was fitted again. The last is the end, or the first anchor of a closed one.
            std::vector<std::pair<std::size_t, std::optional<Curve>>> kept() const {
                const std::size_t segments = curves_.size();
                std::vector<std::pair<std::size_t, std::optional<Curve>>> kept;
                std::size_t from = 0;
                while (from < segments) {
                    std::size_t limit = from + 1;
                    while (limit < segments && !stays_[limit]) {
                        ++limit;
                    }
                    if (contour_.closed && from == 0 && limit == segments) {
                        --limit;   // a closed contour keeps two anchors
                    }
                    std::size_t reached = from + 1;
                    std::optional<Curve> curve;
                    const auto reach = [&](std::size_t to) {
                        std::optional<Curve> found = fit(from, to);
                        if (found) {
                            reached = to;
                            curve = found;
                        }
                        return found.has_value();
                    };
                    // Twice as far each time, then between the last that went and the first that did not.
                    std::size_t failed = limit + 1;
                    for (std::size_t step = 2; reached < limit; step *= 2) {
                        const std::size_t to = std::min(from + step, limit);
                        if (!reach(to)) {
                            failed = to;
                            break;
                        }
                    }
                    while (failed <= limit && failed - reached > 1) {
                        const std::size_t middle = (reached + failed) / 2;
                        if (!reach(middle)) {
                            failed = middle;
                        }
                    }
                    kept.push_back({from, curve});
                    from = reached;
                }
                return kept;
            }

        private:
            // One curve for the segments `from` to `to`, when it stays within the tolerance.
            std::optional<Curve> fit(std::size_t from, std::size_t to) const {
                const std::size_t first = from * kSamples, count = (to - from) * kSamples + 1;
                const BLPoint* points = samples_.data() + first;
                const BLPoint start = points[0], end = points[count - 1];
                std::vector<double> at(count, 0.0);
                for (std::size_t i = 1; i < count; ++i) {
                    at[i] = at[i - 1] + size(minus(points[i], points[i - 1]));
                }
                const double length = at.back();
                if (length <= 1e-12) {
                    return Curve{start, start, end, end};
                }
                if (straight(from, to, points, count)) {
                    return Curve{start, start, end, end};
                }
                for (double& t : at) {
                    t /= length;
                }
                const BLPoint out = out_[from], in = in_[to % in_.size()];
                for (int round = 0; round < kRounds; ++round) {
                    const Curve curve = best(points, at, start, end, out, in, length);
                    double off = 0.0;
                    for (std::size_t i = 0; i < count; ++i) {
                        off = std::max(off, size(minus(pointOn(curve, at[i]), points[i])));
                    }
                    if (off <= tolerance_) {
                        return curve;
                    }
                    if (off > tolerance_ * kHopeless) {
                        return std::nullopt;
                    }
                    for (std::size_t i = 1; i + 1 < count; ++i) {
                        at[i] = nearer(curve, points[i], at[i]);
                    }
                    if (!std::is_sorted(at.begin(), at.end())) {
                        return std::nullopt;
                    }
                }
                return std::nullopt;
            }

            // Straight segments in one line stay a straight segment.
            bool straight(std::size_t from, std::size_t to, const BLPoint* points, std::size_t count) const {
                const std::size_t anchors = contour_.anchors.size();
                for (std::size_t s = from; s < to; ++s) {
                    if (contour_.anchors[s].hasOut() || contour_.anchors[(s + 1) % anchors].hasIn()) {
                        return false;
                    }
                }
                const BLPoint chord = minus(points[count - 1], points[0]), along = unit(chord);
                const double reach = std::min(tolerance_, size(chord) * 1e-3);
                double before = 0.0;
                for (std::size_t i = 0; i < count; ++i) {
                    const BLPoint way = minus(points[i], points[0]);
                    const double travelled = dot(way, along);
                    if (std::fabs(way.x * along.y - way.y * along.x) > reach || travelled < before - reach) {
                        return false;
                    }
                    before = travelled;
                }
                return size(chord) > 0.0;
            }

            // The lengths of the two handles that bring the curve nearest the points at these parameters (least squares).
            static Curve best(const BLPoint* points, const std::vector<double>& at, const BLPoint& start, const BLPoint& end, const BLPoint& out,
                              const BLPoint& in, double length) {
                double a = 0.0, b = 0.0, d = 0.0, p = 0.0, q = 0.0;
                const BLPoint back(-in.x, -in.y);
                for (std::size_t i = 0; i < at.size(); ++i) {
                    const std::array<double, 4> w = weights(at[i]);
                    const BLPoint one(out.x * w[1], out.y * w[1]), two(back.x * w[2], back.y * w[2]);
                    const BLPoint rest(points[i].x - start.x * (w[0] + w[1]) - end.x * (w[2] + w[3]), points[i].y - start.y * (w[0] + w[1]) - end.y * (w[2] + w[3]));
                    a += dot(one, one);
                    b += dot(one, two);
                    d += dot(two, two);
                    p += dot(one, rest);
                    q += dot(two, rest);
                }
                const double determinant = a * d - b * b;
                double first = length / 3.0, second = length / 3.0;
                if (std::fabs(determinant) > 1e-12 * std::max(1.0, a * d)) {
                    const double solvedFirst = (p * d - q * b) / determinant, solvedSecond = (a * q - b * p) / determinant;
                    if (solvedFirst > 1e-6 * length && solvedSecond > 1e-6 * length && solvedFirst < length && solvedSecond < length) {
                        first = solvedFirst;
                        second = solvedSecond;
                    }
                }
                return Curve{start, plus(start, out, first), plus(end, back, second), end};
            }

            // One step of Newton's method towards the parameter where the curve is nearest the point.
            static double nearer(const Curve& c, const BLPoint& point, double t) {
                const double u = 1.0 - t;
                const BLPoint d1 = minus(c[1], c[0]), d2 = minus(c[2], c[1]), d3 = minus(c[3], c[2]);
                const BLPoint speed(3.0 * (u * u * d1.x + 2.0 * u * t * d2.x + t * t * d3.x), 3.0 * (u * u * d1.y + 2.0 * u * t * d2.y + t * t * d3.y));
                const BLPoint e1 = minus(d2, d1), e2 = minus(d3, d2);
                const BLPoint turn(6.0 * (u * e1.x + t * e2.x), 6.0 * (u * e1.y + t * e2.y));
                const BLPoint off = minus(pointOn(c, t), point);
                const double slope = dot(speed, speed) + dot(off, turn);
                return std::fabs(slope) > 1e-12 ? std::clamp(t - dot(off, speed) / slope, 0.0, 1.0) : t;
            }

            const PathContour& contour_;
            double tolerance_;
            std::vector<Curve> curves_;
            std::vector<BLPoint> samples_;
            std::vector<BLPoint> in_, out_;   // the direction of travel at each anchor, on its two sides
            std::vector<bool> stays_;
        };

        PathContour simplifiedContour(const PathContour& contour, const std::vector<bool>& removable, const SimplifyOptions& options) {
            const ContourFit fit(contour, removable, options);
            const std::vector<std::pair<std::size_t, std::optional<Curve>>> kept = fit.kept();
            if (kept.size() == contour.segmentCount()) {
                return contour;
            }
            const jitnodes::Matrix2D back = options.space.inverse();
            const auto inside = [&back](const BLPoint& point) {
                const auto [x, y] = back.apply(point.x, point.y);
                return BLPoint(x, y);
            };
            PathContour made = contour;
            made.anchors.clear();
            for (const auto& [index, curve] : kept) {
                made.anchors.push_back(contour.anchors[index]);
            }
            if (!contour.closed) {
                made.anchors.push_back(contour.anchors.back());
            }
            std::vector<bool> refitted(made.anchors.size(), false);
            for (std::size_t i = 0; i < kept.size(); ++i) {
                if (!kept[i].second) {
                    continue;
                }
                const Curve& curve = *kept[i].second;
                const std::size_t next = (i + 1) % made.anchors.size();
                const bool line = curve[1].x == curve[0].x && curve[1].y == curve[0].y && curve[2].x == curve[3].x && curve[2].y == curve[3].y;
                made.anchors[i].out = line ? made.anchors[i].at : inside(curve[1]);
                made.anchors[next].in = line ? made.anchors[next].at : inside(curve[2]);
                made.cubic = made.cubic || !line;
                refitted[i] = refitted[next] = true;
            }
            for (std::size_t i = 0; i < made.anchors.size(); ++i) {
                PathAnchor& anchor = made.anchors[i];
                if (!refitted[i]) {
                    continue;
                }
                const PointType shown = PathPoints::typeOf(anchor);
                const bool one = anchor.hasIn() != anchor.hasOut();
                if (shown == PointType::Corner) {
                    anchor.type = one ? anchor.type : PointType::Corner;
                } else if (shown != anchor.type) {
                    anchor.type = PointType::Smooth;
                }
            }
            return made;
        }

    }

    PathPoints simplified(const PathPoints& points, const std::set<std::size_t>& anchors, const SimplifyOptions& options) {
        std::vector<PathContour> contours;
        std::size_t number = 0;
        for (std::size_t c = 0; c < points.contours().size(); ++c) {
            const PathContour& contour = points.contours()[c];
            std::vector<bool> removable;
            for (std::size_t i = 0; i < contour.anchors.size(); ++i, ++number) {
                removable.push_back((anchors.empty() || anchors.count(number) != 0) && !points.isShared({c, i}));   // another contour needs it there
            }
            const bool can = contour.anchors.size() > 2 && options.tolerance > 0.0 && options.space.invertible();
            contours.push_back(can ? simplifiedContour(contour, removable, options) : contour);
        }
        return PathPoints(std::move(contours));
    }

    PathPoints smoothed(const PathPoints& points, const std::set<std::size_t>& anchors) {
        PathPoints made = points;
        std::vector<PathPoints::Place> ends;
        std::size_t number = 0;
        for (std::size_t c = 0; c < points.contours().size(); ++c) {
            const PathContour& contour = points.contours()[c];
            for (std::size_t i = 0; i < contour.anchors.size(); ++i, ++number) {
                if (!anchors.empty() && anchors.count(number) == 0) {
                    continue;
                }
                made.smoothen({c, i});
                if (!contour.closed && contour.anchors.size() > 1 && (i == 0 || i + 1 == contour.anchors.size())) {
                    ends.push_back({c, i});
                }
            }
        }
        // An end leaves towards its neighbour's handle, so the curve does not start as a straight line.
        for (const PathPoints::Place& place : ends) {
            const bool first = place.second == 0;
            const PathAnchor& near = made.anchor({place.first, first ? 1 : place.second - 1});
            const BLPoint at = made.anchor(place).at, way = minus(first ? near.in : near.out, at);
            const double length = size(way);
            if (length > 0.0) {
                made.setHandle(place, first, plus(at, way, size(minus(near.at, at)) / 3.0 / length));
            }
        }
        return made;
    }

}
