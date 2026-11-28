#include "curvy/timelinebar.h"

#include "curvy/theme.h"

#include <newui/bundle.h>
#include <newui/uicolormanager.h>
#include <newui/utils.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {
        template <typename T>
        T* find(View& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("TimelineBar: timelineBar.newui has no ") + name);
            }
            return found;
        }

        Color tint(std::uint32_t rgb, std::uint32_t alpha = 255) { return Color(Theme::argb(rgb, alpha), true); }

        std::string rateText(double fps) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%g fps", fps);
            return buffer;
        }
    }

    TimelineBar::TimelineBar(SubView& parent) {
        View* loaded = Bundle::instance().loadView("timelineBar");
        view_ = dynamic_cast<SubView*>(loaded);
        if (view_ == nullptr) {
            delete loaded;
            throw std::runtime_error("TimelineBar: Resources/timelineBar.newui did not load");
        }
        view_->setDesiredSize(Size(0.0f, kHeight));
        View* box = find<View>(*view_, "timelineBarBox");
        connect(view_->onSizeChanged, [box](View&, const Size& size) {
            box->setBounds(Rect(0.0f, 0.0f, size.width, kHeight));
            return SyncReturn::Ignored;
        });
        parent.addChild(view_);
        play_ = find<Button>(*view_, "timelinePlay");
        field_ = find<TextField>(*view_, "timelineFrame");
        scrub_ = find<Slider>(*view_, "timelineScrub");
        end_ = find<Label>(*view_, "timelineEnd");
        rate_ = find<Label>(*view_, "timelineFps");

        struct Binding {
            const char* button;
            Action action;
        };
        for (const Binding& binding : {Binding{"timelineFirst", Action::First}, Binding{"timelinePrev", Action::Previous},
                                       Binding{"timelinePlay", Action::PlayStop}, Binding{"timelineNext", Action::Next},
                                       Binding{"timelineLast", Action::Last}}) {
            connect(find<Button>(*view_, binding.button)->onClick, [this, action = binding.action](Control&) {
                onAction(*this, action);
                onUsed(*this);
                return SyncReturn::Handled;
            });
        }
        scrub_->setInteger(true);
        connect(scrub_->onValueChanged, [this](Slider&) {
            if (!updating_) {
                onFrameChosen(*this, int(std::lround(scrub_->value())));
            }
            return SyncReturn::Handled;
        });
        for (View* part : {static_cast<View*>(scrub_), static_cast<View*>(scrub_->thumb())}) {
            connect(part->onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
                onUsed(*this);
                return SyncReturn::Ignored;
            });
        }
        connect(field_->onReturnPressed, [this](TextField&) {
            readField();
            onUsed(*this);
            return SyncReturn::Handled;
        });
        connect(field_->onLostFocus, [this](View&) {
            readField();
            return SyncReturn::Handled;
        });
        connect(UIColorManager::instance().onThemeChanged, [this](UIColorManager&) {
            restyle();
            return SyncReturn::Ignored;
        });
        restyle();
    }

    void TimelineBar::show(const TimelineState& state) {
        state_ = state;
        updating_ = true;
        play_->setText(state.playing ? "Stop" : "Play");
        const std::wstring text = utf8ToWide(std::to_string(state.frame));
        if (field_->text() != text) {
            field_->setText(text);
        }
        scrub_->setRange(0.0f, float(state.lastFrame));
        scrub_->setValue(float(state.frame));
        end_->setText("/ " + std::to_string(state.lastFrame));
        rate_->setText(rateText(state.fps));
        updating_ = false;
    }

    void TimelineBar::readField() {
        if (updating_) {
            return;
        }
        const std::string text = wideToUtf8(field_->text());
        char* end = nullptr;
        const double number = std::strtod(text.c_str(), &end);
        if (end == text.c_str() || !std::isfinite(number)) {
            show(state_);
            return;
        }
        // Leaving the field untouched must not move a playhead that sits between two frames.
        const int frame = int(std::lround(std::clamp(number, -1.0e9, 1.0e9)));
        if (frame != state_.frame) {
            onFrameChosen(*this, frame);
        }
    }

    void TimelineBar::restyle() {
        const Theme& theme = Theme::current();
        if (View* box = view_->findView("timelineBarBox")) {
            box->style().setBackgroundColor(tint(theme.bgSurface, 0x99));
        }
        for (const char* name : {"timelineFrameCaption", "timelineEnd", "timelineFps"}) {
            if (auto* label = dynamic_cast<Label*>(view_->findView(name))) {
                label->setTextColor(BLRgba32(Theme::argb(theme.textMuted)));
            }
        }
        field_->style().setBackgroundColor(tint(theme.bgApp));
        field_->setTextColor(BLRgba32(Theme::argb(theme.textPrimary)));
    }

}
