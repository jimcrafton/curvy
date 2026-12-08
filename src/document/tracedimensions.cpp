#include "curvy/document/tracedimensions.h"

#include <cmath>
#include <cstdlib>

namespace curvy {

    namespace {

        constexpr double kPi = 3.14159265358979323846;

        double pieceLength(const TraceSegment& piece) {
            return std::hypot(piece.b.x - piece.a.x, piece.b.y - piece.a.y);
        }

        double outlineLength(const TraceItem& item) {
            double total = 0.0;
            for (const TraceSegment& piece : item.segments()) {
                total += pieceLength(piece);
            }
            return total;
        }

        TraceFigure figure(const std::string& name, double value, const BLPoint& anchor, bool editable, bool angle = false) {
            TraceFigure result;
            result.name = name;
            result.value = value;
            result.angle = angle;
            result.anchor = anchor;
            result.editable = editable;
            return result;
        }

        // "length3" -> 2 (the piece's index); -1 when the name is not of that form.
        long pieceIndex(const std::string& name) {
            if (name.size() <= 6 || name.compare(0, 6, "length") != 0) {
                return -1;
            }
            char* end = nullptr;
            const long number = std::strtol(name.c_str() + 6, &end, 10);
            return (*end == '\0' && number >= 1) ? number - 1 : -1;
        }

    }

    std::vector<TraceFigure> TraceDimensions::figures(const TraceItem& item) {
        std::vector<TraceFigure> list;
        switch (item.kind) {
            case TraceItem::Kind::Rect:
            case TraceItem::Kind::Ellipse:
                list.push_back(figure("width", item.width, BLPoint(item.x + item.width / 2.0, item.y + item.height), true));
                list.push_back(figure("height", item.height, BLPoint(item.x + item.width, item.y + item.height / 2.0), true));
                break;
            case TraceItem::Kind::Line: {
                list.push_back(figure("length", std::hypot(item.width, item.height), BLPoint(item.x + item.width / 2.0, item.y + item.height / 2.0), true));
                break;
            }
            case TraceItem::Kind::Arc: {
                BLPoint centre;
                double radius = 0.0, start = 0.0, sweep = 0.0;
                const std::vector<BLPoint> outline = item.arcPoints();
                if (item.arcCircle(centre, radius) && item.arcAngles(start, sweep)) {
                    list.push_back(figure("radius", radius, centre, true));
                    list.push_back(figure("sweep", std::abs(sweep) * 180.0 / kPi, outline[outline.size() / 2], true, true));
                    list.push_back(figure("length", radius * std::abs(sweep), outline[outline.size() / 4], true));
                } else {
                    list.push_back(figure("length", outlineLength(item), outline[outline.size() / 2], false));
                }
                break;
            }
            case TraceItem::Kind::PolyLine: {
                const std::vector<TraceSegment> pieces = item.segments();
                const std::size_t editableCount = item.points.size() - 1;
                for (std::size_t i = 0; i < pieces.size(); ++i) {
                    const double length = pieceLength(pieces[i]);
                    list.push_back(figure("length" + std::to_string(i + 1), length,
                                          BLPoint((pieces[i].a.x + pieces[i].b.x) / 2.0, (pieces[i].a.y + pieces[i].b.y) / 2.0), i < editableCount && length > 0.0));
                }
                break;
            }
            case TraceItem::Kind::Curve: {
                const std::vector<TraceSegment> flat = item.segments();
                list.push_back(figure("length", outlineLength(item), flat.empty() ? BLPoint(item.x, item.y) : flat[flat.size() / 2].a, false));
                break;
            }
        }
        return list;
    }

    std::optional<TraceItem> TraceDimensions::apply(const TraceItem& item, const std::string& name, double value) {
        if (!std::isfinite(value)) {
            return std::nullopt;
        }
        TraceItem result = item;
        if (item.kind == TraceItem::Kind::Rect || item.kind == TraceItem::Kind::Ellipse) {
            if (value <= 0.0 || (name != "width" && name != "height")) {
                return std::nullopt;
            }
            (name == "width" ? result.width : result.height) = value;
        } else if (item.kind == TraceItem::Kind::Line) {
            const double length = std::hypot(item.width, item.height);
            if (length <= 0.0) {
                return std::nullopt;
            }
            const double angle = std::atan2(-item.height, item.width);
            if (name != "length" || value <= 0.0) {
                return std::nullopt;
            }
            const double newLength = value;
            result = TraceItem::line(item.x, item.y, item.x + newLength * std::cos(angle), item.y - newLength * std::sin(angle));
        } else if (item.kind == TraceItem::Kind::Arc) {
            BLPoint centre;
            double radius = 0.0, start = 0.0, sweep = 0.0;
            if (!item.arcCircle(centre, radius) || !item.arcAngles(start, sweep)) {
                return std::nullopt;
            }
            const double direction = sweep < 0.0 ? -1.0 : 1.0;
            if (name == "radius" && value > 0.0) {
                radius = value;
            } else if (name == "sweep" && value > 0.0 && value < 360.0) {
                sweep = direction * value * kPi / 180.0;
            } else if (name == "length" && value > 0.0 && value / radius < 2.0 * kPi) {
                sweep = direction * value / radius;
            } else {
                return std::nullopt;
            }
            result = TraceItem::arcFromAngles(centre, radius, start, sweep);
        } else if (item.kind == TraceItem::Kind::PolyLine) {
            const long index = pieceIndex(name);
            if (index < 0 || std::size_t(index) + 1 >= item.points.size() || value <= 0.0) {
                return std::nullopt;
            }
            const BLPoint from = item.points[std::size_t(index)];
            const BLPoint to = item.points[std::size_t(index) + 1];
            const double length = std::hypot(to.x - from.x, to.y - from.y);
            if (length <= 0.0) {
                return std::nullopt;
            }
            const double dx = (to.x - from.x) / length * (value - length);
            const double dy = (to.y - from.y) / length * (value - length);
            for (std::size_t i = std::size_t(index) + 1; i < result.points.size(); ++i) {
                result.points[i].x += dx;
                result.points[i].y += dy;
            }
            result.updateBox();
        } else {
            return std::nullopt;
        }
        if (!result.valid()) {
            return std::nullopt;
        }
        return result;
    }

}
