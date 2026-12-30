#include "curvy/ui/tools/traceperspectivetool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/snapmark.h"
#include "curvy/document/sketchdocument.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kSpacings[] = {0.0, 5.0, 10.0, 15.0, 30.0, 45.0};
        constexpr std::size_t kSpacingCount = sizeof(kSpacings) / sizeof(kSpacings[0]);

        std::size_t nearestSpacing(double degrees) {
            std::size_t best = 0;
            for (std::size_t i = 1; i < kSpacingCount; ++i) {
                if (std::abs(kSpacings[i] - degrees) < std::abs(kSpacings[best] - degrees)) {
                    best = i;
                }
            }
            return best;
        }

        bool inside(const std::vector<BLPoint>& polygon, const BLPoint& p) {
            bool in = false;
            for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
                if (((polygon[i].y > p.y) != (polygon[j].y > p.y)) &&
                    (p.x < (polygon[j].x - polygon[i].x) * (p.y - polygon[i].y) / (polygon[j].y - polygon[i].y) + polygon[i].x)) {
                    in = !in;
                }
            }
            return in;
        }

        BLPath polygonPath(const std::vector<BLPoint>& corners, const BLPoint& origin, double zoom) {
            BLPath path;
            for (std::size_t i = 0; i < corners.size(); ++i) {
                const BLPoint p(origin.x + corners[i].x * zoom, origin.y + corners[i].y * zoom);
                if (i == 0) {
                    path.move_to(p);
                } else {
                    path.line_to(p);
                }
            }
            path.close();
            return path;
        }
    }

    void TracePerspectiveTool::activate() {
        anchorSet_ = false;
        ensureAnchor();
        boxShown_ = true;
        hover_.reset();
        if (context_.documentOpen && context_.documentOpen()) {
            if (!context_.document.trace().guidesVisible() && !context_.document.trace().locked()) {
                context_.document.setTraceGuidesVisible(true);   // choosing the tool to edit them brings them back
            }
            if (context_.document.trace().perspective().empty()) {
                choose();
            }
        }
    }

    void TracePerspectiveTool::cancel() {
        if (mode_ != Mode::Idle || lastSnap_.snapped()) {
            mode_ = Mode::Idle;
            lastSnap_ = SnapResult();
            context_.canvas.style().markDirty();
        }
    }

    void TracePerspectiveTool::choose() {
        if (context_.pickPerspective) {
            context_.pickPerspective();
        }
    }

    void TracePerspectiveTool::ensureAnchor() {
        if (anchorSet_) {
            return;
        }
        const Rect client = context_.canvas.getClientBounds();
        const BLPoint middle = context_.canvas.toDocument(Point(client.left() + client.width() * 0.5f, client.top() + client.height() * 0.5f));
        anchor_ = middle;
        anchorSet_ = true;
    }

    void TracePerspectiveTool::setUp(int kind, int variant) {
        if (!context_.documentOpen()) {
            return;
        }
        anchorSet_ = false;
        ensureAnchor();
        try {
            context_.document.setupPerspective(kind, variant, anchor_.x, anchor_.y, 1.0 / double(context_.canvas.zoom()));
            selected_ = PerspectiveRig::kNone;
            boxShown_ = true;
            context_.say(std::string(std::to_string(kind) + "-point perspective: ") + PerspectiveGizmo::variantName(kind, variant) + ". Drag the box, Enter when done");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
        context_.canvas.style().markDirty();
    }

    void TracePerspectiveTool::showBox(bool shown) {
        boxShown_ = shown;
        context_.canvas.style().markDirty();
    }

    void TracePerspectiveTool::makeActive(std::size_t index) {
        if (index >= context_.document.trace().perspective().points().size()) {
            return;
        }
        try {
            context_.document.setPerspectiveActive(index);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
    }

    void TracePerspectiveTool::nextActive() {
        const PerspectiveRig& rig = context_.document.trace().perspective();
        if (rig.points().size() > 1) {
            makeActive((rig.active() + 1) % rig.points().size());
        }
    }

    BLPoint TracePerspectiveTool::snapped(const ToolEvent& event) {
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return event.document;
        }
        lastSnap_ = snapper_.snap(event.document, double(context_.canvas.zoom()), {}, mode_ != Mode::Moving);
        return lastSnap_.point;
    }

    bool TracePerspectiveTool::hitBox(const BLPoint& at, PerspectiveGizmo::Side& side) const {
        const PerspectiveRig& rig = context_.document.trace().perspective();
        if (!boxShown_ || rig.empty()) {
            return false;
        }
        const PerspectiveGizmo::Layout layout = PerspectiveGizmo(rig, anchor_, 1.0 / double(context_.canvas.zoom())).layout();
        for (std::size_t i = layout.faces.size(); i-- > 0;) {
            if (!layout.faces[i].corners.empty() && inside(layout.faces[i].corners, at)) {
                side = layout.faces[i].side;
                return true;
            }
        }
        return false;
    }

    void TracePerspectiveTool::beginBox(const ToolEvent& event, PerspectiveGizmo::Side side, bool secondary) {
        mode_ = Mode::Box;
        boxSide_ = side;
        boxSecondary_ = secondary;
        boxStartView_ = event.view;
        boxStartDocument_ = event.document;
        boxScale_ = 1.0 / double(context_.canvas.zoom());
        boxStartRig_ = context_.document.trace().perspective();
        boxPoints_ = boxStartRig_.points();
        const std::size_t count = boxPoints_.size();
        if (count == 1) {
            makeActive(0);
        } else if (secondary) {
            makeActive(2);
        } else if (side == PerspectiveGizmo::Side::Left) {
            makeActive(0);
        } else if (side == PerspectiveGizmo::Side::Right) {
            makeActive(1);
        }
    }

    bool TracePerspectiveTool::inputDown(const ToolEvent& event) {
        if (!context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        ensureAnchor();
        const PerspectiveRig& rig = context_.document.trace().perspective();
        PerspectiveGizmo::Side side = PerspectiveGizmo::Side::None;
        if (event.secondary) {
            if (rig.points().size() == 3 && hitBox(event.document, side)) {
                beginBox(event, side, true);
                context_.canvas.style().markDirty();
                return true;
            }
            return false;
        }
        const std::size_t hit = rig.hitTest(event.document, kPickPixels / double(context_.canvas.zoom()));
        if (hit != PerspectiveRig::kNone) {
            selected_ = hit;
            mode_ = Mode::Moving;
            point_ = rig.points()[hit];
            makeActive(hit);
        } else if (hitBox(event.document, side)) {
            selected_ = PerspectiveRig::kNone;
            beginBox(event, side, false);
        } else if (rig.empty()) {
            selected_ = PerspectiveRig::kNone;
            mode_ = Mode::Placing;
            point_ = snapped(event);
        } else {
            selected_ = PerspectiveRig::kNone;
            context_.say("Drag a vanishing point or the setup box to change the setup; choose a new setup from the Trace ring (P)");
        }
        context_.canvas.style().markDirty();
        return true;
    }

    void TracePerspectiveTool::inputMove(const ToolEvent& event) {
        hover_ = event.document;
        if (mode_ == Mode::Box) {
            const PerspectiveGizmo gizmo(boxStartRig_, anchor_, boxScale_);
            if (boxStartRig_.points().size() == 1) {
                boxPoints_ = gizmo.moved(BLPoint(event.document.x - boxStartDocument_.x, event.document.y - boxStartDocument_.y));
            } else {
                const double travel = double(event.view.x - boxStartView_.x) + double(boxStartView_.y - event.view.y);
                boxPoints_ = gizmo.dragged(boxSide_, boxSecondary_, std::pow(2.0, travel / kDoublingPixels));
            }
            context_.canvas.style().markDirty();
            return;
        }
        if (mode_ != Mode::Idle) {
            point_ = snapped(event);
            context_.canvas.style().markDirty();
            return;
        }
        const PerspectiveRig::GuideStyle style = context_.document.trace().perspective().guideStyle();
        if (style == PerspectiveRig::GuideStyle::Fade || style == PerspectiveRig::GuideStyle::Rays) {
            context_.canvas.style().markDirty();   // these follow the pointer
        }
    }

    void TracePerspectiveTool::inputUp(const ToolEvent& event) {
        if (mode_ == Mode::Idle) {
            return;
        }
        const Mode mode = mode_;
        if (mode == Mode::Box) {
            mode_ = Mode::Idle;
            try {
                bool same = boxPoints_.size() == boxStartRig_.points().size();
                for (std::size_t i = 0; same && i < boxPoints_.size(); ++i) {
                    same = boxPoints_[i].x == boxStartRig_.points()[i].x && boxPoints_[i].y == boxStartRig_.points()[i].y;
                }
                if (!same) {
                    context_.document.setPerspectivePoints(boxPoints_);
                }
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
            context_.canvas.style().markDirty();
            return;
        }
        point_ = snapped(event);
        mode_ = Mode::Idle;
        lastSnap_ = SnapResult();
        try {
            if (mode == Mode::Placing) {
                selected_ = context_.document.addVanishingPoint(point_.x, point_.y);
                makeActive(selected_);
                context_.say("Vanishing point added");
            } else if (selected_ != PerspectiveRig::kNone) {
                context_.document.setVanishingPoint(selected_, point_.x, point_.y);
            }
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
        context_.canvas.style().markDirty();
    }

    // F and B are the canvas's keys for Focus and Freehand.
    bool TracePerspectiveTool::claimsKey(const ToolKeyEvent& event) const {
        return event.mask == kmUndefined &&
               (event.vk == vkLetterF || (event.vk == vkLetterB && !context_.document.trace().perspective().empty()));
    }

    bool TracePerspectiveTool::keyDown(const ToolKeyEvent& event) {
        if (event.vk == vkEscape) {
            if (mode_ != Mode::Idle) {
                cancel();
                return true;
            }
            if (selected_ != PerspectiveRig::kNone) {
                selected_ = PerspectiveRig::kNone;
                context_.canvas.style().markDirty();
                return true;
            }
            return false;
        }
        if (mode_ != Mode::Idle) {
            return false;
        }
        if (event.vk == vkReturn && boxShown_ && !context_.document.trace().perspective().empty()) {
            showBox(false);
            context_.say("Perspective guides shown; B brings the setup box back");
            return true;
        }
        if (event.vk == vkLetterB && !context_.document.trace().perspective().empty()) {
            showBox(!boxShown_);
            return true;
        }
        if (event.vk == vkTab && context_.document.trace().perspective().points().size() > 1) {
            nextActive();
            return true;
        }
        if (event.vk == vkLetterF) {
            // F steps through the fan's spacing: none, 5, 10, 15 (default), 30, 45 degrees.
            const std::size_t next = (nearestSpacing(context_.document.trace().perspective().step()) + 1) % kSpacingCount;
            try {
                context_.document.setPerspectiveStep(kSpacings[next]);
                context_.say(kSpacings[next] == 0.0 ? "Perspective lines off" : "Perspective lines every " + std::to_string(int(kSpacings[next])) + " degrees");
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
            context_.canvas.style().markDirty();
            return true;
        }
        if ((event.vk == vkDelete || event.vk == vkBackSpace) && selected_ != PerspectiveRig::kNone) {
            try {
                context_.document.removeVanishingPoint(selected_);
                context_.say("Vanishing point deleted");
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
            selected_ = PerspectiveRig::kNone;
            context_.canvas.style().markDirty();
            return true;
        }
        return false;
    }

    std::vector<ToolOption> TracePerspectiveTool::options() {
        ToolOption setup;
        setup.id = "setup";
        setup.label = "Setup";
        setup.kind = ToolOption::Kind::Action;
        setup.choices = {"Choose type...", "Show / hide box"};
        setup.set = [this](double index) {
            if (index < 0.5) {
                choose();
            } else {
                showBox(!boxShown_);
            }
        };

        ToolOption spacing;
        spacing.id = "spacing";
        spacing.label = "Spacing";
        spacing.kind = ToolOption::Kind::Choice;
        for (const double degrees : kSpacings) {
            spacing.choices.push_back(degrees == 0.0 ? "Off" : std::to_string(int(degrees)) + "\xC2\xB0");
        }
        spacing.reset = double(nearestSpacing(PerspectiveRig::kDefaultStep));
        spacing.get = [this]() { return double(nearestSpacing(context_.document.trace().perspective().step())); };
        spacing.set = [this](double index) {
            const std::size_t i = std::size_t(std::clamp(index, 0.0, double(kSpacingCount - 1)));
            try {
                context_.document.setPerspectiveStep(kSpacings[i]);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
        };

        ToolOption style;
        style.id = "style";
        style.label = "Guide style";
        style.kind = ToolOption::Kind::Choice;
        style.choices = PerspectiveRig::guideStyleNames();
        style.reset = double(int(PerspectiveRig::kDefaultGuideStyle));
        style.get = [this]() { return double(int(context_.document.trace().perspective().guideStyle())); };
        style.set = [this](double index) {
            const int i = std::clamp(int(index), 0, int(PerspectiveRig::kGuideStyleCount) - 1);
            try {
                context_.document.setPerspectiveStyle(PerspectiveRig::GuideStyle(i));
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
        };
        return {setup, spacing, style};
    }

    void TracePerspectiveTool::paintOverlay(BLContext& ctx) const {
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        PerspectiveRig preview = context_.document.trace().perspective();
        std::size_t shown = selected_;
        if (mode_ == Mode::Placing) {
            preview.add(point_);
            shown = preview.points().size() - 1;
        } else if (mode_ == Mode::Moving) {
            preview.set(selected_, point_);
        } else if (mode_ == Mode::Box) {
            preview.setPoints(boxPoints_);
        }
        PerspectiveGizmo::Layout layout;
        if (!preview.empty()) {
            layout = PerspectiveGizmo(preview, anchor_, 1.0 / zoom).layout();
        }
        const BLPoint* pointer = hover_.has_value() ? &*hover_ : nullptr;
        const BLPoint* aim = layout.valid ? &layout.aim : nullptr;
        if (context_.document.trace().guidesVisible()) {
            preview.paint(ctx, origin, zoom, shown, pointer, aim);
        }

        if (boxShown_ && layout.valid) {
            const auto toView = [&](const BLPoint& p) { return BLPoint(origin.x + p.x * zoom, origin.y + p.y * zoom); };
            ctx.set_stroke_width(1.0);
            ctx.set_stroke_style(BLRgba32(0x99B5B5B5u));
            for (const auto& ray : layout.rays) {
                ctx.stroke_line(toView(ray.first), toView(ray.second));
            }
            if (layout.triangle.size() == 3) {
                ctx.set_stroke_style(BLRgba32(0x804C8DFFu));
                ctx.stroke_path(polygonPath(layout.triangle, origin, zoom));
            }
            for (const PerspectiveGizmo::Face& face : layout.faces) {
                const BLPath path = polygonPath(face.corners, origin, zoom);
                if (face.filled) {
                    ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));
                    ctx.fill_path(path);
                }
                ctx.set_stroke_width(3.0);
                ctx.set_stroke_style(BLRgba32(0xFF111111u));
                ctx.stroke_path(path);
            }
            if (layout.centre.has_value()) {
                const BLPoint c = toView(*layout.centre);
                ctx.set_stroke_width(1.5);
                ctx.set_stroke_style(BLRgba32(0xFFE0457Bu));
                ctx.stroke_line(BLPoint(c.x - 8.0, c.y), BLPoint(c.x + 8.0, c.y));
                ctx.stroke_line(BLPoint(c.x, c.y - 8.0), BLPoint(c.x, c.y + 8.0));
            }
        }
        if (mode_ != Mode::Box) {
            paintSnap(ctx, lastSnap_, origin, zoom);
        }
    }

}
