#include "curvy/ui/tools/shapetool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"

#include <newui/keyboard_constants.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace curvy {

    using jitnodes::Matrix2D;

    namespace {

        constexpr double kPi = 3.14159265358979323846;
        constexpr int kFewestCorners = 3;
        constexpr int kMostCorners = 64;

        float param(const std::map<std::string, float>& params, const char* name) {
            const auto it = params.find(name);
            return it == params.end() ? 0.0f : it->second;
        }

        BLRgba32 colorOf(const newui::Color& c) {
            const auto channel = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
            return BLRgba32(channel(c.r), channel(c.g), channel(c.b), channel(c.a));
        }

        // An outline as a path: anchor, out handle, in handle of the next anchor, for each anchor; an open one has no segment after its last.
        BLPath pathOf(const jitnodes::CubicPath& outline, bool closed) {
            BLPath path;
            const std::size_t count = outline.x.size() / 3;
            if (count == 0) {
                return path;
            }
            path.move_to(outline.x[0], outline.y[0]);
            const std::size_t segments = closed ? count : count - 1;
            for (std::size_t i = 0; i < segments; ++i) {
                const std::size_t next = ((i + 1) % count) * 3;
                path.cubic_to(outline.x[i * 3 + 1], outline.y[i * 3 + 1], outline.x[i * 3 + 2], outline.y[i * 3 + 2], outline.x[next], outline.y[next]);
            }
            if (closed) {
                path.close();
            }
            return path;
        }

        double documentLength(const Matrix2D& m, double dx, double dy) {
            const auto [x, y] = m.applyVector(dx, dy);
            return std::hypot(x, y);
        }

        // The angle of a box-space drag in degrees as it points in the document (y down), so 0 is to the right and -90 straight up.
        double dragAngle(const DragSpan& span) {
            return std::atan2(span.to.y - span.from.y, span.to.x - span.from.x) * 180.0 / kPi;
        }

        // A generator's rotation for a centre drag: the first corner towards the pointer, or straight up (0) with Shift.
        float cornerRotation(const DragSpan& span) {
            if ((span.keys & newui::kmShift) != 0) {
                return 0.0f;
            }
            return float(dragAngle(span) + 90.0);
        }

        float dragLength(const DragSpan& span) {
            return float(std::hypot(span.to.x - span.from.x, span.to.y - span.from.y));
        }

        // A number option that writes a setting (clamped) and saves.
        ToolOption numberOption(const char* id, const char* label, double low, double high, double reset, const std::function<double()>& get,
                                const std::function<void(double)>& put, const std::function<void()>& save) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Number;
            option.min = low;
            option.max = high;
            option.reset = reset;
            option.get = get;
            option.set = [put, save, low, high](double value) {
                put(std::clamp(value, low, high));
                if (save) {
                    save();
                }
            };
            return option;
        }

        ToolOption countOption(const char* id, const char* label, int& field, int reset, const std::function<void()>& save) {
            return numberOption(id, label, kFewestCorners, kMostCorners, reset, [&field] { return double(field); },
                                [&field](double value) { field = int(std::lround(value)); }, save);
        }

        ToolOption radiusOption(const char* id, double& field, const std::function<void()>& save) {
            return numberOption(id, "Corner radius", 0.0, 1000.0, 0.0, [&field] { return field; }, [&field](double value) { field = value; }, save);
        }

        // "30°", with one decimal when it is not a whole number of degrees.
        std::string degreesText(double degrees) {
            char text[32];
            const double tenths = std::round(degrees * 10.0) / 10.0;
            if (tenths == std::round(tenths)) {
                std::snprintf(text, sizeof(text), "%.0f\xC2\xB0", tenths == 0.0 ? 0.0 : tenths);
            } else {
                std::snprintf(text, sizeof(text), "%.1f\xC2\xB0", tenths);
            }
            return text;
        }

    }

    ShapeKind rectangleShape() {
        ShapeKind kind;
        kind.id = "rect";
        kind.title = "Rectangle";
        kind.type = "rect";
        kind.params = [](const DragSpan& span, const Settings& settings) {
            const BLBox box = dragBox(span);
            return std::map<std::string, float>{{"x", float(box.x0)}, {"y", float(box.y0)}, {"width", float(box.x1 - box.x0)},
                                                {"height", float(box.y1 - box.y0)}, {"radius", float(settings.cornerRadius)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            return jitnodes::rectPath(param(p, "x"), param(p, "y"), param(p, "width"), param(p, "height"), param(p, "radius"), 0.0);
        };
        kind.options = [](Settings& settings, const std::function<void()>& save) {
            return std::vector<ToolOption>{radiusOption("cornerRadius", settings.cornerRadius, save)};
        };
        return kind;
    }

    ShapeKind ellipseShape() {
        ShapeKind kind;
        kind.id = "ellipse";
        kind.title = "Ellipse";
        kind.type = "ellipse";
        kind.params = [](const DragSpan& span, const Settings&) {
            const BLBox box = dragBox(span);
            return std::map<std::string, float>{{"cx", float((box.x0 + box.x1) / 2.0)}, {"cy", float((box.y0 + box.y1) / 2.0)},
                                                {"rx", float((box.x1 - box.x0) / 2.0)}, {"ry", float((box.y1 - box.y0) / 2.0)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            return jitnodes::ellipsePath(param(p, "cx"), param(p, "cy"), param(p, "rx"), param(p, "ry"), 0.0);
        };
        return kind;
    }

    ShapeKind polygonShape() {
        ShapeKind kind;
        kind.id = "polygon";
        kind.title = "Polygon";
        kind.type = "polygon";
        kind.gesture = DragGesture::centre;
        kind.params = [](const DragSpan& span, const Settings& settings) {
            return std::map<std::string, float>{{"cx", float(span.from.x)}, {"cy", float(span.from.y)}, {"radius", dragLength(span)},
                                                {"sides", float(settings.polygonSides)}, {"rotation", cornerRotation(span)},
                                                {"cornerRadius", float(settings.polygonCornerRadius)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            return jitnodes::polygonPath(param(p, "cx"), param(p, "cy"), param(p, "radius"), int(std::lround(param(p, "sides"))), param(p, "rotation"),
                                         param(p, "cornerRadius"));
        };
        kind.options = [](Settings& settings, const std::function<void()>& save) {
            return std::vector<ToolOption>{countOption("sides", "Sides", settings.polygonSides, 5, save),
                                           radiusOption("cornerRadius", settings.polygonCornerRadius, save)};
        };
        kind.count = [](Settings& settings) -> int& { return settings.polygonSides; };
        return kind;
    }

    ShapeKind starShape() {
        ShapeKind kind;
        kind.id = "star";
        kind.title = "Star";
        kind.type = "star";
        kind.gesture = DragGesture::centre;
        kind.params = [](const DragSpan& span, const Settings& settings) {
            const float outer = dragLength(span);
            return std::map<std::string, float>{{"cx", float(span.from.x)}, {"cy", float(span.from.y)}, {"outer", outer},
                                                {"inner", outer * float(settings.starInner) / 100.0f}, {"points", float(settings.starPoints)},
                                                {"rotation", cornerRotation(span)}, {"cornerRadius", float(settings.starCornerRadius)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            return jitnodes::starPath(param(p, "cx"), param(p, "cy"), param(p, "outer"), param(p, "inner"), int(std::lround(param(p, "points"))),
                                      param(p, "rotation"), param(p, "cornerRadius"));
        };
        kind.options = [](Settings& settings, const std::function<void()>& save) {
            return std::vector<ToolOption>{
                countOption("points", "Points", settings.starPoints, 5, save),
                numberOption("inner", "Inner %", 10.0, 90.0, 50.0, [&settings] { return double(settings.starInner); },
                             [&settings](double value) { settings.starInner = int(std::lround(value)); }, save),
                radiusOption("cornerRadius", settings.starCornerRadius, save)};
        };
        kind.count = [](Settings& settings) -> int& { return settings.starPoints; };
        kind.countLabel = "points";
        return kind;
    }

    ShapeKind lineShape() {
        ShapeKind kind;
        kind.id = "line";
        kind.title = "Line";
        kind.type = "line";
        kind.gesture = DragGesture::segment;
        kind.strokeOnly = true;
        kind.params = [](const DragSpan& span, const Settings&) {
            return std::map<std::string, float>{{"x1", float(span.from.x)}, {"y1", float(span.from.y)}, {"x2", float(span.to.x)}, {"y2", float(span.to.y)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            const float x1 = param(p, "x1"), y1 = param(p, "y1"), x2 = param(p, "x2"), y2 = param(p, "y2");
            jitnodes::CubicPath path;
            path.x = {x1, x1, x2, x2, x2, x2};
            path.y = {y1, y1, y2, y2, y2, y2};
            return path;
        };
        return kind;
    }

    void labelNewShape(SketchDocument& document, const NodeRef& shape, const std::string& title) {
        const std::string name = document.node(document.itemOf(shape)).name();
        const std::string number = name.substr((std::min)(name.size(), title.size()));
        if (name.compare(0, title.size(), title) == 0 && !number.empty() && number.find_first_not_of("0123456789") == std::string::npos) {
            document.setObjectLabel(shape, title + " " + number);
        }
    }

    std::vector<ToolOption> ShapeTool::options() {
        if (!kind_.options) {
            return {};
        }
        return kind_.options(context_.settings, context_.saveSettings);
    }

    bool ShapeTool::claimsKey(const ToolKeyEvent& event) const {
        return busy() && kind_.count && (event.vk == newui::vkUpArrow || event.vk == newui::vkDownArrow);
    }

    bool ShapeTool::keyDown(const ToolKeyEvent& event) {
        if (claimsKey(event)) {
            int& count = kind_.count(context_.settings);
            count = std::clamp(count + (event.vk == newui::vkUpArrow ? 1 : -1), kFewestCorners, kMostCorners);
            if (context_.saveSettings) {
                context_.saveSettings();
            }
            redraw();
            return true;
        }
        return BoxDragTool::keyDown(event);
    }

    Matrix2D ShapeTool::boxSpace() {
        return context_.document.contentToDocument(context_.document.drawingTarget(context_.selection, false));
    }

    SketchDocument::PathLook ShapeTool::look() const {
        SketchDocument::PathLook look = context_.settings.nextShapeLook();
        if (kind_.strokeOnly) {
            if (!look.hasStroke) {
                look.stroke = context_.settings.nextFill.value_or(newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
            }
            look.hasStroke = true;
            look.hasFill = false;
        }
        return look;
    }

    void ShapeTool::finishDrag(const DragSpan& span) {
        SketchDocument& document = context_.document;
        newui::UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        const std::string step = "Add " + kind_.title;
        try {
            const NodeRef planned = document.drawingTarget(context_.selection, false);
            if (planned.valid() && document.itemLocked(planned)) {
                context_.say("'" + document.node(planned).name() + "' is locked: unlock it to draw in it");
                return;
            }
            const NodeRef target = document.drawingTarget(context_.selection);
            lastShape_ = document.addShape(target, kind_.type, kind_.params(span, context_.settings), look(), kind_.title + "1");
            labelNewShape(document, lastShape_, kind_.title);
            undo.mergeSince(mark, step);
            context_.selection.selectNodes({lastShape_}, SelectionModel::Combine::Replace);
            context_.say(step);
        } catch (const std::runtime_error& problem) {
            undo.rollbackTo(mark);
            context_.say(problem.what());
        }
    }

    std::string ShapeTool::readout() const {
        if (!span().has_value()) {
            return std::string();
        }
        const DragSpan& s = *span();
        const SketchDocument& document = context_.document;
        if (kind_.gesture == DragGesture::box) {
            const BLBox b = dragBox(s);
            return sizetext::format(document, documentLength(space(), b.x1 - b.x0, 0.0)) + " \xC3\x97 " +
                   sizetext::format(document, documentLength(space(), 0.0, b.y1 - b.y0));
        }
        const double dx = s.to.x - s.from.x, dy = s.to.y - s.from.y;
        const auto [vx, vy] = space().applyVector(dx, dy);
        double angle = -std::atan2(vy, vx) * 180.0 / kPi;
        if (kind_.gesture == DragGesture::centre && (s.keys & newui::kmShift) != 0) {
            angle = 90.0;   // upright: the first corner straight up
        }
        std::string text = sizetext::format(document, std::hypot(vx, vy)) + ", " + degreesText(angle);
        if (!kind_.countLabel.empty() && kind_.count) {
            text += ", " + std::to_string(kind_.count(context_.settings)) + " " + kind_.countLabel;
        }
        return text;
    }

    void ShapeTool::paintDrag(BLContext& ctx, const DragSpan& span, const BLPoint& origin, double zoom) const {
        const SketchDocument::PathLook shapeLook = look();
        const BLPath path = pathOf(kind_.outline(kind_.params(span, context_.settings)), kind_.gesture != DragGesture::segment);
        const Matrix2D& m = space();
        ctx.save();
        ctx.translate(origin.x, origin.y);
        ctx.scale(zoom, zoom);
        ctx.apply_transform(BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f));
        if (shapeLook.hasFill) {
            ctx.fill_path(path, colorOf(shapeLook.fill));
        }
        if (shapeLook.hasStroke) {
            ctx.set_stroke_width(shapeLook.strokeWidth);
            ctx.stroke_path(path, colorOf(shapeLook.stroke));
        }
        ctx.restore();
    }

    void ShapeTool::paintOverlay(BLContext& ctx) const {
        BoxDragTool::paintOverlay(ctx);
        if (span().has_value() && context_.settings.showDimensions) {
            boxhandles::paintReadout(ctx, readout(), BLPoint(double(pointer().x), double(pointer().y)));
        }
    }

}
