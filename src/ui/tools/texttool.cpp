#include "curvy/ui/tools/texttool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/pathtextdrag.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/undostack.h>

#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kReach = 4.0;   // pixels
        constexpr double kCurveReach = 6.0;
        constexpr float kNewTextSize = 48.0f;

        const char* const kHint = "Text: click to type, drag a box for text that wraps, click a curve for text on it, click a text to edit it";
        const char* const kEditingHint = "Editing text: Esc or a click elsewhere ends it";

    }

    NodeRef TextTool::textUnder(const BLPoint& at) const {
        return context_.document.textAt(at, kReach / double(context_.canvas.zoom()));
    }

    NodeRef TextTool::curveUnder(const BLPoint& at) const {
        SketchDocument& document = context_.document;
        const BLPoint view = context_.canvas.toView(at);
        const std::optional<ShapeHit> hit = pickableShapeAt(context_, Point(float(view.x), float(view.y)));
        const NodeRef shape = hit.has_value() && !hit->key.empty() ? document.nodeForShapeKey(hit->key) : kNoNode;
        const std::optional<MeasuredCurve> curve = shape.valid() ? document.curveOf(shape) : std::nullopt;
        if (!curve.has_value()) {
            return kNoNode;
        }
        const BLPoint foot = curve->at(curve->nearest(at, true)).at;
        return std::hypot(foot.x - at.x, foot.y - at.y) * double(context_.canvas.zoom()) <= kCurveReach ? document.itemOf(shape) : kNoNode;
    }

    void TextTool::setBadge(const std::string& badge) {
        if (badge.empty()) {
            curve_ = kNoNode;
        }
        if (badge_ != badge) {
            badge_ = badge;
            redraw();
        }
    }

    bool TextTool::edit(const NodeRef& text, const std::optional<BLPoint>& at, const std::string& returnTo) {
        if (!editor_.begin(text)) {
            return false;
        }
        returnTo_ = returnTo;
        setBadge(std::string());
        if (at.has_value()) {
            editor_.pressAt(*at, false);
        }
        context_.say(kEditingHint);
        return true;
    }

    void TextTool::finishEditing() {
        if (!editor_.active()) {
            return;
        }
        const NodeRef text = editor_.text();
        const std::string returnTo = std::exchange(returnTo_, std::string());
        selecting_ = false;
        editor_.finish();
        SketchDocument& document = context_.document;
        if (document.isText(text)) {
            context_.selection.selectNodes({document.outlineNodeOf(document.textNodeOf(text))}, SelectionModel::Combine::Replace);
            context_.say(document.itemLabel(text));
        } else if (!context_.selection.empty()) {
            context_.selection.clear();
        }
        if (!returnTo.empty()) {
            context_.runCommand("tool." + returnTo);
        }
    }

    void TextTool::dropEditing() {
        editor_.drop();
        returnTo_.clear();
        selecting_ = false;
        setBadge(std::string());
    }

    void TextTool::activate() {
        setBadge(std::string());
    }

    void TextTool::cancel() {
        BoxDragTool::cancel();
        returnTo_.clear();
        finishEditing();
        setBadge(std::string());
    }

    void TextTool::stepText(bool forward) {
        if (forward) {
            editor_.redo();
        } else {
            editor_.undo();
        }
    }

    void TextTool::focusLost(bool windowOnly) {
        selecting_ = false;
        if (windowOnly) {
            editor_.setCaretShown(false);
        } else {
            returnTo_.clear();
            finishEditing();
        }
    }

    bool TextTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        const NodeRef under = textUnder(event.document);
        if (editor_.active() && under != editor_.text()) {
            finishEditing();
            if (!under.valid()) {
                return true;
            }
        }
        if (editor_.active()) {
            editor_.pressAt(event.document, (event.keys & kmShift) != 0);
            selecting_ = true;
            return true;
        }
        if (under.valid()) {
            selecting_ = edit(under, event.document);
            return true;
        }
        setBadge(std::string());
        pressAt_ = event.document;
        return BoxDragTool::inputDown(event);
    }

    bool TextTool::inputDoubleClick(const ToolEvent& event) {
        if (editor_.active() && textUnder(event.document) == editor_.text()) {
            editor_.selectWordAt(event.document);
            return true;
        }
        return false;
    }

    void TextTool::inputMove(const ToolEvent& event) {
        if (selecting_) {
            if ((event.buttons & mbmLeftButton) != 0) {
                editor_.pressAt(event.document, true);
            } else {
                selecting_ = false;
            }
            return;
        }
        BoxDragTool::inputMove(event);
        if (BoxDragTool::busy() || !context_.documentOpen() || context_.graphShown()) {
            return;
        }
        const NodeRef under = textUnder(event.document);
        if (editor_.active()) {
            setBadge(under.valid() && under != editor_.text() ? "edit text" : std::string());
            return;
        }
        const std::string before = badge_;
        const NodeRef curve = under.valid() ? kNoNode : curveUnder(event.document);
        if (curve != curve_) {
            curve_ = curve;
            redraw();
        }
        const std::vector<NodeRef> along = curve.valid() ? context_.document.textsOn(curve) : std::vector<NodeRef>();
        const NodeRef edited = !along.empty() ? along.back() : under;
        setBadge(!along.empty() || (under.valid() && context_.document.isPathText(under)) ? "edit path text"
                 : under.valid()                                                         ? "edit text"
                 : curve.valid()                                                         ? "text on path"
                                                                                         : "click to type");
        if (badge_ != before) {
            context_.say(edited.valid()  ? "Text: click to edit " + context_.document.itemLabel(edited)
                         : curve.valid() ? "Text: click to type along " + context_.document.itemLabel(curve)
                                         : std::string(kHint));
        }
    }

    void TextTool::inputUp(const ToolEvent& event) {
        if (selecting_) {
            selecting_ = false;
            return;
        }
        BoxDragTool::inputUp(event);
    }

    bool TextTool::keyDown(const ToolKeyEvent& event) {
        if (!editor_.active()) {
            return BoxDragTool::keyDown(event);
        }
        if (event.vk == vkEscape || (event.vk == vkReturn && (event.mask & kmCtrl) != 0)) {
            finishEditing();
            return true;
        }
        return editor_.keyDown(event);
    }

    std::optional<CursorKind> TextTool::cursorAt(const ToolEvent& event) const {
        return selecting_ || textUnder(event.document).valid() ? CursorKind::IBeam : CursorKind::Cross;
    }

    // ---- A new text ----

    jitnodes::Matrix2D TextTool::boxSpace() {
        return context_.document.contentToDocument(context_.document.drawingTarget(context_.selection, false));
    }

    void TextTool::finishClick(const BLPoint& at) {
        if (const NodeRef curve = curveUnder(pressAt_); curve.valid()) {
            const std::vector<NodeRef> along = context_.document.textsOn(curve);
            if (along.empty()) {
                create(0.0, 0.0, std::nullopt, context_.document.textOnPathAt(curve, pressAt_));
            } else if (!edit(along.back(), pressAt_)) {
                context_.say(context_.document.itemLabel(along.back()) + " cannot be edited now");
            }
            return;
        }
        const auto [x, y] = boxSpace().inverse().apply(at.x, at.y);
        create(x, y, std::nullopt);
    }

    void TextTool::finishBox(const BLBox& box) {
        create(box.x0, box.y0, BLSize(box.x1 - box.x0, box.y1 - box.y0));
    }

    void TextTool::create(double x, double y, const std::optional<BLSize>& box, const std::optional<SketchDocument::TextOnPath>& path) {
        SketchDocument& document = context_.document;
        UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        try {
            const NodeRef planned = document.drawingTarget(context_.selection, false);
            if (planned.valid() && document.itemLocked(planned)) {
                context_.say("'" + document.node(planned).name() + "' is locked: unlock it to type in it");
                return;
            }
            SketchDocument::PathLook look = context_.settings.nextShapeLook();
            if (!look.hasFill) {
                look.fill = look.hasStroke ? look.stroke : Color(0.0f, 0.0f, 0.0f, 1.0f);
            }
            look.hasFill = true;
            look.hasStroke = false;
            const NodeRef target = document.drawingTarget(context_.selection);
            const NodeRef made = document.addText(target, std::string(), float(x), float(y), std::string(), kNewTextSize, look, std::string(), box, path);
            context_.selection.selectNodes({document.outlineNodeOf(document.textNodeOf(made))}, SelectionModel::Combine::Replace);
            if (editor_.begin(made, true, mark)) {
                returnTo_.clear();
                context_.say(kEditingHint);
            }
        } catch (const std::runtime_error& problem) {
            undo.rollbackTo(mark);
            context_.say(problem.what());
        }
    }

    // ---- Drawing ----

    void TextTool::paintBox(BLContext& ctx, const BLBox& box, const BLPoint&, double) const {
        const jitnodes::Matrix2D& m = space();
        const auto at = [&](double x, double y) {
            const auto [dx, dy] = m.apply(x, y);
            return context_.canvas.toView(BLPoint(dx, dy));
        };
        BLPath path;
        path.move_to(at(box.x0, box.y0));
        path.line_to(at(box.x1, box.y0));
        path.line_to(at(box.x1, box.y1));
        path.line_to(at(box.x0, box.y1));
        path.close();
        ctx.set_stroke_width(1.0);
        ctx.stroke_path(path, BLRgba32(Theme::argb(Theme::current().accent)));
        const std::string size = sizetext::format(context_.document, (box.x1 - box.x0) * m.scaleX()) + " \xC3\x97 " +
                                 sizetext::format(context_.document, (box.y1 - box.y0) * m.scaleY());
        boxhandles::paintReadout(ctx, size, BLPoint(double(pointer().x), double(pointer().y)));
    }

    void TextTool::paintOverlay(BLContext& ctx) const {
        if (editor_.active()) {
            if (context_.settings.showTypeGuides) {
                paintTypeGuides(ctx, context_, editor_.text());
            }
            editor_.paint(ctx);
            paintTextOverflow(ctx, context_, editor_.text());
        } else {
            BoxDragTool::paintOverlay(ctx);
        }
        if (!badge_.empty() && !BoxDragTool::busy()) {
            paintTextCurve(ctx, context_, curve_, 3.0);
            boxhandles::paintReadout(ctx, badge_, BLPoint(double(pointer().x), double(pointer().y)));
        }
    }

    void paintTextOverflow(BLContext& ctx, const ToolContext& context, const NodeRef& text) {
        SketchDocument& document = context.document;
        if (!document.isAreaText(text) || !textLayoutOf(document.node(document.textNodeOf(text))).overflows()) {
            return;
        }
        const BLBox box = document.textBox(text);
        const auto [x, y] = document.textToDocument(text).apply(box.x1, box.y1);
        const BLPoint corner = context.canvas.toView(BLPoint(x, y));
        const double middle = corner.x + 13.0, centre = corner.y - 6.0;   // clear of the corner's handle
        const BLRgba32 red(Theme::argb(Theme::current().danger));
        ctx.set_stroke_width(1.5);
        ctx.stroke_rect(BLRect(middle - 5.0, centre - 5.0, 10.0, 10.0), red);
        ctx.stroke_line(BLPoint(middle - 3.0, centre), BLPoint(middle + 3.0, centre), red);
        ctx.stroke_line(BLPoint(middle, centre - 3.0), BLPoint(middle, centre + 3.0), red);
        ctx.set_stroke_width(1.0);
    }

}
