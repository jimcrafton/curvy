#include "curvy/document/paintcolumns.h"

#include "curvy/document/shapegeometry.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace curvy {

    PaintColumns::PaintColumns(const jitnodes::Geometry& geometry, const std::string& part) : geometry_(geometry) {
        const jitnodes::AttribArray* found = geometry.findAttrib(jitnodes::AttribClass::primitive, part + ".paint");
        if (found == nullptr || found->type() != jitnodes::AttribType::string) {
            return;
        }
        paints_ = found;
        const jitnodes::AttribArray* u = geometry.findAttrib(jitnodes::AttribClass::point, part + ".u");
        const jitnodes::AttribArray* v = geometry.findAttrib(jitnodes::AttribClass::point, part + ".v");
        if (u != nullptr && v != nullptr && u->type() == jitnodes::AttribType::float32 && v->type() == jitnodes::AttribType::float32) {
            u_ = u->floats().data();
            v_ = v->floats().data();
        }
    }

    double PaintColumns::Placed::pageScale() const { return std::sqrt(std::fabs(toPage.m00 * toPage.m11 - toPage.m01 * toPage.m10)); }

    double PaintColumns::Placed::marginFor(double width) const {
        const double scale = pageScale();
        return scale > 0.0 ? (width * 2.0 + 2.0) / scale : 0.0;
    }

    std::string_view PaintColumns::textOfLetter(std::string_view key) {
        const std::size_t mark = key.rfind("#g");
        const bool letter = mark != std::string_view::npos && mark + 2 < key.size() && key.find_first_not_of("0123456789", mark + 2) == std::string_view::npos;
        return letter ? key.substr(0, mark) : std::string_view();
    }

    // The points were only moved, turned, scaled and leaned since they were stamped (or bent, and this is the nearest to that): least squares
    // over them. Points on one line say nothing of the other direction, which goes with the line.
    BLMatrix2D PaintColumns::fit(const std::vector<jitnodes::ShapeRange>& shapes) const {
        BLMatrix2D none = BLMatrix2D::make_identity();
        if (u_ == nullptr) {
            return none;
        }
        const float* x = geometry_.x();
        const float* y = geometry_.y();
        const auto each = [&](const auto& visit) {
            for (const jitnodes::ShapeRange& shape : shapes) {
                for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                    const jitnodes::Primitive& primitive = geometry_.primitives()[p];
                    for (std::uint32_t i = primitive.start; i < primitive.start + primitive.count; ++i) {
                        visit(double(u_[i]), double(v_[i]), double(x[i]), double(y[i]));
                    }
                }
            }
        };
        double count = 0.0, mu = 0.0, mv = 0.0, mx = 0.0, my = 0.0;
        each([&](double u, double v, double px, double py) {
            count += 1.0;
            mu += u;
            mv += v;
            mx += px;
            my += py;
        });
        if (count == 0.0) {
            return none;
        }
        mu /= count;
        mv /= count;
        mx /= count;
        my /= count;
        double uu = 0.0, uv = 0.0, vv = 0.0, ux = 0.0, uy = 0.0, vx = 0.0, vy = 0.0;
        each([&](double u, double v, double px, double py) {
            u -= mu;
            v -= mv;
            px -= mx;
            py -= my;
            uu += u * u;
            uv += u * v;
            vv += v * v;
            ux += u * px;
            uy += u * py;
            vx += v * px;
            vy += v * py;
        });
        const double size = uu + vv, det = uu * vv - uv * uv;
        BLMatrix2D m = none;
        if (!(size > 1e-12)) {
            return none;   // all in one place, as the points of a node that knows nothing of them are
        }
        if (det > 1e-9 * size * size) {
            m.m00 = (ux * vv - vx * uv) / det;
            m.m10 = (vx * uu - ux * uv) / det;
            m.m01 = (uy * vv - vy * uv) / det;
            m.m11 = (vy * uu - uy * uv) / det;
        } else {
            m.m00 = m.m11 = (ux + vy) / size;
            m.m01 = (uy - vx) / size;
            m.m10 = -m.m01;
        }
        constexpr double kSnap = 2e-6;
        if (std::fabs(m.m00 - 1.0) < kSnap && std::fabs(m.m01) < kSnap && std::fabs(m.m10) < kSnap && std::fabs(m.m11 - 1.0) < kSnap) {
            m = none;
        }
        m.m20 = mx - m.m00 * mu - m.m10 * mv;
        m.m21 = my - m.m01 * mu - m.m11 * mv;
        return m;
    }

    PaintColumns::Space PaintColumns::spaceOf(const std::vector<jitnodes::ShapeRange>& shapes) const {
        Space space;
        space.toPage = fit(shapes);
        BLMatrix2D back = space.toPage;
        if (std::fabs(back.m00 * back.m11 - back.m01 * back.m10) < 1e-12 || back.invert() != BL_SUCCESS) {
            space.toPage.reset();
            back.reset();
        }
        const ShapeGeometry paths(geometry_);
        BLPath whole;
        for (const jitnodes::ShapeRange& one : shapes) {
            whole.add_path(paths.path(one, 0.0, 0.0, 1.0));
        }
        whole.transform(back);
        if (whole.is_empty() || whole.get_bounding_box(&space.box) != BL_SUCCESS) {
            space.box = BLBox(0.0, 0.0, 0.0, 0.0);
        }
        return space;
    }

    const PaintColumns::Placed& PaintColumns::at(const jitnodes::ShapeRange& shape) {
        const std::int32_t paint = id(shape.first);
        const auto [known, unread] = gradients_.try_emplace(paint);
        if (unread) {
            known->second = Gradient::fromText(paints_->stringAt(shape.first));
        }
        const std::vector<jitnodes::ShapeRange> alone = {shape};
        const std::vector<jitnodes::ShapeRange>* own = &alone;
        const std::string_view text = known->second.perLetter ? std::string_view() : textOfLetter(shape.key);
        if (!text.empty()) {
            if (!textsRead_) {
                textsRead_ = true;
                for (const jitnodes::ShapeRange& one : geometry_.shapes()) {
                    if (const std::string_view of = textOfLetter(one.key); !of.empty()) {
                        texts_[of].push_back(one);
                    }
                }
            }
            if (const auto found = texts_.find(text); found != texts_.end()) {
                own = &found->second;
            }
        }
        const auto [entry, fresh] = placed_.try_emplace({own->front().first, paint});
        Placed& placed = entry->second;
        if (!fresh) {
            return placed;
        }
        placed.gradient = known->second;
        placed.ofText = !text.empty();
        Space space;
        if (placed.ofText) {
            const auto [kept, unmeasured] = textSpaces_.try_emplace(own->front().first);
            if (unmeasured) {
                kept->second = spaceOf(*own);
            }
            space = kept->second;
        } else {
            space = spaceOf(*own);
        }
        placed.toPage = space.toPage;
        placed.box = space.box;
        std::tie(placed.start, placed.end) = placed.gradient.axisOver(placed.box);
        placed.lean = placed.gradient.leanOf(placed.start, placed.end);
        const bool function = placed.gradient.kind == Gradient::Kind::Function;
        placed.flat = !function && (placed.gradient.stops.size() < 2 || (placed.gradient.kind != Gradient::Kind::Points &&
                                                            std::hypot(placed.end.x - placed.start.x, placed.end.y - placed.start.y) < 1e-9));
        return placed;
    }

}
