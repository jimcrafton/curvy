#include "curvy/document/gradientedit.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace curvy {

    void GradientFocusModel::setPart(SketchDocument::LookKind part) {
        if (part != part_) {
            part_ = part;
            stop_ = 0;
            onChanged(*this);
        }
    }

    void GradientFocusModel::setStop(std::size_t stop) {
        if (stop != stop_) {
            stop_ = stop;
            onChanged(*this);
        }
    }

    void GradientFocusModel::setAcross(bool across) {
        if (across != across_) {
            across_ = across;
            onChanged(*this);
        }
    }

    namespace {

        BLPoint toSpace(const PaintColumns::Placed& placed, const BLPoint& point) {
            BLMatrix2D back = placed.toPage;
            return back.invert() == BL_SUCCESS ? back.map_point(point) : point;
        }

    }

    std::optional<GradientEdit::Placed> GradientEdit::placedIn(const jitnodes::Geometry& artwork, SketchDocument& document, const NodeRef& shape, LookKind part) {
        PaintColumns paints(artwork, part == LookKind::Fill ? "fill" : "stroke");
        if (!paints.any()) {
            return std::nullopt;
        }
        const std::string key = document.shapeKeyOf(shape);
        for (const jitnodes::ShapeRange& one : artwork.shapes()) {
            const bool own = one.key.size() >= key.size() && one.key.compare(0, key.size(), key) == 0 &&
                             (one.key.size() == key.size() || std::isdigit(static_cast<unsigned char>(one.key[key.size()])) == 0);
            if (own && paints.on(one.first)) {
                const Placed& placed = paints.at(one);
                return placed.gradient.alongStroke || placed.gradient.kind == Gradient::Kind::Function ? std::nullopt : std::optional<Placed>(placed);
            }
        }
        return std::nullopt;
    }

    BLPoint GradientEdit::aspectHandle(const Placed& placed) {
        const BLPoint along(placed.end.x - placed.start.x, placed.end.y - placed.start.y);
        return placed.place().map_point(BLPoint(placed.start.x - along.y, placed.start.y + along.x));
    }

    bool GradientEdit::begin(const std::vector<NodeRef>& shapes, LookKind part, Gradient::Kind kind) {
        cancel();
        targets_.clear();
        for (const NodeRef& shape : shapes) {
            if (document_.hasNode(shape)) {
                targets_.push_back({shape, std::nullopt});
            }
        }
        if (targets_.empty()) {
            return false;
        }
        part_ = part;
        made_ = false;
        changed_ = false;
        before_ = document_.snapshotGraph();
        SketchDocument::ShapeGradients made;
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            std::optional<Gradient> own = document_.shapeGradient(targets_[i].shape, part_);
            if (!own) {
                const LookKind other = part_ == LookKind::Fill ? LookKind::Stroke : LookKind::Fill;
                std::optional<newui::Color> color = document_.shapeColor(targets_[i].shape, part_);
                if (!color) {
                    color = document_.shapeColor(targets_[i].shape, other);
                }
                const newui::Color from = color.value_or(newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
                own = Gradient();
                own->kind = kind;
                own->stops = Gradient::startingStops(from.r, from.g, from.b, from.a);
                made.emplace_back(targets_[i].shape, *own);
            }
            if (i == 0) {
                lead_ = *own;
            }
        }
        made_ = !made.empty();
        if (made_ && !document_.setShapeGradientsLive(made, part_)) {
            cancel();
            return false;
        }
        return true;
    }

    bool GradientEdit::place(const jitnodes::Geometry& artwork) {
        for (Target& target : targets_) {
            target.placed = placedIn(artwork, document_, target.shape, part_);
        }
        return !targets_.empty() && targets_.front().placed.has_value();
    }

    void GradientEdit::write(const std::function<bool(const Target& target, Gradient& gradient)>& change) {
        SketchDocument::ShapeGradients all;
        for (const Target& target : targets_) {
            std::optional<Gradient> own = document_.shapeGradient(target.shape, part_);
            if (own && change(target, *own)) {
                all.emplace_back(target.shape, *own);
            }
        }
        if (!all.empty() && document_.setShapeGradientsLive(all, part_)) {
            changed_ = true;
        }
    }

    void GradientEdit::setAxis(const BLPoint& start, const BLPoint& end, bool across) {
        if (!active() || !targets_.front().placed || lead_.kind == Gradient::Kind::Points || lead_.kind == Gradient::Kind::Function) {
            return;
        }
        const Placed& first = *targets_.front().placed;
        const bool shared = across && targets_.size() > 1;
        // A single shape's axis in its own space stays one.
        lead_.axis = shared || (targets_.size() == 1 && lead_.axis == Gradient::Axis::User) ? Gradient::Axis::User : Gradient::Axis::Box;
        const auto give = [](Gradient& gradient, const BLPoint& a, const BLPoint& b) {
            gradient.startX = a.x;
            gradient.startY = a.y;
            gradient.endX = b.x;
            gradient.endY = b.y;
        };
        if (lead_.axis == Gradient::Axis::User) {
            give(lead_, toSpace(first, start), toSpace(first, end));
        } else {
            const double w = first.box.x1 - first.box.x0, h = first.box.y1 - first.box.y0;
            const auto fraction = [&](const BLPoint& page) {
                const BLPoint p = toSpace(first, page);
                return BLPoint((p.x - first.box.x0) / (w < 1e-9 ? 1.0 : w), (p.y - first.box.y0) / (h < 1e-9 ? 1.0 : h));
            };
            give(lead_, fraction(start), fraction(end));
        }
        write([&](const Target& target, Gradient& own) {
            own.axis = lead_.axis;
            if (!shared) {
                give(own, BLPoint(lead_.startX, lead_.startY), BLPoint(lead_.endX, lead_.endY));
            } else if (target.placed) {
                give(own, toSpace(*target.placed, start), toSpace(*target.placed, end));
            }
            return !shared || target.placed.has_value();
        });
    }

    void GradientEdit::setAspect(const BLPoint& handle) {
        if (!active() || !targets_.front().placed) {
            return;
        }
        const Placed& first = *targets_.front().placed;
        const BLPoint at = toSpace(first, handle);
        const double dx = first.end.x - first.start.x, dy = first.end.y - first.start.y, length = std::hypot(dx, dy);
        if (length < 1e-9) {
            return;
        }
        const double across = std::fabs((at.y - first.start.y) * dx - (at.x - first.start.x) * dy) / length;
        lead_.aspect = std::clamp(across / length, 0.01, 100.0);
        write([&](const Target&, Gradient& own) {
            own.aspect = lead_.aspect;
            return true;
        });
    }

    void GradientEdit::setStops(const Gradient::Stops& stops) {
        if (!active()) {
            return;
        }
        lead_.stops = stops;
        write([&](const Target&, Gradient& own) {
            own.stops = stops;
            return true;
        });
    }

    void GradientEdit::setKind(Gradient::Kind kind) {
        if (!active()) {
            return;
        }
        lead_.kind = kind;
        write([&](const Target&, Gradient& own) {
            own.kind = kind;
            return true;
        });
    }

    void GradientEdit::reverse() {
        if (!active()) {
            return;
        }
        const auto turned = [](Gradient& gradient) {
            if (gradient.kind == Gradient::Kind::Points) {   // the colours change places
                Gradient::Stops stops = gradient.stops;
                for (std::size_t i = 0; i < stops.size(); ++i) {
                    const GradientStop &place = gradient.stops[i], &color = gradient.stops[stops.size() - 1 - i];
                    stops[i] = color;
                    stops[i].offset = place.offset;
                    stops[i].x = place.x;
                    stops[i].y = place.y;
                    stops[i].radius = place.radius;
                }
                gradient.stops = stops;
                return;
            }
            for (GradientStop& stop : gradient.stops) {
                stop.offset = 1.0 - stop.offset;
            }
            std::reverse(gradient.stops.begin(), gradient.stops.end());
        };
        turned(lead_);
        write([&](const Target&, Gradient& own) {
            turned(own);
            return true;
        });
    }

    void GradientEdit::share(bool across) {
        if (!active() || !targets_.front().placed || lead_.kind == Gradient::Kind::Points || lead_.kind == Gradient::Kind::Function) {
            return;
        }
        const Placed& first = *targets_.front().placed;
        if (!across) {
            lead_.axis = Gradient::Axis::Angle;
            lead_.angle = std::atan2(first.end.y - first.start.y, first.end.x - first.start.x) * 180.0 / 3.14159265358979323846;
            write([&](const Target&, Gradient& own) {
                own.axis = Gradient::Axis::Angle;
                own.angle = lead_.angle;
                return true;
            });
            return;
        }
        BLBox around(1e30, 1e30, -1e30, -1e30);
        for (const Target& target : targets_) {
            if (target.placed) {
                const BLBox& box = target.placed->box;
                for (const BLPoint corner : {BLPoint(box.x0, box.y0), BLPoint(box.x1, box.y0), BLPoint(box.x0, box.y1), BLPoint(box.x1, box.y1)}) {
                    const BLPoint p = target.placed->toPage.map_point(corner);
                    around = BLBox((std::min)(around.x0, p.x), (std::min)(around.y0, p.y), (std::max)(around.x1, p.x), (std::max)(around.y1, p.y));
                }
            }
        }
        const BLPoint from = first.toPage.map_point(first.start), to = first.toPage.map_point(first.end);
        Gradient whole;
        whole.kind = lead_.kind;
        whole.angle = std::atan2(to.y - from.y, to.x - from.x) * 180.0 / 3.14159265358979323846;
        const auto [start, end] = whole.axisOver(around);
        setAxis(start, end, true);
    }

    bool GradientEdit::finish(const std::string& description) {
        if (!active()) {
            return false;
        }
        const jitnodes::GraphSnapshot before = *before_;
        before_.reset();
        targets_.clear();
        if (!changed_) {
            if (made_) {
                document_.restoreGraph(before);
            }
            return false;
        }
        document_.commitGraphEdit(before, description);
        return true;
    }

    void GradientEdit::cancel() {
        if (active()) {
            const jitnodes::GraphSnapshot before = *before_;
            before_.reset();
            targets_.clear();
            if (made_ || changed_) {
                document_.restoreGraph(before);
            }
        }
    }

}
