#include "curvy/ui/widgets/numberscrubber.h"

#include <newui/cursor.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    namespace {
        // The step for the modifier keys held (newui::kmShift / kmCtrl bits): unit, unit / 10, unit / 100.
        double stepFor(double unit, std::uint32_t keys) {
            const bool shift = (keys & newui::kmShift) != 0, ctrl = (keys & newui::kmCtrl) != 0;
            if (shift && ctrl) {
                return unit / 100.0;
            }
            if (shift) {
                return unit / 10.0;
            }
            return unit;
        }

        // `value` rounded to a multiple of `step` (and cleaned of binary noise: 0.30000000000000004 -> 0.3).
        double roundToStep(double value, double step) {
            if (!(step > 0.0)) {
                return value;
            }
            double snapped = std::round(value / step) * step;
            return std::round(snapped * 1e6) / 1e6;
        }
    }

    void ScrubDrag::start(float x, double value) {
        active_ = true;
        changed_ = false;
        lastX_ = x;
        raw_ = shown_ = value;
    }

    std::optional<double> ScrubDrag::move(float x, std::uint32_t keys, double unit, double minimum, double maximum) {
        if (!active_) {
            return std::nullopt;
        }
        double step = stepFor(unit, keys);
        raw_ += double(x - lastX_) * step;
        lastX_ = x;
        raw_ = std::max(minimum, std::min(maximum, raw_));
        double value = std::max(minimum, std::min(maximum, roundToStep(raw_, step)));
        if (value == shown_) {
            return std::nullopt;
        }
        shown_ = value;
        changed_ = true;
        return value;
    }

    bool ScrubDrag::stop() {
        active_ = false;
        return changed_;
    }

    bool NumberScrubber::press(float x) {
        double value = 0.0;
        if (!onBegin.syncCallFirst(*this, value).handled()) {
            return false;
        }
        drag_.start(x, value);
        return true;
    }

    void NumberScrubber::move(float x, std::uint32_t keys, double unit, double minimum, double maximum) {
        onUnit.syncCallFirst(*this, unit);
        if (const std::optional<double> value = drag_.move(x, keys, unit, minimum, maximum)) {
            onChange(*this, *value);
        }
    }

    void NumberScrubber::release() {
        onEnd(*this, drag_.stop());
    }

    NumberScrubber::NumberScrubber(newui::View& view, double unit, double minimum, double maximum)
        : unit_(unit), minimum_(minimum), maximum_(maximum) {
        view.setCursor(newui::Cursor(newui::CursorKind::SizeWE));
        connect(view.onMouseDown, [this](newui::View&, const newui::Point& at, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & newui::mbmLeftButton) == 0 || !press(at.x)) {
                return newui::SyncReturn::Ignored;
            }
            return newui::SyncReturn::Handled;
        });
        connect(view.onMouseMove, [this](newui::View&, const newui::Point& at, std::uint32_t, std::uint32_t keys) {
            if (!drag_.active()) {
                return newui::SyncReturn::Ignored;
            }
            move(at.x, keys, unit_, minimum_, maximum_);
            return newui::SyncReturn::Handled;
        });
        connect(view.onMouseUp, [this](newui::View&, const newui::Point&, std::uint32_t, std::uint32_t) {
            if (!drag_.active()) {
                return newui::SyncReturn::Ignored;
            }
            release();
            return newui::SyncReturn::Handled;
        });
    }

    NumberScrubber* NumberScrubber::attach(newui::View& view, double unit, double minimum, double maximum) {
        return view.createOwned<NumberScrubber>(view, unit, minimum, maximum);
    }

}
