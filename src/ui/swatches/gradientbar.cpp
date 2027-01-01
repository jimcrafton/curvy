#include "curvy/ui/swatches/gradientbar.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/uicolormanager.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    GradientBar::GradientBar() {
        setVisible(true);
        setAcceptsFocus(true);   // for Delete
        setDesiredSize(Size(0.0f, 28.0f));
        onMouseDown.add(this, &GradientBar::handleMouseDown);
        onMouseMove.add(this, &GradientBar::handleMouseMove);
        onMouseUp.add(this, &GradientBar::handleMouseUp);
        connect(onKeyDown, [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            const bool removes = (vk == vkDelete || vk == vkBackSpace) && !dragging() && removeSelected();
            return SyncReturn(removes ? SyncReturn::Handled : SyncReturn::Ignored);
        });
    }

    void GradientBar::setStops(const Gradient::Stops& stops, Gradient::Blend blend, bool points) {
        if (dragging() || (stops == stops_ && blend == blend_ && points == points_)) {
            return;
        }
        stops_ = stops;
        blend_ = blend;
        points_ = points;
        selected_ = stops_.empty() ? 0 : (std::min)(selected_, stops_.size() - 1);
        style().markDirty();
    }

    void GradientBar::select(std::size_t index) {
        if (index == selected_ || index >= stops_.size()) {
            return;
        }
        selected_ = index;
        style().markDirty();
        onStopSelected(*this);
    }

    bool GradientBar::removeSelected() {
        if (stops_.size() <= 2 || selected_ >= stops_.size()) {
            return false;
        }
        onDragStarted(*this);
        stops_.erase(stops_.begin() + std::ptrdiff_t(selected_));
        selected_ = (std::min)(selected_, stops_.size() - 1);
        style().markDirty();
        onChanged(*this);
        onDragFinished(*this);
        return true;
    }

    // The bar leaves room below for the markers; the margin keeps the first and last marker inside the view.
    GradientBar::Metrics GradientBar::metrics() const {
        const Rect client = getClientBounds();
        const double margin = kMarkerSize * 0.5 + 1.0;
        Metrics m{};
        m.barLeft = client.left() + margin;
        m.barWidth = (std::max)(1.0, client.width() - 2.0 * margin);
        m.barTop = client.top() + 2.0;
        m.barHeight = (std::max)(1.0, client.height() - kMarkerSize - 5.0);
        m.markerTop = m.barTop + m.barHeight + 2.0;
        return m;
    }

    Point GradientBar::markerPosition(std::size_t index) const {
        const Metrics m = metrics();
        const double offset = points_ ? (double(index) + 0.5) / double(stops_.size()) : stops_.at(index).offset;
        return Point(float(m.barLeft + offset * m.barWidth), float(m.markerTop + kMarkerSize * 0.5));
    }

    Point GradientBar::barPosition(double offset) const {
        const Metrics m = metrics();
        return Point(float(m.barLeft + offset * m.barWidth), float(m.barTop + m.barHeight * 0.5));
    }

    double GradientBar::offsetAt(const Point& pt) const {
        const Metrics m = metrics();
        return std::clamp((double(pt.x) - m.barLeft) / m.barWidth, 0.0, 1.0);
    }

    // The last one painted is on top.
    std::optional<std::size_t> GradientBar::markerAt(const Point& pt) const {
        const double reach = kMarkerSize * 0.5 + 1.0;
        for (std::size_t i = stops_.size(); i > 0; --i) {
            const Point at = markerPosition(i - 1);
            if (std::abs(pt.x - at.x) <= reach && std::abs(pt.y - at.y) <= reach) {
                return i - 1;
            }
        }
        return std::nullopt;
    }

    void GradientBar::startDrag(std::size_t index) {
        dragged_ = stops_.at(index);
        others_ = stops_;
        others_.erase(others_.begin() + std::ptrdiff_t(index));
    }

    SyncReturn GradientBar::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        if ((buttons & mbmLeftButton) == 0 || stops_.empty()) {
            return SyncReturn::Ignored;
        }
        if (RootView* root = rootView()) {
            root->setFocusedSubView(this);
        }
        if (points_) {
            select((std::min)(std::size_t(offsetAt(pt) * double(stops_.size())), stops_.size() - 1));
            return SyncReturn::Handled;
        }
        if (const std::optional<std::size_t> marker = markerAt(pt)) {
            select(*marker);
            onDragStarted(*this);
            startDrag(*marker);
            return SyncReturn::Handled;
        }
        onDragStarted(*this);
        GradientStop added = Gradient::colorAt(stops_, offsetAt(pt), blend_);
        added.offset = offsetAt(pt);
        added.link = 0;
        const auto after = std::upper_bound(stops_.begin(), stops_.end(), added.offset, [](double offset, const GradientStop& stop) { return offset < stop.offset; });
        selected_ = std::size_t(after - stops_.begin());
        stops_.insert(after, added);
        startDrag(selected_);
        style().markDirty();
        onStopSelected(*this);
        onChanged(*this);
        return SyncReturn::Handled;
    }

    SyncReturn GradientBar::handleMouseMove(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        if (!dragging()) {
            return SyncReturn::Ignored;
        }
        const Rect client = getClientBounds();
        const bool off = others_.size() >= 2 && (pt.y < client.top() - kDropDistance || pt.y > client.top() + client.height() + kDropDistance);
        GradientStop moved = *dragged_;
        moved.offset = offsetAt(pt);
        Gradient::Stops now = others_;
        std::size_t index = (std::min)(selected_, now.size() - 1);
        if (!off) {
            const auto after = std::upper_bound(now.begin(), now.end(), moved.offset, [](double offset, const GradientStop& stop) { return offset < stop.offset; });
            index = std::size_t(after - now.begin());
            now.insert(after, moved);
        }
        if (now == stops_) {
            return SyncReturn::Handled;
        }
        stops_ = std::move(now);
        selected_ = index;
        style().markDirty();
        onStopSelected(*this);
        onChanged(*this);
        return SyncReturn::Handled;
    }

    SyncReturn GradientBar::handleMouseUp(View&, const Point&, std::uint32_t, std::uint32_t) {
        if (!dragging()) {
            return SyncReturn::Ignored;
        }
        dragged_.reset();
        others_.clear();
        onDragFinished(*this);
        return SyncReturn::Handled;
    }

    void GradientBar::paint(BLContext& ctx) {
        if (stops_.empty()) {
            return;
        }
        const Metrics m = metrics();
        const BLRect bar(m.barLeft, m.barTop, m.barWidth, m.barHeight);
        ctx.save();
        if (std::any_of(stops_.begin(), stops_.end(), [](const GradientStop& stop) { return stop.a < 1.0f; })) {
            constexpr double kSquare = 6.0;
            ctx.fill_rect(bar, BLRgba32(0xFFFFFFFFu));
            ctx.save();
            ctx.clip_to_rect(bar);
            for (int row = 0; row * kSquare < bar.h; ++row) {
                for (int column = row % 2; column * kSquare < bar.w; column += 2) {
                    ctx.fill_rect(BLRect(bar.x + column * kSquare, bar.y + row * kSquare, kSquare, kSquare), BLRgba32(0xFFC8C8C8u));
                }
            }
            ctx.restore();
        }
        Gradient shown;
        shown.stops = stops_;
        shown.blend = blend_;
        BLGradient gradient(BLLinearGradientValues(bar.x, 0.0, bar.x + bar.w, 0.0));
        const auto rgba = [](const GradientStop& stop) { return Color(stop.r, stop.g, stop.b, stop.a).toBLRgba32(); };
        if (points_) {
            const double field = bar.w / double(stops_.size());
            for (std::size_t i = 0; i < stops_.size(); ++i) {
                ctx.fill_rect(BLRect(bar.x + field * double(i), bar.y, field, bar.h), rgba(stops_[i]));
            }
        } else {
            for (const GradientStop& stop : shown.drawnStops()) {
                gradient.add_stop(stop.offset, rgba(stop));
            }
            ctx.fill_rect(bar, gradient);
        }
        ctx.set_stroke_width(1.0);
        ctx.stroke_rect(BLRect(bar.x - 0.5, bar.y - 0.5, bar.w + 1.0, bar.h + 1.0), UIColorManager::colorFor(UIColorRole::ControlBorder).toBLRgba32());
        for (std::size_t i = 0; i < stops_.size(); ++i) {
            const bool outlined = i == selected_;
            const BLRect marker(double(markerPosition(i).x) - kMarkerSize * 0.5, m.markerTop, kMarkerSize, kMarkerSize);
            GradientStop solid = stops_[i];
            solid.a = 1.0f;
            ctx.fill_rect(marker, rgba(solid));
            ctx.set_stroke_width(outlined ? 2.0 : 1.0);
            ctx.stroke_rect(marker, outlined ? UIColorManager::colorFor(UIColorRole::HighlightBackground).toBLRgba32() : BLRgba32(0xFF333333u));
        }
        ctx.restore();
    }

}
