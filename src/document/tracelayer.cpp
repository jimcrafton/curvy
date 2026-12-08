#include "curvy/document/tracelayer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curvy {

    std::string TraceItem::kindName(Kind kind) {
        if (kind == Kind::Line) {
            return "line";
        }
        if (kind == Kind::PolyLine) {
            return "polyline";
        }
        if (kind == Kind::Curve) {
            return "curve";
        }
        if (kind == Kind::Arc) {
            return "arc";
        }
        return kind == Kind::Ellipse ? "ellipse" : "rect";
    }

    TraceItem::Kind TraceItem::kindFromName(const std::string& name, bool* known) {
        if (known != nullptr) {
            *known = name == "rect" || name == "line" || name == "ellipse" || name == "polyline" || name == "curve" || name == "arc";
        }
        if (name == "arc") {
            return Kind::Arc;
        }
        if (name == "curve") {
            return Kind::Curve;
        }
        if (name == "polyline") {
            return Kind::PolyLine;
        }
        if (name == "line") {
            return Kind::Line;
        }
        return name == "ellipse" ? Kind::Ellipse : Kind::Rect;
    }

    TraceItem TraceItem::polyline(const std::vector<BLPoint>& points, bool closed) {
        TraceItem item;
        item.kind = Kind::PolyLine;
        item.points = points;
        item.closed = closed;
        item.updateBox();
        return item;
    }

    TraceItem TraceItem::curve(const std::vector<BLPoint>& points, bool closed) {
        TraceItem item = polyline(points, closed);
        item.kind = Kind::Curve;
        return item;
    }

    std::vector<std::array<BLPoint, 4>> TraceItem::curvePieces() const {
        std::vector<std::array<BLPoint, 4>> pieces;
        const std::size_t count = points.size();
        if (count < 2) {
            return pieces;
        }
        const bool wrap = closed && count >= 3;
        const std::size_t gaps = wrap ? count : count - 1;
        // A neighbour past either end repeats the end point (open) or wraps round (closed).
        const auto at = [&](std::ptrdiff_t i) {
            if (wrap) {
                return points[std::size_t((i % std::ptrdiff_t(count) + std::ptrdiff_t(count)) % std::ptrdiff_t(count))];
            }
            return points[std::size_t(std::clamp<std::ptrdiff_t>(i, 0, std::ptrdiff_t(count) - 1))];
        };
        for (std::size_t i = 0; i < gaps; ++i) {
            const std::ptrdiff_t k = std::ptrdiff_t(i);
            const BLPoint before = at(k - 1), from = at(k), to = at(k + 1), after = at(k + 2);
            pieces.push_back({from, BLPoint(from.x + (to.x - before.x) / 6.0, from.y + (to.y - before.y) / 6.0),
                              BLPoint(to.x - (after.x - from.x) / 6.0, to.y - (after.y - from.y) / 6.0), to});
        }
        return pieces;
    }

    TraceItem TraceItem::arc(const BLPoint& start, const BLPoint& via, const BLPoint& end) {
        TraceItem item = polyline({start, via, end}, false);
        item.kind = Kind::Arc;
        return item;
    }

    TraceItem TraceItem::arcFromCentre(const BLPoint& centre, const BLPoint& start, const BLPoint& end, bool clockwise) {
        constexpr double kTwoPi = 2.0 * 3.14159265358979323846;
        const double radius = std::hypot(start.x - centre.x, start.y - centre.y);
        const double from = std::atan2(start.y - centre.y, start.x - centre.x);
        double sweep = std::atan2(end.y - centre.y, end.x - centre.x) - from;
        if (clockwise) {
            while (sweep < 0.0) {
                sweep += kTwoPi;
            }
        } else {
            while (sweep > 0.0) {
                sweep -= kTwoPi;
            }
        }
        const auto onCircle = [&](double angle) { return BLPoint(centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)); };
        return arc(start, onCircle(from + sweep / 2.0), onCircle(from + sweep));
    }

    TraceItem TraceItem::arcFromAngles(const BLPoint& centre, double radius, double start, double sweep) {
        const auto onCircle = [&](double angle) { return BLPoint(centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)); };
        return arc(onCircle(start), onCircle(start + sweep / 2.0), onCircle(start + sweep));
    }

    bool TraceItem::arcAngles(double& start, double& sweep) const {
        BLPoint centre;
        double radius = 0.0;
        if (!arcCircle(centre, radius)) {
            return false;
        }
        constexpr double kTwoPi = 2.0 * 3.14159265358979323846;
        const BLPoint& a = points[0];
        const BLPoint& b = points[1];
        const BLPoint& c = points[2];
        start = std::atan2(a.y - centre.y, a.x - centre.x);
        sweep = std::atan2(c.y - centre.y, c.x - centre.x) - start;
        // The way round the three points are visited decides which of the two arcs between the ends is meant.
        if ((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) > 0.0) {
            while (sweep <= 0.0) {
                sweep += kTwoPi;
            }
        } else {
            while (sweep >= 0.0) {
                sweep -= kTwoPi;
            }
        }
        return true;
    }

    bool TraceItem::arcCircle(BLPoint& centre, double& radius) const {
        if (kind != Kind::Arc || points.size() != 3) {
            return false;
        }
        const BLPoint& a = points[0];
        const BLPoint& b = points[1];
        const BLPoint& c = points[2];
        const double cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(cross) <= 1e-9 * std::hypot(b.x - a.x, b.y - a.y) * std::hypot(c.x - a.x, c.y - a.y) || !std::isfinite(cross)) {
            return false;
        }
        const double d = 2.0 * cross;
        const double aa = a.x * a.x + a.y * a.y, bb = b.x * b.x + b.y * b.y, cc = c.x * c.x + c.y * c.y;
        centre.x = (aa * (b.y - c.y) + bb * (c.y - a.y) + cc * (a.y - b.y)) / d;
        centre.y = (aa * (c.x - b.x) + bb * (a.x - c.x) + cc * (b.x - a.x)) / d;
        radius = std::hypot(a.x - centre.x, a.y - centre.y);
        return true;
    }

    std::vector<BLPoint> TraceItem::arcPoints() const {
        BLPoint centre;
        double radius = 0.0;
        double from = 0.0;
        double sweep = 0.0;
        if (!arcCircle(centre, radius) || !arcAngles(from, sweep)) {
            return points;
        }
        std::vector<BLPoint> outline;
        for (int i = 0; i <= kArcSteps; ++i) {
            const double angle = from + sweep * double(i) / double(kArcSteps);
            outline.push_back(BLPoint(centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)));
        }
        outline.front() = points[0];
        outline.back() = points[2];
        return outline;
    }

    void TraceItem::updateBox() {
        if (points.empty()) {
            return;
        }
        const std::vector<BLPoint> outline = kind == Kind::Arc ? arcPoints() : std::vector<BLPoint>();
        const std::vector<BLPoint>& measured = outline.empty() ? points : outline;
        double left = measured[0].x, top = measured[0].y, right = left, bottom = top;
        for (const BLPoint& point : measured) {
            left = (std::min)(left, point.x);
            top = (std::min)(top, point.y);
            right = (std::max)(right, point.x);
            bottom = (std::max)(bottom, point.y);
        }
        x = left;
        y = top;
        width = right - left;
        height = bottom - top;
    }

    TraceItem TraceItem::ellipse(double x1, double y1, double x2, double y2) {
        TraceItem item = rect(x1, y1, x2, y2);
        item.kind = Kind::Ellipse;
        return item;
    }

    TraceItem TraceItem::line(double x1, double y1, double x2, double y2) {
        TraceItem item;
        item.kind = Kind::Line;
        item.x = x1;
        item.y = y1;
        item.width = x2 - x1;
        item.height = y2 - y1;
        return item;
    }

    TraceItem TraceItem::rect(double x1, double y1, double x2, double y2) {
        TraceItem item;
        item.kind = Kind::Rect;
        item.x = (std::min)(x1, x2);
        item.y = (std::min)(y1, y2);
        item.width = std::abs(x2 - x1);
        item.height = std::abs(y2 - y1);
        return item;
    }

    bool TraceItem::valid() const {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height)) {
            return false;
        }
        if (hasPoints()) {
            if (points.size() < (closed ? 3u : 2u) || (kind == Kind::Arc && (points.size() != 3 || closed))) {
                return false;
            }
            for (const BLPoint& point : points) {
                if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
                    return false;
                }
            }
            return width != 0.0 || height != 0.0;
        }
        if (kind == Kind::Line) {
            return width != 0.0 || height != 0.0;
        }
        return width > 0.0 && height > 0.0;
    }

    BLBox TraceItem::bounds() const {
        if (kind == Kind::Line) {
            return BLBox((std::min)(x, endX()), (std::min)(y, endY()), (std::max)(x, endX()), (std::max)(y, endY()));
        }
        return BLBox(x, y, x + width, y + height);
    }

    BLPath TraceItem::path() const {
        BLPath path;
        if (kind == Kind::Line) {
            path.move_to(x, y);
            path.line_to(endX(), endY());
        } else if (kind == Kind::Curve) {
            const std::vector<std::array<BLPoint, 4>> pieces = curvePieces();
            for (std::size_t i = 0; i < pieces.size(); ++i) {
                if (i == 0) {
                    path.move_to(pieces[i][0].x, pieces[i][0].y);
                }
                path.cubic_to(pieces[i][1].x, pieces[i][1].y, pieces[i][2].x, pieces[i][2].y, pieces[i][3].x, pieces[i][3].y);
            }
            if (closed) {
                path.close();
            }
        } else if (kind == Kind::PolyLine || kind == Kind::Arc) {
            const std::vector<BLPoint> outline = kind == Kind::Arc ? arcPoints() : points;
            for (std::size_t i = 0; i < outline.size(); ++i) {
                if (i == 0) {
                    path.move_to(outline[i].x, outline[i].y);
                } else {
                    path.line_to(outline[i].x, outline[i].y);
                }
            }
            if (closed) {
                path.close();
            }
        } else if (kind == Kind::Ellipse) {
            path.add_ellipse(BLEllipse(x + width / 2.0, y + height / 2.0, width / 2.0, height / 2.0));
        } else {
            path.add_rect(BLRect(x, y, width, height));
        }
        return path;
    }

    double TraceItem::distanceTo(const BLPoint& point) const {
        double best = std::numeric_limits<double>::infinity();
        for (const TraceSegment& segment : segments()) {
            const double dx = segment.b.x - segment.a.x, dy = segment.b.y - segment.a.y;
            const double lengthSquared = dx * dx + dy * dy;
            const double t = lengthSquared == 0.0 ? 0.0 : std::clamp(((point.x - segment.a.x) * dx + (point.y - segment.a.y) * dy) / lengthSquared, 0.0, 1.0);
            best = (std::min)(best, std::hypot(point.x - (segment.a.x + t * dx), point.y - (segment.a.y + t * dy)));
        }
        return best;
    }

    TraceItem TraceItem::translated(double dx, double dy) const {
        TraceItem moved = *this;
        moved.x += dx;
        moved.y += dy;
        for (BLPoint& point : moved.points) {
            point.x += dx;
            point.y += dy;
        }
        return moved;
    }

    TraceItem TraceItem::scaledAbout(const BLPoint& pivot, double sx, double sy) const {
        if (!(sx > 0.0) || !(sy > 0.0) || !std::isfinite(sx) || !std::isfinite(sy)) {
            return *this;
        }
        TraceItem scaled = *this;
        scaled.x = pivot.x + (x - pivot.x) * sx;
        scaled.y = pivot.y + (y - pivot.y) * sy;
        scaled.width = width * sx;
        scaled.height = height * sy;
        for (BLPoint& point : scaled.points) {
            point.x = pivot.x + (point.x - pivot.x) * sx;
            point.y = pivot.y + (point.y - pivot.y) * sy;
        }
        if (scaled.hasPoints()) {
            scaled.updateBox();
        }
        return scaled;
    }

    bool TraceTransform::valid() const {
        return sx > 0.0 && sy > 0.0 && std::isfinite(sx) && std::isfinite(sy) && std::isfinite(radians) && std::isfinite(scalePivot.x) &&
               std::isfinite(scalePivot.y) && std::isfinite(rotatePivot.x) && std::isfinite(rotatePivot.y) && std::isfinite(move.x) && std::isfinite(move.y);
    }

    TraceItem TraceTransform::apply(const TraceItem& item) const {
        TraceItem result = item;
        if (sx != 1.0 || sy != 1.0) {
            result = result.scaledAbout(scalePivot, sx, sy);
        }
        if (radians != 0.0) {
            result = result.rotatedAbout(rotatePivot, radians);
        }
        if (move.x != 0.0 || move.y != 0.0) {
            result = result.translated(move.x, move.y);
        }
        return result;
    }

    TraceItem TraceItem::rotatedAbout(const BLPoint& pivot, double radians) const {
        if (!std::isfinite(radians) || !std::isfinite(pivot.x) || !std::isfinite(pivot.y) || radians == 0.0) {
            return *this;
        }
        const double c = std::cos(radians), s = std::sin(radians);
        const auto turn = [&](const BLPoint& p) {
            const double dx = p.x - pivot.x, dy = p.y - pivot.y;
            return BLPoint(pivot.x + dx * c - dy * s, pivot.y + dx * s + dy * c);
        };
        if (kind == Kind::Line) {
            const BLPoint a = turn(BLPoint(x, y)), b = turn(BLPoint(endX(), endY()));
            return TraceItem::line(a.x, a.y, b.x, b.y);
        }
        if (hasPoints()) {
            TraceItem turned = *this;
            for (BLPoint& point : turned.points) {
                point = turn(point);
            }
            turned.updateBox();
            return turned;
        }
        if (kind == Kind::Ellipse) {
            constexpr double kPi = 3.14159265358979323846;
            std::vector<BLPoint> around;
            for (int i = 0; i < kRotatedEllipsePoints; ++i) {
                const double t = 2.0 * kPi * double(i) / double(kRotatedEllipsePoints);
                around.push_back(turn(BLPoint(x + width / 2.0 + width / 2.0 * std::cos(t), y + height / 2.0 + height / 2.0 * std::sin(t))));
            }
            return TraceItem::curve(around, true);
        }
        return TraceItem::polyline({turn(BLPoint(x, y)), turn(BLPoint(x + width, y)), turn(BLPoint(x + width, y + height)), turn(BLPoint(x, y + height))}, true);
    }

    std::vector<TraceSnapPoint> TraceItem::snapPoints() const {
        if (kind == Kind::Line) {
            using LineKind = TraceSnapPoint::Kind;
            return {{BLPoint(x, y), LineKind::Corner}, {BLPoint(endX(), endY()), LineKind::Corner},
                    {BLPoint(x + width / 2.0, y + height / 2.0), LineKind::Midpoint}};
        }
        const double right = x + width, bottom = y + height, midX = x + width / 2.0, midY = y + height / 2.0;
        using Kind = TraceSnapPoint::Kind;
        if (this->kind == TraceItem::Kind::Arc) {
            std::vector<TraceSnapPoint> targets = {{points[0], Kind::Corner}, {points[2], Kind::Corner}};
            const std::vector<BLPoint> outline = arcPoints();
            targets.push_back({outline[outline.size() / 2], Kind::Midpoint});
            BLPoint centre;
            double radius = 0.0;
            if (arcCircle(centre, radius)) {
                targets.push_back({centre, Kind::Center});
            }
            return targets;
        }
        if (this->kind == TraceItem::Kind::Curve) {
            std::vector<TraceSnapPoint> targets;
            for (const BLPoint& point : points) {
                targets.push_back({point, Kind::Corner});
            }
            return targets;
        }
        if (this->kind == TraceItem::Kind::PolyLine) {
            std::vector<TraceSnapPoint> targets;
            for (const BLPoint& point : points) {
                targets.push_back({point, Kind::Corner});
            }
            for (const TraceSegment& piece : segments()) {
                targets.push_back({BLPoint((piece.a.x + piece.b.x) / 2.0, (piece.a.y + piece.b.y) / 2.0), Kind::Midpoint});
            }
            return targets;
        }
        if (this->kind == TraceItem::Kind::Ellipse) {
            return {{BLPoint(midX, y), Kind::Midpoint}, {BLPoint(right, midY), Kind::Midpoint}, {BLPoint(midX, bottom), Kind::Midpoint},
                    {BLPoint(x, midY), Kind::Midpoint}, {BLPoint(midX, midY), Kind::Center}};
        }
        return {{BLPoint(x, y), Kind::Corner},         {BLPoint(right, y), Kind::Corner},      {BLPoint(right, bottom), Kind::Corner},
                {BLPoint(x, bottom), Kind::Corner},    {BLPoint(midX, y), Kind::Midpoint},     {BLPoint(right, midY), Kind::Midpoint},
                {BLPoint(midX, bottom), Kind::Midpoint}, {BLPoint(x, midY), Kind::Midpoint},   {BLPoint(midX, midY), Kind::Center}};
    }

    std::vector<TraceSegment> TraceItem::segments() const {
        if (kind == Kind::Line) {
            return {{BLPoint(x, y), BLPoint(endX(), endY())}};
        }
        if (kind == Kind::Curve) {
            // Flattened: kCurveSteps straight pieces per cubic, enough for hit tests and edge snapping.
            constexpr int kCurveSteps = 16;
            std::vector<TraceSegment> flat;
            for (const std::array<BLPoint, 4>& piece : curvePieces()) {
                BLPoint previous = piece[0];
                for (int i = 1; i <= kCurveSteps; ++i) {
                    const double t = double(i) / double(kCurveSteps), u = 1.0 - t;
                    const double a = u * u * u, b = 3.0 * u * u * t, c = 3.0 * u * t * t, d = t * t * t;
                    const BLPoint next(a * piece[0].x + b * piece[1].x + c * piece[2].x + d * piece[3].x,
                                       a * piece[0].y + b * piece[1].y + c * piece[2].y + d * piece[3].y);
                    flat.push_back({previous, next});
                    previous = next;
                }
            }
            return flat;
        }
        if (kind == Kind::PolyLine || kind == Kind::Arc) {
            const std::vector<BLPoint> outline = kind == Kind::Arc ? arcPoints() : points;
            std::vector<TraceSegment> pieces;
            for (std::size_t i = 1; i < outline.size(); ++i) {
                pieces.push_back({outline[i - 1], outline[i]});
            }
            if (closed && points.size() > 2) {
                pieces.push_back({points.back(), points.front()});
            }
            return pieces;
        }
        if (kind == Kind::Ellipse) {
            const double cx = x + width / 2.0, cy = y + height / 2.0;
            const double pi = 3.14159265358979323846;
            std::vector<TraceSegment> pieces;
            BLPoint previous(cx + width / 2.0, cy);
            for (int i = 1; i <= kEllipseSegments; ++i) {
                const double angle = 2.0 * pi * double(i) / double(kEllipseSegments);
                const BLPoint next(cx + std::cos(angle) * width / 2.0, cy + std::sin(angle) * height / 2.0);
                pieces.push_back({previous, next});
                previous = next;
            }
            return pieces;
        }
        const double right = x + width, bottom = y + height;
        return {{BLPoint(x, y), BLPoint(right, y)},{BLPoint(right, y), BLPoint(right, bottom)},
                {BLPoint(right, bottom), BLPoint(x, bottom)}, {BLPoint(x, bottom), BLPoint(x, y)}};
    }

    bool TraceItem::operator==(const TraceItem& other) const {
        if (kind != other.kind || x != other.x || y != other.y || width != other.width || height != other.height || closed != other.closed ||
            points.size() != other.points.size()) {
            return false;
        }
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (points[i].x != other.points[i].x || points[i].y != other.points[i].y) {
                return false;
            }
        }
        return true;
    }

    std::size_t TraceLayer::add(const TraceItem& item) {
        if (!item.valid()) {
            throw std::runtime_error("the trace shape needs finite numbers and a size");
        }
        items_.push_back(item);
        return items_.size() - 1;
    }

    void TraceLayer::set(std::size_t index, const TraceItem& item) {
        if (index >= items_.size()) {
            throw std::runtime_error("no such trace shape");
        }
        if (!item.valid()) {
            throw std::runtime_error("the trace shape needs finite numbers and a size");
        }
        items_[index] = item;
    }

    void TraceLayer::remove(std::size_t index) {
        if (index >= items_.size()) {
            throw std::runtime_error("no such trace shape");
        }
        items_.erase(items_.begin() + std::ptrdiff_t(index));
    }

    std::size_t TraceLayer::addImage(const TraceImage& image) {
        if (!image.valid()) {
            throw std::runtime_error("the trace image needs finite numbers, a size and an opacity from 0 to 1");
        }
        images_.push_back(image);
        return images_.size() - 1;
    }

    void TraceLayer::setImage(std::size_t index, const TraceImage& image) {
        if (index >= images_.size()) {
            throw std::runtime_error("no such trace image");
        }
        if (!image.valid()) {
            throw std::runtime_error("the trace image needs finite numbers, a size and an opacity from 0 to 1");
        }
        images_[index] = image;
    }

    void TraceLayer::removeImage(std::size_t index) {
        if (index >= images_.size()) {
            throw std::runtime_error("no such trace image");
        }
        images_.erase(images_.begin() + std::ptrdiff_t(index));
    }

    std::size_t TraceLayer::imageAt(const BLPoint& point) const {
        for (std::size_t i = images_.size(); i-- > 0;) {
            if (images_[i].visible && images_[i].contains(point)) {
                return i;
            }
        }
        return images_.size();
    }

    void TraceLayer::paintImages(BLContext& ctx, const BLPoint& origin, double zoom) const {
        if (!visible_) {
            return;
        }
        for (const TraceImage& image : images_) {
            image.paint(ctx, origin, zoom);
        }
    }

    std::size_t TraceLayer::hitTest(const BLPoint& point, double tolerance) const {
        for (std::size_t i = items_.size(); i-- > 0;) {
            if (items_[i].distanceTo(point) <= tolerance) {
                return i;
            }
        }
        return items_.size();
    }

    void TraceLayer::setOpacity(double opacity) {
        if (!std::isfinite(opacity)) {
            throw std::runtime_error("the trace opacity must be a finite number");
        }
        opacity_ = std::clamp(opacity, kMinOpacity, 1.0);
    }

    void TraceLayer::paintSheet(BLContext& ctx, const BLRect& area) const {
        if (!visible_) {
            return;
        }
        const std::uint32_t alpha = std::uint32_t(std::lround(opacity_ * 255.0));
        ctx.set_fill_style(BLRgba32(kSheetColor | (alpha << 24)));
        ctx.fill_rect(area);
    }

    void TraceLayer::paintItem(BLContext& ctx, const TraceItem& item, const BLPoint& origin, double zoom) {
        paintItemAs(ctx, item, origin, zoom, BLRgba32(TraceLook::current().lineOutlineArgb()), kWidth);
    }

    void TraceLayer::paintItemAs(BLContext& ctx, const TraceItem& item, const BLPoint& origin, double zoom, const BLRgba32& color, double width) {
        if (item.kind == TraceItem::Kind::Line) {
            ctx.set_stroke_width(width);
            ctx.set_stroke_style(color);
            ctx.stroke_line(BLPoint(origin.x + item.x * zoom, origin.y + item.y * zoom),
                            BLPoint(origin.x + item.endX() * zoom, origin.y + item.endY() * zoom));
            return;
        }
        if (item.kind == TraceItem::Kind::Curve) {
            BLPath screen;
            const auto toScreen = [&](const BLPoint& p) { return BLPoint(origin.x + p.x * zoom, origin.y + p.y * zoom); };
            bool first = true;
            for (const std::array<BLPoint, 4>& piece : item.curvePieces()) {
                if (first) {
                    screen.move_to(toScreen(piece[0]));
                    first = false;
                }
                screen.cubic_to(toScreen(piece[1]), toScreen(piece[2]), toScreen(piece[3]));
            }
            if (item.closed && !first) {
                screen.close();
            }
            ctx.set_stroke_width(width);
            ctx.set_stroke_style(color);
            ctx.stroke_path(screen);
            return;
        }
        if (item.kind == TraceItem::Kind::PolyLine || item.kind == TraceItem::Kind::Arc) {
            BLPath screen;
            const std::vector<BLPoint> outline = item.kind == TraceItem::Kind::Arc ? item.arcPoints() : item.points;
            for (std::size_t i = 0; i < outline.size(); ++i) {
                const double px = origin.x + outline[i].x * zoom, py = origin.y + outline[i].y * zoom;
                if (i == 0) {
                    screen.move_to(px, py);
                } else {
                    screen.line_to(px, py);
                }
            }
            if (item.closed) {
                screen.close();
            }
            ctx.set_stroke_width(width);
            ctx.set_stroke_style(color);
            ctx.stroke_path(screen);
            return;
        }
        if (item.kind == TraceItem::Kind::Ellipse) {
            ctx.set_stroke_width(width);
            ctx.set_stroke_style(color);
            ctx.stroke_ellipse(BLEllipse(origin.x + (item.x + item.width / 2.0) * zoom, origin.y + (item.y + item.height / 2.0) * zoom,
                                         item.width / 2.0 * zoom, item.height / 2.0 * zoom));
            return;
        }
        const double left = std::floor(origin.x + item.x * zoom) + 0.5;
        const double top = std::floor(origin.y + item.y * zoom) + 0.5;
        const double right = std::floor(origin.x + (item.x + item.width) * zoom) + 0.5;
        const double bottom = std::floor(origin.y + (item.y + item.height) * zoom) + 0.5;
        ctx.set_stroke_width(width);
        ctx.set_stroke_style(color);
        ctx.stroke_rect(BLRect(left, top, right - left, bottom - top));
    }

    void TraceLayer::paint(BLContext& ctx, const BLPoint& origin, double zoom, bool withRig) const {
        if (!visible_) {
            return;
        }
        for (const TraceItem& item : items_) {
            paintItem(ctx, item, origin, zoom);
        }
        if (withRig && guidesVisible_) {
            rig_.paint(ctx, origin, zoom);
        }
    }

}
