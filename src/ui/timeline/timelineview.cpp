#include "curvy/ui/timeline/timelineview.h"

#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/layout.h>
#include <newui/mouse_constants.h>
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

    TimelineView::TimelineView() {
        setVisible(true);
        setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        View* loaded = Bundle::instance().loadView("timeline");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("TimelineView: Resources/timeline.newui did not load");
        }
        addChild(content_);
        content_->style().backgroundFill().setKind(gfx::PaintKind::None);
        View* box = find<View>(*content_, "timelineBox");
        connect(onSizeChanged, [this, box](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            box->setDesiredSize(size);
            box->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Ignored;
        });
        play_ = find<Button>(*content_, "timelinePlay");
        loop_ = find<Button>(*content_, "timelineLoop");
        autoKey_ = find<Button>(*content_, "timelineAutoKey");
        layer_ = find<Button>(*content_, "timelineLayer");
        key_ = find<Button>(*content_, "timelineKey");
        camera_ = find<Button>(*content_, "timelineCamera");
        camera_->setToggleButton(true);
        camera_->setVisible(false);
        effects_ = find<Button>(*content_, "timelineEffects");
        effects_->setToggleButton(true);
        effects_->setVisible(false);
        motionBlur_ = find<Button>(*content_, "timelineMotionBlur");
        motionBlur_->setToggleButton(true);
        motionBlur_->setVisible(false);
        field_ = find<TextField>(*content_, "timelineFrame");
        range_ = find<Label>(*content_, "timelineRange");
        loop_->setToggleButton(true);
        autoKey_->setToggleButton(true);
        crumb_ = find<View>(*content_, "timelineCrumb");
        normalise_ = find<Button>(*content_, "timelineNormalise");
        fit_ = find<Button>(*content_, "timelineFit");
        readout_ = find<Label>(*content_, "timelineReadout");
        normalise_->setToggleButton(true);
        readout_->setText("");
        for (View* curvesOnly : {crumb_, static_cast<View*>(normalise_), static_cast<View*>(fit_), static_cast<View*>(readout_)}) {
            curvesOnly->setVisible(false);
        }
        caption_ = find<Label>(*content_,"timelineSelectionCaption");
        caption_->setText("");
        for (SubView* child : find<View>(*content_,"timelineBar")->childViews()) {
            if (auto* control = dynamic_cast<Control*>(child)) {
                barControls_.push_back(control);
            }
        }
        barControls_.push_back(caption_);

        headers_ = new TimelineHeaders();
        lanes_ = new TimelineLanes();
        fill(*find<View>(*content_,"timelineHeaders"), *headers_);
        fill(*find<View>(*content_,"timelineRows"), *lanes_);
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
        connect(headers_->onChipPressed, [this](TimelineHeaders&, std::size_t row) {
            if (row < shown_.rows.size()) {
                const CurveId curve = timelinecurves::idOf(shown_.rows[row]);
                setCurveShown(curve, !isCurveShown(curve));
                onUsed(*this);
            }
            return SyncReturn::Handled;
        });
        connect(headers_->onCurveEditRequested, [this](TimelineHeaders&, std::size_t row) {
            if (row < shown_.rows.size()) {
                const CurveId curve = timelinecurves::idOf(shown_.rows[row]);
                setEditedCurve(shown_.edited == curve ? std::nullopt : std::optional<CurveId>(curve));
                onUsed(*this);
            }
            return SyncReturn::Handled;
        });
        connect(lanes_->onReadout, [this](TimelineLanes&, const std::string& text) {
            readout_->setText(text);
            return SyncReturn::Handled;
        });

        ruler_ = new TimelineRuler();
        fill(*find<View>(*content_,"timelineRuler"), *ruler_);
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
                pointer_ = part->mapTo(*this, pt);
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
                                       Binding{"timelineKey", Action::Key}, Binding{"timelineAutoKey", Action::AutoKey},
                                       Binding{"timelineNormalise", Action::Normalise}, Binding{"timelineFit", Action::Fit},
                                       Binding{"timelineLayer", Action::ChooseLayer}, Binding{"timelineCamera", Action::CameraView},
                                       Binding{"timelineEffects", Action::Effects},
                                       Binding{"timelineMotionBlur", Action::MotionBlur}}) {
            connect(find<Button>(*content_,binding.button)->onClick, [this, action = binding.action](Control&) {
                onAction(*this, action);
                show(state_);   // a toggle button flips itself on the click; the state says what it is
                onUsed(*this);
                return SyncReturn::Handled;
            });
        }
        for (const char* part : {"timelineCrumbCanvas", "timelineCrumbSep", "timelineCrumbHere"}) {
            connect(find<View>(*content_,part)->onMouseDown, [this](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
                if ((buttons & mbmLeftButton) == 0) {
                    return SyncReturn(SyncReturn::Ignored);
                }
                onAction(*this, Action::LeaveFullView);
                return SyncReturn(SyncReturn::Handled);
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
        camera_->setChecked(state.cameraView);
        const bool cameraShown = state.documentOpen && state.hasCamera;
        if (camera_->isVisible() != cameraShown) {
            camera_->setVisible(cameraShown);
            effects_->setVisible(cameraShown);
            motionBlur_->setVisible(cameraShown);
            camera_->parent()->updateLayout();
        }
        for (Control* control : barControls_) {
            control->setEnabled(state.documentOpen);
        }
        effects_->setChecked(state.effects);
        effects_->setEnabled(state.documentOpen && state.cameraView);
        motionBlur_->setChecked(state.motionBlur);
        motionBlur_->setEnabled(state.documentOpen && state.cameraView);
        const std::u16string text = utf8ToUtf16(std::to_string(state.frame));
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
        if (shown_.curves) {
            frameNewCurves();
        }
        markRows();
    }

    void TimelineView::markRows() {
        headers_->style().markDirty();
        lanes_->style().markDirty();
    }

    void TimelineView::showCurves(bool curves, bool normalise) {
        const bool entering = curves && !shown_.curves;
        shown_.curves = curves;
        shown_.normalise = normalise;
        normalise_->setChecked(normalise);
        for (View* part : {static_cast<View*>(normalise_), static_cast<View*>(fit_), static_cast<View*>(readout_)}) {
            part->setVisible(curves);
        }
        if (!curves) {
            readout_->setText("");
        }
        if (entering) {
            fitCurves();
        } else if (curves) {
            frameNewCurves();
        }
        if (View* bar = content_->findView("timelineBar")) {
            bar->updateLayout();
        }
        markRows();
    }

    void TimelineView::fitCurves() {
        shown_.ranges.clear();
        shown_.shared.reset();
        frameNewCurves();
        markRows();
    }

    void TimelineView::frameNewCurves() {
        const double fps = shown_.state.fps > 0.0 ? shown_.state.fps : 24.0;
        std::optional<TimelineValueRange> shared;
        for (const TimelineRow& row : shown_.rows) {
            const CurveId id = timelinecurves::idOf(row);
            if (!timelinecurves::isCurve(row)) {
                continue;
            }
            const bool missing = shown_.ranges.count(id) == 0;
            const bool counts = !shown_.shared && shown_.hidden.count(id) == 0;
            if (!missing && !counts) {
                continue;
            }
            const std::optional<TimelineValueRange> extent = timelinecurves::extent(row, shown_.state.range, fps);
            if (!extent) {
                continue;
            }
            if (missing) {
                shown_.ranges[id] = *extent;
            }
            if (counts) {
                shared = shared ? TimelineValueRange{(std::min)(shared->low, extent->low), (std::max)(shared->high, extent->high)} : *extent;
            }
        }
        if (!shown_.shared && shared) {
            shown_.shared = shared;
        }
    }

    void TimelineView::setCurveShown(const CurveId& curve, bool shown) {
        if (shown) {
            shown_.hidden.erase(curve);
        } else {
            shown_.hidden.insert(curve);
            if (shown_.edited == curve) {
                shown_.edited.reset();
            }
        }
        frameNewCurves();
        markRows();
    }

    void TimelineView::setEditedCurve(std::optional<CurveId> curve) {
        shown_.edited = std::move(curve);
        if (shown_.edited) {
            shown_.hidden.erase(*shown_.edited);
        }
        markRows();
    }

    std::string TimelineView::readout() const {
        return readout_->text();
    }

    void TimelineView::setFullView(SubView* over) {
        View* target = over != nullptr ? over : home_;
        if (target == nullptr || parent() == target) {
            return;
        }
        if (home_ == nullptr) {
            home_ = parent();
        }
        setParent(target);
        if (over != nullptr) {
            if (sizedHost_ != over) {
                sizedHost_ = over;
                connect(over->onSizeChanged, [this, over](View&, const Size& size) {
                    if (parent() == over) {
                        setBounds(Rect(0.0f, 0.0f, size.width, size.height));
                    }
                    return SyncReturn::Ignored;
                });
            }
            const Rect client = over->getClientBounds();
            setBounds(Rect(0.0f, 0.0f, client.width(), client.height()));
        } else {
            home_ = nullptr;
        }
        crumb_->setVisible(over != nullptr);
        restyle();
        if (View* bar = content_->findView("timelineBar")) {
            bar->updateLayout();
        }
        style().markDirty();
    }

    bool TimelineView::isFullView() const {
        return home_ != nullptr;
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
        const std::string text = utf16ToUtf8(field_->text());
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
        const RootView* root = rootView();
        if (!pointer_ || root == nullptr) {
            return std::nullopt;
        }
        for (const View* at = root->hoveredSubView(); at != nullptr; at = at->parent()) {
            if (at == this) {
                return pointer_;
            }
        }
        return std::nullopt;
    }

    void TimelineView::showLayer(const std::string& name, std::optional<std::uint32_t> colour, bool locked) {
        const std::string text = "\xE2\x97\x8F " + name + (locked ? " \xC2\xB7 locked" : "") + "  \xE2\x96\xBE";   // ● name · locked ▾
        if (layer_->text() != text) {
            layer_->setText(text);
            const float width = std::ceil(layer_->style().resolvedFont().measureText(text).width) + 24.0f;
            layer_->setDesiredSize(Size((std::max)(width, 70.0f), layer_->desiredSize().height));
            if (layer_->parent() != nullptr) {
                layer_->parent()->updateLayout();
            }
        }
        layerColour_ = colour;
        for (Button* button : {layer_, key_}) {
            if (colour) {
                button->setTextColor(BLRgba32(Theme::argb(*colour)));
            } else {
                button->setTextRole("ControlText");
            }
        }
    }

    void TimelineView::restyle() {
        const Theme& theme = Theme::current();
        field_->style().setBackgroundColor(Color(Theme::argb(theme.bgApp), true));
        field_->setTextColor(BLRgba32(Theme::argb(theme.accent)));
        // Docked, the bar and the header strip show the dock behind them; over the canvas they would show its page and rulers.
        if (isFullView()) {
            style().setBackgroundColor(Color(Theme::argb(theme.bgApp), true));
        } else {
            style().backgroundFill().setKind(gfx::PaintKind::None);
        }
        style().markDirty();
        ruler_->style().markDirty();
        headers_->style().markDirty();
        lanes_->style().markDirty();
    }

}
