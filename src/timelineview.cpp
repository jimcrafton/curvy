#include "curvy/timelineview.h"

#include "curvy/theme.h"

#include <newui/bundle.h>
#include <newui/layout.h>
#include <newui/rootview.h>
#include <newui/uicolormanager.h>
#include <newui/utils.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {
        template <typename T>
        T* find(View& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("TimelineView: timeline.newui has no ") + name);
            }
            return found;
        }

        std::string rateText(double fps) {
            char text[32];
            std::snprintf(text, sizeof(text), "%g", std::round(fps * 1000.0) / 1000.0);
            return text;
        }
    }

    TimelineView::TimelineView(SubView& parent) {
        View* loaded = Bundle::instance().loadView("timeline");
        view_ = dynamic_cast<SubView*>(loaded);
        if (view_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("TimelineView: Resources/timeline.newui did not load");
        }
        view_->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        View* box = find<View>(*view_, "timelineBox");
        connect(view_->onSizeChanged, [box](View&, const Size& size) {
            box->setDesiredSize(size);
            box->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Ignored;
        });
        parent.addChild(view_);
        play_ = find<Button>(*view_, "timelinePlay");
        loop_ = find<Button>(*view_, "timelineLoop");
        autoKey_ = find<Button>(*view_, "timelineAutoKey");
        field_ = find<TextField>(*view_, "timelineFrame");
        range_ = find<Label>(*view_, "timelineRange");
        loop_->setToggleButton(true);
        autoKey_->setToggleButton(true);
        for (const char* later : {"timelineCrumb", "timelineNormalise", "timelineFit", "timelineReadout"}) {
            find<View>(*view_, later)->setVisible(false);
        }
        caption_ = find<Label>(*view_, "timelineSelectionCaption");
        caption_->setText("");
        for (SubView* child : find<View>(*view_, "timelineBar")->childViews()) {
            if (auto* control = dynamic_cast<Control*>(child)) {
                barControls_.push_back(control);
            }
        }
        barControls_.push_back(caption_);

        headers_ = new TimelineHeaders();
        lanes_ = new TimelineLanes();
        fill(*find<View>(*view_, "timelineHeaders"), *headers_);
        fill(*find<View>(*view_, "timelineRows"), *lanes_);
        headers_->show(&shown_);
        lanes_->show(&shown_);
        for (TimelineRowsBase* part : {static_cast<TimelineRowsBase*>(headers_), static_cast<TimelineRowsBase*>(lanes_)}) {
            connect(part->onScroll, [this](TimelineRowsBase&, float pixels) {
                scrollBy(pixels);
                return SyncReturn::Handled;
            });
            connect(part->onSizeChanged, [this](View&, const Size&) {
                scrollBy(0.0f);   // a taller view may show rows that were scrolled past
                return SyncReturn::Ignored;
            });
        }
        connect(headers_->onToggle, [this](TimelineHeaders&, std::size_t row) {
            if (row < shown_.rows.size()) {
                const TimelineRow toggled = shown_.rows[row];
                onRowToggled(*this, toggled);
                onUsed(*this);
            }
            return SyncReturn::Handled;
        });

        ruler_ = new TimelineRuler();
        fill(*find<View>(*view_, "timelineRuler"), *ruler_);
        connect(ruler_->onFrameChosen, [this](TimelineRuler&, int frame) {
            onFrameChosen(*this, frame);
            return SyncReturn::Handled;
        });
        connect(ruler_->onScrubEnded, [this](TimelineRuler&) {
            onUsed(*this);
            return SyncReturn::Handled;
        });
        for (View* part : {static_cast<View*>(ruler_), static_cast<View*>(headers_), static_cast<View*>(lanes_)}) {
            connect(part->onMouseMove, [this, part](View&, const Point& pt, std::uint32_t, std::uint32_t) {
                pointer_ = part->mapTo(*view_, pt);
                return SyncReturn(SyncReturn::Ignored);
            });
        }

        struct Binding {
            const char* button;
            Action action;
        };
        for (const Binding& binding : {Binding{"timelineFirst", Action::First}, Binding{"timelinePrev", Action::Previous},
                                       Binding{"timelinePlay", Action::PlayStop}, Binding{"timelineNext", Action::Next},
                                       Binding{"timelineLast", Action::Last}, Binding{"timelineLoop", Action::Loop},
                                       Binding{"timelineKey", Action::Key}, Binding{"timelineAutoKey", Action::AutoKey}}) {
            connect(find<Button>(*view_, binding.button)->onClick, [this, action = binding.action](Control&) {
                onAction(*this, action);
                show(state_);   // a toggle button flips itself on the click; the state says what it is
                onUsed(*this);
                return SyncReturn::Handled;
            });
        }
        connect(field_->onReturnPressed, [this](TextField&) {
            readFrame();
            onUsed(*this);
            return SyncReturn::Handled;
        });
        connect(field_->onLostFocus, [this](View&) {
            readFrame();
            return SyncReturn::Handled;
        });
        connect(UIColorManager::instance().onThemeChanged, [this](UIColorManager&) {
            restyle();
            return SyncReturn::Ignored;
        });
        restyle();
    }

    void TimelineView::fill(View& placeholder, SubView& content) {
        auto* host = dynamic_cast<SubView*>(&placeholder);
        if (host == nullptr) {
            throw std::runtime_error("TimelineView: a placeholder in timeline.newui is not a SubView");
        }
        host->addChild(&content);
        content.setBounds(Rect(0.0f, 0.0f, host->bounds().width(), host->bounds().height()));
        connect(host->onSizeChanged, [&content](View&, const Size& size) {
            content.setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Ignored;
        });
    }

    void TimelineView::show(const TimelineState& state) {
        state_ = state;
        updating_ = true;
        play_->setText(state.playing ? "Stop" : "Play");
        loop_->setChecked(state.loop);
        autoKey_->setChecked(state.autoKey);
        for (Control* control : barControls_) {
            control->setEnabled(state.documentOpen);
        }
        const std::wstring text = utf8ToWide(std::to_string(state.frame));
        if (field_->text() != text) {
            field_->setText(text);
        }
        range_->setText("/ " + std::to_string(state.range.last) + "  " + rateText(state.fps) + " fps");
        ruler_->show(state);
        shown_.state = state;
        headers_->style().markDirty();
        lanes_->style().markDirty();
        updating_ = false;
    }

    void TimelineView::showRows(std::vector<TimelineRow> rows, std::vector<TimelineRowValue> values, const std::string& caption) {
        shown_.rows = std::move(rows);
        shown_.values = std::move(values);
        caption_->setText(caption);
        scrollBy(0.0f);
        headers_->style().markDirty();
        lanes_->style().markDirty();
    }

    void TimelineView::showSelection(std::set<KeyRef> selected) {
        shown_.selected = std::move(selected);
        lanes_->style().markDirty();
    }

    void TimelineView::showValues(std::vector<TimelineRowValue> values) {
        shown_.values = std::move(values);
        headers_->style().markDirty();
    }

    void TimelineView::scrollBy(float pixels) {
        const float content = float(shown_.rows.size()) * TimelineRowsBase::kRowHeight;
        const float room = (std::max)(content - lanes_->bounds().height(), 0.0f);
        const float scroll = std::clamp(shown_.scroll + pixels, 0.0f, room);
        if (scroll != shown_.scroll) {
            shown_.scroll = scroll;
            headers_->style().markDirty();
            lanes_->style().markDirty();
        }
    }

    void TimelineView::readFrame() {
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

    std::optional<Point> TimelineView::pointer() const {
        const RootView* root = view_->rootView();
        if (!pointer_ || root == nullptr) {
            return std::nullopt;
        }
        for (const View* at = root->hoveredSubView(); at != nullptr; at = at->parent()) {
            if (at == view_) {
                return pointer_;
            }
        }
        return std::nullopt;
    }

    void TimelineView::restyle() {
        const Theme& theme = Theme::current();
        field_->style().setBackgroundColor(Color(Theme::argb(theme.bgApp), true));
        field_->setTextColor(BLRgba32(Theme::argb(theme.accent)));
        ruler_->style().markDirty();
        headers_->style().markDirty();
        lanes_->style().markDirty();
    }

}
