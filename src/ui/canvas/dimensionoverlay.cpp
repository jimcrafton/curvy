#include "curvy/ui/canvas/dimensionoverlay.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/pathoverlay.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/services/settings.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"
#include "curvy/base/units.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPillHeight = 18.0f;
        constexpr float kPillPad = 6.0f;
        constexpr float kGap = 8.0f;
        constexpr float kMinBoxPixels = 24.0f;

        BLRgba32 rgb(std::uint32_t value, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(value, alpha)); }

        // A scrub step of one displayed unit is too coarse in metres and too fine in points: the power of ten at or below one point.
        double scrubStep(double pointsPerUnit) {
            return std::pow(10.0, std::floor(std::log10(1.0 / pointsPerUnit)));
        }

    }

    DimensionOverlay::DimensionOverlay(ToolContext context)
        : context_(std::move(context)), editor_(context_.document, context_.selection), points_(context_.document, context_.selection) {
    }

    Quantity DimensionOverlay::quantityOf(const Label& label) {
        return label.point && label.point->kind == PointDimension::Kind::HandleAngle ? Quantity::Angle : Quantity::Length;
    }

    void DimensionOverlay::setAnimating() {
        points_.setAnimating(context_.settings.workspaceKind == Settings::WorkspaceKind::Animate);
    }

    void DimensionOverlay::beginScrub(const Label& label, float x) {
        setAnimating();
        if (label.point ? !points_.begin(*label.point) : !editor_.begin(label.item.kind)) {
            context_.say(label.point ? points_.message() : editor_.message());
            return;
        }
        scrubQuantity_ = quantityOf(label);
        scrub_.start(x, units::toDisplay(label.point ? label.point->value : label.item.value, scrubQuantity_, context_.document.units(),
                                         double(context_.document.ppi())));
    }

    bool DimensionOverlay::commitScrub() {
        return points_.editing() ? points_.commit() : editor_.commit();
    }

    void DimensionOverlay::cancelScrub() {
        if (points_.editing()) {
            points_.cancel();
        } else {
            editor_.cancel();
        }
    }

    void DimensionOverlay::endScrub() {
        const bool changed = scrub_.stop();
        if (changed && !abandon_) {
            commitScrub();
        } else {
            cancelScrub();
        }
        context_.canvas.style().markDirty();
    }

    bool DimensionOverlay::shown() const {
        return context_.documentOpen() && !context_.graphShown() && !context_.selection.empty() && context_.canvas.canEditArtwork();
    }

    std::string DimensionOverlay::textFor(const DimensionItem& item) const {
        const DocumentUnits& units = context_.document.units();
        const double shown = units::toDisplay(item.value, Quantity::Length, units, double(context_.document.ppi()));
        const std::string text = units::format(shown, units.length, 2);
        switch (item.kind) {
            case DimensionItem::Kind::Radius:
                return "r " + text;
            case DimensionItem::Kind::CurveLength:
                return "len " + text;
            default:
                return text;
        }
    }

    void DimensionOverlay::addPointLabels() {
        const DocumentUnits& units = context_.document.units();
        const double ppi = double(context_.document.ppi()), zoom = double(context_.canvas.zoom());
        const Font font = uiFont(11.0f);
        for (const PointDimension& item : points_.compute()) {
            const bool angle = item.kind == PointDimension::Kind::HandleAngle;
            if (item.kind == PointDimension::Kind::SegmentLength && item.value * zoom < kMinBoxPixels) {
                continue;
            }
            Label label;
            label.point = item;
            label.item.editable = true;
            label.text = angle ? units::format(units::toDisplay(item.value, Quantity::Angle, units, ppi), units.angle, 1)
                               : units::format(units::toDisplay(item.value, Quantity::Length, units, ppi), units.length, 2);
            const float width = font.measureText(label.text).width + 2.0f * kPillPad;
            const BLPoint at = context_.canvas.toView(item.anchor);
            float x = float(at.x) + kGap, y = float(at.y);
            if (item.kind == PointDimension::Kind::SegmentLength) {
                x = float(at.x) - width * 0.5f;
                y = float(at.y) + kGap;
            } else if (angle) {
                y = float(at.y) - kPillHeight - 1.0f;
            }
            label.rect = Rect(x, y, width, kPillHeight);
            labels_.push_back(label);
        }
    }

    void DimensionOverlay::rebuild() {
        labels_.clear();
        if (!shown()) {
            return;
        }
        if (!context_.selection.points().empty()) {
            addPointLabels();
            return;
        }
        BLBox box;
        const std::vector<DimensionItem> items = editor_.compute();
        if (items.empty() || !editor_.bounds(box)) {
            return;
        }
        const double zoom = double(context_.canvas.zoom());
        const bool wideEnough = (box.x1 - box.x0) * zoom >= kMinBoxPixels;
        const bool tallEnough = (box.y1 - box.y0) * zoom >= kMinBoxPixels;

        const Font font = uiFont(11.0f);
        for (const DimensionItem& item : items) {
            const bool fits = item.kind == DimensionItem::Kind::Height ? tallEnough
                              : item.kind == DimensionItem::Kind::CurveLength ? (wideEnough || tallEnough)
                                                                              : wideEnough;
            if (!fits) {
                continue;
            }
            Label label;
            label.item = item;
            label.text = textFor(item);
            const float width = font.measureText(label.text).width + 2.0f * kPillPad;
            const BLPoint at = context_.canvas.toView(item.anchor);
            float x = float(at.x) - width * 0.5f, y = float(at.y) - kPillHeight * 0.5f;
            switch (item.kind) {
                case DimensionItem::Kind::Width:
                    y = float(at.y) + kGap;
                    break;
                case DimensionItem::Kind::Height:
                    x = float(at.x) + kGap;
                    break;
                case DimensionItem::Kind::CurveLength:
                    x = float(at.x);
                    y = float(at.y) - kPillHeight - kGap;
                    break;
                case DimensionItem::Kind::Radius:
                    break;
            }
            label.rect = Rect(x, y, width, kPillHeight);
            labels_.push_back(label);
        }
    }

    const std::vector<DimensionOverlay::Label>& DimensionOverlay::labels() {
        rebuild();
        return labels_;
    }

    std::optional<std::size_t> DimensionOverlay::labelAt(const Point& view, bool editableOnly) {
        rebuild();
        for (std::size_t i = labels_.size(); i > 0; --i) {
            const Label& label = labels_[i - 1];
            if (label.rect.contains(view) && (!editableOnly || label.item.editable)) {
                return i - 1;
            }
        }
        return std::nullopt;
    }

    const std::vector<DimensionEditor::PivotMark>& DimensionOverlay::pivotMarks() {
        marks_.clear();
        if (shown() && context_.selection.points().empty()) {
            marks_ = editor_.pivots();  // read live, so a mark being dragged is drawn where the graph now has it
        }
        return marks_;
    }

    std::optional<std::size_t> DimensionOverlay::pivotAt(const Point& view) {
        return boxhandles::pivotAt(pivotMarks(), context_.canvas.toDocument(view), double(context_.canvas.zoom()));
    }

    bool DimensionOverlay::press(const Point& view) {
        const std::optional<std::size_t> hit = labelAt(view);
        if (!hit.has_value()) {
            const std::optional<std::size_t> mark = pivotAt(view);
            if (!mark.has_value()) {
                return false;
            }
            if (!editor_.beginPivotMove(marks_[*mark])) {
                context_.say(editor_.message());
                return true;
            }
            pivotDrag_ = true;
            return true;
        }
        const Label label = labels_[*hit];
        if (label.item.editable) {
            beginScrub(label, view.x);
        }
        return true;
    }

    void DimensionOverlay::move(const Point& view, std::uint32_t keys) {
        if (pivotDrag_) {
            editor_.previewPivotMove(context_.canvas.toDocument(view));
            context_.canvas.style().markDirty();
            return;
        }
        if (!scrub_.active()) {
            return;
        }
        aboutPivot_ = (keys & kmAlt) != 0;
        const double scale = units::displayScale(scrubQuantity_, context_.document.units(), double(context_.document.ppi()));
        const std::optional<double> value = scrub_.move(view.x, keys, scrubStep(scale), scrubQuantity_ == Quantity::Angle ? -1e9 : 1e-4, 1e9);
        if (!value.has_value()) {
            return;
        }
        if (points_.editing()) {
            if (!points_.preview(*value * scale)) {
                context_.say(points_.message());
            }
        } else if (!editor_.preview(*value * scale, aboutPivot_)) {
            context_.say(editor_.message());
        }
        context_.canvas.style().markDirty();
    }

    void DimensionOverlay::release() {
        if (pivotDrag_) {
            pivotDrag_ = false;
            if (!abandon_) {
                editor_.commit();
            } else {
                editor_.cancel();
            }
            context_.canvas.style().markDirty();
            return;
        }
        if (scrub_.active()) {
            endScrub();
        }
    }

    bool DimensionOverlay::beginEdit(const Point& view) {
        const std::optional<std::size_t> hit = labelAt(view, true);
        if (!hit.has_value()) {
            return false;
        }
        const Label label = labels_[*hit];
        if (field_ == nullptr) {
            field_ = new DimensionField("dimensionField");
            context_.canvas.addChild(field_);
            fieldCommit_ = field_->onCommit.add([this](DimensionField&, const std::string& text) {
                if (editing_) {
                    commitEdit(text);
                }
                return SyncReturn(SyncReturn::Handled);
            });
            fieldClosed_ = field_->onClosed.add([this](DimensionField&) {
                if (editing_) {
                    closeField();
                }
                return SyncReturn(SyncReturn::Handled);
            });
        }
        const DocumentUnits& units = context_.document.units();
        const Quantity quantity = quantityOf(label);
        const double shown = units::toDisplay(label.point ? label.point->value : label.item.value, quantity, units, double(context_.document.ppi()));
        edited_ = label;
        editing_ = true;
        field_->open(quantity == Quantity::Angle ? units::format(shown, units.angle, 3) : units::format(shown, units.length, 3), label.rect);
        context_.canvas.style().markDirty();
        return true;
    }

    bool DimensionOverlay::commitEdit(const std::string& text) {
        if (!editing_ || !edited_.has_value()) {
            return false;
        }
        const Label label = *edited_;
        const Quantity quantity = quantityOf(label);
        closeField();
        double value = 0.0;
        if (!units::parseQuantity(text, quantity, context_.document.units(), double(context_.document.ppi()), value)) {
            context_.say("'" + text + (quantity == Quantity::Angle ? "' is not an angle" : "' is not a length"));
            return false;
        }
        if (label.point) {
            setAnimating();
            if (!points_.apply(*label.point, value)) {
                context_.say(points_.message().empty() ? "Nothing changed" : points_.message());
                return false;
            }
        } else if (!editor_.apply(label.item.kind, value)) {
            context_.say(editor_.message().empty() ? "Nothing changed" : editor_.message());
            return false;
        }
        context_.canvas.style().markDirty();
        return true;
    }

    void DimensionOverlay::closeField() {
        editing_ = false;
        edited_.reset();
        if (field_ != nullptr) {
            field_->close();
        }
        context_.canvas.style().markDirty();
    }

    void DimensionOverlay::cancelEdit() {
        if (editing_) {
            closeField();
        }
    }

    std::string DimensionOverlay::editText() const {
        return field_ != nullptr ? utf16ToUtf8(field_->text()) : std::string();
    }

    void DimensionOverlay::cancel() {
        if (scrub_.active() || pivotDrag_) {
            abandon_ = true;   // the release below puts the graph back instead of making the undo step
            endScrub();
            abandon_ = false;
        }
        cancelEdit();
    }

    void DimensionOverlay::paintPivots(BLContext& ctx) {
        boxhandles::paintPivots(ctx, pivotMarks(), context_.canvas.toView(BLPoint(0.0, 0.0)), double(context_.canvas.zoom()));
    }

    void DimensionOverlay::paintPoints(BLContext& ctx) const {
        for (const PointSelection& part : context_.selection.points()) {
            const std::optional<PathShape> shape = pathShapeOf(context_.document, part.node);
            if (!shape) {
                continue;
            }
            std::vector<std::pair<PathPoints::Place, bool>> handles;
            for (const Label& label : labels_) {
                if (label.point && label.point->node == shape->node && label.point->kind == PointDimension::Kind::HandleAngle) {
                    handles.emplace_back(label.point->place, label.point->out);
                }
            }
            pathoverlay::paint(ctx, context_.canvas, *shape, handles, &part.anchors);
        }
    }

    void DimensionOverlay::paint(BLContext& ctx) {
        rebuild();
        paintPivots(ctx);
        const bool points = shown() && !context_.selection.points().empty();
        if (points) {
            paintPoints(ctx);
        }
        if (labels_.empty()) {
            return;
        }
        BLBox box;
        if (!points && editor_.bounds(box)) {
            const BLPoint a = context_.canvas.toView(BLPoint(box.x0, box.y0));
            const BLPoint b = context_.canvas.toView(BLPoint(box.x1, box.y1));
            ctx.set_stroke_width(1.0);
            ctx.stroke_rect(BLRect(a.x, a.y, b.x - a.x, b.y - a.y), rgb(Theme::current().dimension, 0xB0));
        }
        const Font font = uiFont(11.0f);
        BLFont* blFont = font.blFont();
        for (const Label& label : labels_) {
            const Rect& r = label.rect;
            ctx.set_fill_style(rgb(Theme::current().dimension, label.item.editable ? 0xE6 : 0xB0));
            ctx.fill_round_rect(BLRoundRect(double(r.left()), double(r.top()), double(r.width()), double(r.height()), 4.0));
            if (blFont != nullptr && blFont->is_valid()) {
                ctx.set_fill_style(rgb(Theme::current().onAccent));
                newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(double(r.left() + kPillPad), double(r.top()) + 13.0)), *blFont, label.text);
            }
        }
    }

}
