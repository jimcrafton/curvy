#include "curvy/ui/timeline/timelinepanel.h"

#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/utils.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kContentHeight = 172.0f;
        constexpr const char* kFields[] = {"timelineStart", "timelineEnd", "timelineFps", "timelineWorkStart", "timelineWorkEnd"};
        constexpr const char* kCaptions[] = {"timelineStartCaption", "timelineEndCaption", "timelineFpsCaption", "timelineWorkStartCaption",
                                             "timelineWorkEndCaption"};
    }

    TimelinePanel::TimelinePanel() : Panel("timeline", "Frame range") {
        View* loaded = Bundle::instance().loadView("timelinePanel");
        auto* content = dynamic_cast<SubView*>(loaded);
        if (content == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("TimelinePanel: Resources/timelinePanel.newui did not load");
        }
        body().addChild(content);
        SubView* box = dynamic_cast<SubView*>(content->findView("timelinePanelBox"));
        for (int i = 0; i < kSettings; ++i) {
            fields_[i] = dynamic_cast<TextField*>(content->findView(kFields[i]));
            auto* caption = dynamic_cast<Label*>(content->findView(kCaptions[i]));
            if (box == nullptr || fields_[i] == nullptr || caption == nullptr) {
                throw std::runtime_error("TimelinePanel: timelinePanel.newui lacks a view it should have");
            }
            caption->setTextRole("MutedText");
            fields_[i]->caret().setColor(Theme::current().textColor());
            connect(fields_[i]->onReturnPressed, [this, setting = Setting(i)](TextField&) {
                read(setting);
                onUsed(*this);
                return SyncReturn::Handled;
            });
            connect(fields_[i]->onLostFocus, [this, setting = Setting(i)](View&) {
                read(setting);
                return SyncReturn::Handled;
            });
        }
        autoKey_ = dynamic_cast<Toggle*>(content->findView("timelinePanelAutoKey"));
        auto* autoKeyCaption = dynamic_cast<Label*>(content->findView("timelinePanelAutoKeyCaption"));
        if (autoKey_ == nullptr || autoKeyCaption == nullptr) {
            throw std::runtime_error("TimelinePanel: timelinePanel.newui lacks a view it should have");
        }
        connect(autoKey_->onCheckedChanged, [this](Toggle& toggle) {
            if (!updating_) {
                onAutoKeyChosen(*this, toggle.isChecked());
                onUsed(*this);
            }
            return SyncReturn::Handled;
        });
        body().onSizeChanged += [this, content, box](View&, const Size&) {
            const float width = body().bounds().width();
            content->setBounds(Rect(0.0f, 0.0f, width, kContentHeight));
            box->setBounds(Rect(0.0f, 0.0f, width, kContentHeight));
            body().setContentSize(Size(width, kContentHeight));
            return SyncReturn::Ignored;
        };
        setPreferredBodyHeight(kContentHeight);
    }

    std::string TimelinePanel::textOf(Setting setting) const {
        switch (setting) {
            case Setting::Start:
                return std::to_string(state_.range.first);
            case Setting::End:
                return std::to_string(state_.range.last);
            case Setting::Rate: {
                char text[32];
                std::snprintf(text, sizeof(text), "%g", state_.fps);
                return text;
            }
            case Setting::WorkStart:
                return state_.work ? std::to_string(state_.work->first) : std::string();
            case Setting::WorkEnd:
                return state_.work ? std::to_string(state_.work->last) : std::string();
        }
        return {};
    }

    void TimelinePanel::show(const TimelineState& state) {
        state_ = state;
        updating_ = true;
        for (int i = 0; i < kSettings; ++i) {
            const std::u16string text = utf8ToUtf16(textOf(Setting(i)));
            if (fields_[i]->text() != text) {
                fields_[i]->setText(text);
            }
        }
        if (autoKey_->isChecked() != state.autoKey) {
            autoKey_->setChecked(state.autoKey);
        }
        for (TextField* field : fields_) {
            field->setEnabled(state.documentOpen);
        }
        autoKey_->setEnabled(state.documentOpen);
        updating_ = false;
    }

    void TimelinePanel::read(Setting setting) {
        if (updating_) {
            return;
        }
        const std::string text = utf16ToUtf8(fields_[int(setting)]->text());
        if (text == textOf(setting)) {
            return;
        }
        char* end = nullptr;
        const double number = std::strtod(text.c_str(), &end);
        const bool isNumber = end != text.c_str() && std::isfinite(number);
        const bool work = setting == Setting::WorkStart || setting == Setting::WorkEnd;
        if (!isNumber && !(work && text.empty())) {
            show(state_);
            return;
        }
        onSettingChosen(*this, setting, isNumber ? std::optional<double>(std::clamp(number, -1.0e9, 1.0e9)) : std::nullopt);
    }

}
