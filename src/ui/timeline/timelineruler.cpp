#include "curvy/ui/timeline/timelineruler.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {
        double textWidth(const BLFont& font, const std::string& text) {
            BLGlyphBuffer glyphs;
            glyphs.set_utf8_text(text.c_str(), text.size());
            font.shape(glyphs);
            BLTextMetrics metrics;
            font.get_text_metrics(glyphs, metrics);
            return metrics.advance.x;
        }

        BLRgba32 colour(std::uint32_t rgb, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(rgb, alpha)); }
    }

    TimelineRuler::TimelineRuler() {
        setVisible(true);
        setControlSize(ControlSize::Mini);   // the frame numbers, like the timeline bar
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0 || !state_.documentOpen) {
                return SyncReturn(SyncReturn::Ignored);
            }
            scrubbing_ = true;
            lastPicked_ = state_.frame - 1;   // the first pick is always said, even on the frame shown
            pick(pt.x);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseMove, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (!scrubbing_) {
                return SyncReturn(SyncReturn::Ignored);
            }
            pick(pt.x);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            if (!scrubbing_) {
                return SyncReturn(SyncReturn::Ignored);
            }
            scrubbing_ = false;
            onScrubEnded(*this);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void TimelineRuler::show(const TimelineState& state) {
        state_ = state;
        style().markDirty();
    }

    TimelineScale TimelineRuler::scale() const {
        return TimelineScale::fit(state_.range, getClientBounds().width(), kMargin);
    }

    void TimelineRuler::pick(float x) {
        const int frame = scale().frameAt(x);
        if (frame != lastPicked_) {
            lastPicked_ = frame;
            onFrameChosen(*this, frame);
        }
    }

    void TimelineRuler::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const double top = bounds.top(), height = bounds.height(), bottom = top + height;
        const Theme& theme = Theme::current();
        const TimelineScale at = scale();
        const Font font = uiFont(*this);
        BLFont* base = font.blFont();
        ctx.save();
        ctx.set_fill_style(colour(theme.bgSurface));
        ctx.fill_rect(BLRect(bounds.left(), top, bounds.width(), height));

        const bool live = state_.documentOpen;
        if (live && state_.work) {
            const double from = at.x(state_.work->first), to = at.x(state_.work->last);
            ctx.set_fill_style(colour(0x000000, 0x50));
            ctx.fill_rect(BLRect(bounds.left(), top, (std::max)(from - bounds.left(), 0.0), height));
            ctx.fill_rect(BLRect(to, top, (std::max)(double(bounds.right()) - to, 0.0), height));
            ctx.set_fill_style(colour(theme.accentHover));
            ctx.fill_rect(BLRect(from, top, (std::max)(to - from, 2.0), 4.0));
        }

        const int minor = at.stepFor(5.0f), major = at.stepFor(48.0f);
        const int first = state_.range.first - (state_.range.first % minor + minor) % minor;
        ctx.set_fill_style(colour(theme.textMuted, live ? 255 : 0x60));
        for (int frame = first; frame <= state_.range.last; frame += minor) {
            if (frame < state_.range.first) {
                continue;
            }
            const bool labelled = frame % major == 0;
            const double x = std::floor(at.x(frame)) + 0.5;
            const double tall = labelled ? 9.0 : 4.0;
            ctx.fill_rect(BLRect(x - 0.5, bottom - tall, 1.0, tall));
            if (labelled && base != nullptr && base->is_valid()) {
                const std::string text = std::to_string(frame);
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x + 3.0, top + 4.0 + base->metrics().ascent)), *base, text.c_str(), text.size());
            }
        }
        ctx.set_fill_style(colour(theme.border));
        ctx.fill_rect(BLRect(bounds.left(), bottom - 1.0, bounds.width(), 1.0));
        if (!live) {
            ctx.restore();
            return;
        }

        const double playX = std::floor(at.x(state_.frame)) + 0.5;
        ctx.set_fill_style(colour(theme.accent));
        ctx.fill_rect(BLRect(playX - 0.5, top, 1.0, height));
        if (base != nullptr && base->is_valid()) {
            const std::string text = std::to_string(state_.frame);
            const double width = textWidth(*base, text) + 8.0;
            const double flagHeight = base->metrics().ascent + base->metrics().descent + 2.0;
            const BLRoundRect flag(playX - width * 0.5, top + 5.0, width, flagHeight, 3.0);
            ctx.fill_round_rect(flag);
            ctx.set_fill_style(colour(theme.onAccent));
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(flag.x + 4.0, flag.y + 1.0 + base->metrics().ascent)), *base, text.c_str(), text.size());
        }
        ctx.restore();
    }

}
