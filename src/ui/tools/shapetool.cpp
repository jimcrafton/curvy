#include "curvy/ui/tools/shapetool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"

#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using jitnodes::Matrix2D;

    namespace {

        float param(const std::map<std::string, float>& params, const char* name) {
            const auto it = params.find(name);
            return it == params.end() ? 0.0f : it->second;
        }

        BLRgba32 colorOf(const newui::Color& c) {
            const auto channel = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
            return BLRgba32(channel(c.r), channel(c.g), channel(c.b), channel(c.a));
        }

        BLPath pathOf(const jitnodes::CubicPath& outline) {
            BLPath path;
            const std::size_t count = outline.x.size() / 3;
            if (count == 0) {
                return path;
            }
            path.move_to(outline.x[0], outline.y[0]);
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t next = ((i + 1) % count) * 3;
                path.cubic_to(outline.x[i * 3 + 1], outline.y[i * 3 + 1], outline.x[i * 3 + 2], outline.y[i * 3 + 2], outline.x[next], outline.y[next]);
            }
            path.close();
            return path;
        }

        double documentLength(const Matrix2D& m, double dx, double dy) {
            const auto [x, y] = m.applyVector(dx, dy);
            return std::hypot(x, y);
        }

    }

    ShapeKind rectangleShape() {
        ShapeKind kind;
        kind.id = "rect";
        kind.title = "Rectangle";
        kind.type = "rect";
        kind.params = [](const BLBox& box, const Settings& settings) {
            return std::map<std::string, float>{{"x", float(box.x0)}, {"y", float(box.y0)}, {"width", float(box.x1 - box.x0)},
                                                {"height", float(box.y1 - box.y0)}, {"radius", float(settings.cornerRadius)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            return jitnodes::rectPath(param(p, "x"), param(p, "y"), param(p, "width"), param(p, "height"), param(p, "radius"), 0.0);
        };
        kind.options = [](Settings& settings, const std::function<void()>& save) {
            ToolOption radius;
            radius.id = "cornerRadius";
            radius.label = "Corner radius";
            radius.kind = ToolOption::Kind::Number;
            radius.min = 0.0;
            radius.max = 1000.0;
            radius.reset = 0.0;
            radius.get = [&settings] { return settings.cornerRadius; };
            radius.set = [&settings, save](double value) {
                settings.cornerRadius = std::clamp(value, 0.0, 1000.0);
                if (save) {
                    save();
                }
            };
            return std::vector<ToolOption>{radius};
        };
        return kind;
    }

    ShapeKind ellipseShape() {
        ShapeKind kind;
        kind.id = "ellipse";
        kind.title = "Ellipse";
        kind.type = "ellipse";
        kind.params = [](const BLBox& box, const Settings&) {
            return std::map<std::string, float>{{"cx", float((box.x0 + box.x1) / 2.0)}, {"cy", float((box.y0 + box.y1) / 2.0)},
                                                {"rx", float((box.x1 - box.x0) / 2.0)}, {"ry", float((box.y1 - box.y0) / 2.0)}};
        };
        kind.outline = [](const std::map<std::string, float>& p) {
            return jitnodes::ellipsePath(param(p, "cx"), param(p, "cy"), param(p, "rx"), param(p, "ry"), 0.0);
        };
        return kind;
    }

    std::vector<ToolOption> ShapeTool::options() {
        if (!kind_.options) {
            return {};
        }
        return kind_.options(context_.settings, context_.saveSettings);
    }

    Matrix2D ShapeTool::boxSpace() {
        return context_.document.contentToDocument(context_.document.drawingTarget(context_.selection, false));
    }

    void ShapeTool::finishBox(const BLBox& box) {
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
            lastShape_ = document.addShape(target, kind_.type, kind_.params(box, context_.settings), context_.settings.nextShapeLook(),
                                           kind_.title + "1");
            undo.mergeSince(mark, step);
            context_.selection.selectNodes({lastShape_}, SelectionModel::Combine::Replace);
            context_.say(step);
        } catch (const std::runtime_error& problem) {
            undo.rollbackTo(mark);
            context_.say(problem.what());
        }
    }

    std::string ShapeTool::readout() const {
        if (!box().has_value()) {
            return std::string();
        }
        const BLBox& b = *box();
        const SketchDocument& document = context_.document;
        return sizetext::format(document, documentLength(space(), b.x1 - b.x0, 0.0)) + " \xC3\x97 " +
               sizetext::format(document, documentLength(space(), 0.0, b.y1 - b.y0));
    }

    void ShapeTool::paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const {
        const SketchDocument::PathLook look = context_.settings.nextShapeLook();
        const BLPath path = pathOf(kind_.outline(kind_.params(box, context_.settings)));
        const Matrix2D& m = space();
        ctx.save();
        ctx.translate(origin.x, origin.y);
        ctx.scale(zoom, zoom);
        ctx.apply_transform(BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f));
        if (look.hasFill) {
            ctx.fill_path(path, colorOf(look.fill));
        }
        if (look.hasStroke) {
            ctx.set_stroke_width(look.strokeWidth);
            ctx.stroke_path(path, colorOf(look.stroke));
        }
        ctx.restore();
    }

    void ShapeTool::paintOverlay(BLContext& ctx) const {
        BoxDragTool::paintOverlay(ctx);
        if (box().has_value() && context_.settings.showDimensions) {
            boxhandles::paintReadout(ctx, readout(), BLPoint(double(pointer().x), double(pointer().y)));
        }
    }

}
