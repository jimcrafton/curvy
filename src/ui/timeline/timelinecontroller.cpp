#include "curvy/ui/timeline/timelinecontroller.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    TimelineController::TimelineController(WorkspaceContext& context, PanelsController& panels, TimelineView& view, TimelinePanel& panel,
                                           XsheetPanel& xsheet, SelectionModel& selection)
        : context_(context), panels_(panels), view_(view), panel_(panel), xsheet_(xsheet), selection_(selection) {
        rows_ = createOwned<TimelineRowModel>(context.document, selection);
        connect(xsheet_.view().onFrameChosen, [this](XsheetView&, int frame) {
            setFrame(frame);
            return SyncReturn::Handled;
        });
        connect(xsheet_.view().onCellsTyped, [this](XsheetView&, const XsheetEdit& edit) {
            exposeCells(edit.column, edit.first, edit.last, edit.value);
            return SyncReturn::Handled;
        });
        connect(xsheet_.view().onDone, [this](XsheetView&) {
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(rows_->onChanged, [this](Model&) {
            showRows();
            return SyncReturn::Handled;
        });
        connect(view_.onRowToggled, [this](TimelineView&, const TimelineRow& row) {
            if (row.object.valid()) {
                rows_->setOpen(row.object, !row.open);
            }
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onKeyPress, [this](TimelineLanes&, const TimelineKeyPress& press) {
            tapOpensRing_ = pickKeys(press.row, press.frame, press.additive);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onKeyTap, [this](TimelineLanes&, const Point& at) {
            if (tapOpensRing_) {
                tapOpensRing_ = false;
                onRingRequested(*this, at);
            } else {
                onControlUsed(*this);
            }
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onRingRequested, [this](TimelineLanes&, const Point& at) {
            onRingRequested(*this, at);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onKeyDrag, [this](TimelineLanes&, const TimelineKeyDrag& drag) {
            dragKeys(drag);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onKeyDragEnd, [this](TimelineLanes&) {
            endKeyDrag();
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onCurveDrag, [this](TimelineLanes&, const TimelineCurveDrag& drag) {
            dragCurveKeys(drag);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onHandleDrag, [this](TimelineLanes&, const TimelineHandleDrag& drag) {
            dragHandle(drag);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onCurveBox, [this](TimelineLanes&, const TimelineCurveBox& box) {
            if (box.additive) {
                std::vector<KeyRef> keys = selectedKeys();
                keys.insert(keys.end(), box.keys.begin(), box.keys.end());
                setSelectedKeys(keys);
            } else {
                setSelectedKeys(box.keys);
            }
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(view_.lanes().onBoxSelect, [this](TimelineLanes&, const TimelineBox& box) {
            if (box.empty) {
                if (!box.additive) {
                    clearSelectedKeys();
                }
            } else {
                boxKeys(box.firstRow, box.lastRow, box.firstFrame, box.lastFrame, box.additive);
            }
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(selection_.onChanged, [this](Model&) {
            if (!context_.document.isLocked()) {
                rows_->rebuild();
            }
            return SyncReturn::Handled;
        });
        connect(view_.onAction, [this](TimelineView&, TimelineView::Action action) {
            switch (action) {
                case TimelineView::Action::First:
                    goToStart();
                    break;
                case TimelineView::Action::Previous:
                    step(-1);
                    break;
                case TimelineView::Action::PlayStop:
                    togglePlay();
                    break;
                case TimelineView::Action::Next:
                    step(1);
                    break;
                case TimelineView::Action::Last:
                    goToEnd();
                    break;
                case TimelineView::Action::Loop:
                    setLooping(!loop_);
                    break;
                case TimelineView::Action::Key:
                    keySelection();
                    break;
                case TimelineView::Action::AutoKey:
                    setAutoKey(!context_.document.autoKey());
                    break;
                case TimelineView::Action::Normalise:
                    setNormalised(!normalise_);
                    break;
                case TimelineView::Action::Fit:
                    fitCurves();
                    break;
                case TimelineView::Action::LeaveFullView:
                    setFullView(false);
                    break;
                case TimelineView::Action::CameraView:
                    context_.commands.run("camera.view");
                    break;
                case TimelineView::Action::Effects:
                    context_.commands.run("view.cameraEffects");
                    break;
                case TimelineView::Action::MotionBlur:
                    context_.commands.run("view.previewMotionBlur");
                    refresh();   // the button checked itself
                    break;
            }
            return SyncReturn::Handled;
        });
        connect(context_.canvas.onCameraViewChanged, [this](CanvasView&) {
            refresh();
            return SyncReturn::Handled;
        });
        connect(context_.canvas.onEffectsShownChanged, [this](CanvasView&) {
            refresh();
            return SyncReturn::Handled;
        });
        connect(context_.canvas.onExposureChanged, [this](CanvasView&) {
            refresh();
            return SyncReturn::Handled;
        });
        connect(view_.onFrameChosen, [this](TimelineView&, int frame) {
            setFrame(frame);
            return SyncReturn::Handled;
        });
        connect(view_.onUsed, [this](TimelineView&) {
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(context_.document.onTimeMoved, [this](GraphDocument&) {
            refresh();   // a script moves the time too
            view_.showValues(rows_->values());
            return SyncReturn::Handled;
        });
        connect(context_.document.onTimelineChanged, [this](SketchDocument&) {
            refresh();
            return SyncReturn::Handled;
        });
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            // The frame rate is the graph's, so an undo of it arrives here. A load does too, on its worker thread: documentShown follows it.
            bool can = true;
            canMoveTime.syncCall(*this, can);
            if (!context_.document.isLocked() && can) {
                documentChanged();
            }
            return SyncReturn::Handled;
        });
        connect(panel_.onSettingChosen, [this](TimelinePanel&, TimelinePanel::Setting setting, std::optional<double> value) {
            choose(setting, value);
            return SyncReturn::Handled;
        });
        connect(panel_.onUsed, [this](TimelinePanel&) {
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(panel_.onAutoKeyChosen, [this](TimelinePanel&, bool on) {
            setAutoKey(on);
            return SyncReturn::Handled;
        });
        connect(context_.document.onAutoKeyChanged, [this](GraphDocument&) {
            refresh();   // a script sets it too
            return SyncReturn::Handled;
        });
        connect(context_.model.onChanged, [this](Model&) {
            if (context_.model.documentOpen() != documentOpen_) {   // the model changes with every hint; only opening and closing matter here
                stop();
                if (!context_.model.documentOpen()) {
                    setFullView(false);
                }
                refresh();
                showRows();
            }
            return SyncReturn::Ignored;
        });
        refresh();
        rows_->rebuild();
        scriptHost_.timeline = this;
        scriptHost_.document = &context_.document;
        setScriptTimelineHost(&scriptHost_);
    }

    void TimelineController::keySelection() {
        if (selection_.empty()) {
            context_.model.say("Select a shape, layer, group or camera to key it");
            return;
        }
        try {
            const std::size_t keyed = context_.document.keyTransforms(selection_.items(), selection_.transformMode());
            if (keyed == 0) {
                context_.model.say("Nothing to key: it is keyed at this frame already, or is not a shape, layer, group or camera");
            } else {
                context_.model.say("Keyed " + std::to_string(keyed) + (keyed == 1 ? " transform" : " transforms") + " at frame " +
                                   std::to_string(frame()));
            }
            onEdited(*this);   // also when nothing was keyed: a shape may have been given a local transform
        } catch (const std::runtime_error& problem) {
            context_.model.say(problem.what());
        }
    }

    void TimelineController::unkeySelection() {
        if (selection_.empty()) {
            context_.model.say("Select a shape, layer, group or camera to remove its key");
            return;
        }
        try {
            const std::size_t unkeyed = context_.document.unkeyTransforms(selection_.items(), selection_.transformMode());
            context_.model.say(unkeyed == 0 ? "No key at frame " + std::to_string(frame())
                                            : "Removed the key of " + std::to_string(unkeyed) + (unkeyed == 1 ? " transform" : " transforms"));
            if (unkeyed > 0) {
                onEdited(*this);
            }
        } catch (const std::runtime_error& problem) {
            context_.model.say(problem.what());
        }
    }

    void TimelineController::setAutoKey(bool on) {
        context_.document.setAutoKey(on);
        refresh();
    }

    void TimelineController::choose(TimelinePanel::Setting setting, std::optional<double> value) {
        using Setting = TimelinePanel::Setting;
        if (!canMove()) {
            refresh();
            return;
        }
        SketchDocument& document = context_.document;
        const FrameRange range = document.frameRange();
        const int frame = value ? int(std::lround(*value)) : 0;
        try {
            switch (setting) {
                case Setting::Start:
                    document.setFrameRange(FrameRange{frame, range.last});
                    break;
                case Setting::End:
                    document.setFrameRange(FrameRange{range.first, frame});
                    break;
                case Setting::Rate:
                    document.setFrameRate(value.value_or(0.0));
                    break;
                case Setting::WorkStart:
                case Setting::WorkEnd: {
                    if (!value) {
                        document.setWorkRange(std::nullopt);
                        break;
                    }
                    if (!range.contains(frame)) {
                        context_.model.say("The work range must lie inside the animation's frames");
                        break;
                    }
                    FrameRange work = document.workRange().value_or(range);
                    (setting == Setting::WorkStart ? work.first : work.last) = frame;
                    document.setWorkRange(work);
                    break;
                }
            }
        } catch (const std::runtime_error& problem) {
            context_.model.say(problem.what());
        }
        refresh();
    }

    void TimelineController::registerCommands(CommandRegistry& commands) {
        commands.add(*this, "view.timeline", "Show / hide the timeline", "View", [this] {
            setShown(!isShown());
            context_.model.say(isShown() ? "Timeline on" : "Timeline off");
        }).checked = [this] { return isShown(); };
        const auto transport = [this, &commands](const char* id, const char* title, std::function<void(TimelineController&)> run) {
            CommandRegistry::Entry& entry = commands.add(*this, id, title, "Timeline", [this, run = std::move(run)] {
                run(*this);
            });
            entry.enabled = [this] { return context_.model.documentOpen(); };
            return &entry;
        };
        transport("timeline.play", "Play / stop the animation", [](TimelineController& timeline) {
            timeline.setShown(true);
            timeline.togglePlay();
        });
        transport("timeline.previousFrame", "Previous frame", [](TimelineController& timeline) { timeline.step(-1); });
        transport("timeline.nextFrame", "Next frame", [](TimelineController& timeline) { timeline.step(1); });
        transport("timeline.firstFrame", "First frame", [](TimelineController& timeline) { timeline.goToStart(); });
        transport("timeline.lastFrame", "Last frame", [](TimelineController& timeline) { timeline.goToEnd(); });
        transport("timeline.setWorkStart", "Start the work range at this frame", [](TimelineController& timeline) { timeline.setWorkStart(); });
        transport("timeline.setWorkEnd", "End the work range at this frame", [](TimelineController& timeline) { timeline.setWorkEnd(); });
        transport("timeline.clearWorkRange", "Clear the work range", [](TimelineController& timeline) { timeline.clearWorkRange(); });
        transport("timeline.loop", "Loop playback on / off", [](TimelineController& timeline) {
            timeline.setLooping(!timeline.isLooping());
            timeline.context_.model.say(timeline.isLooping() ? "Loop on" : "Loop off");
        });
        const auto keying = [this, &commands](const char* id, const char* title, std::uint32_t mask, std::function<void(TimelineController&)> run) {
            CommandRegistry::Entry& entry = commands.add(*this, id, title, "Timeline", [this, run = std::move(run)] {
                run(*this);
            });
            entry.enabled = [this] { return context_.model.documentOpen(); };
            entry.bindings = {{"canvas", vkLetterK, mask}};
        };
        keying("timeline.key", "Key the selection at this frame", kmUndefined, [](TimelineController& timeline) { timeline.keySelection(); });
        keying("timeline.unkey", "Remove the selection's key at this frame", kmShift, [](TimelineController& timeline) { timeline.unkeySelection(); });
        transport("timeline.autoKey", "Auto-key on / off", [](TimelineController& timeline) {
            timeline.setAutoKey(!timeline.context_.document.autoKey());
            timeline.context_.model.say(timeline.context_.document.autoKey() ? "Auto-key on" : "Auto-key off");
        });

        // The timeline ring's verbs (docs/ring-menus.md, "The timeline ring").
        const auto onKeys = [this, &commands](const char* id, const char* title, std::function<void(TimelineController&)> run) {
            CommandRegistry::Entry& entry = commands.add(*this, id, title, "Timeline", [this, run = std::move(run)] {
                run(*this);
            });
            entry.enabled = [this] { return context_.model.documentOpen() && !keys_.empty(); };
        };
        struct Ease {
            const char* id;
            const char* title;
            jitnodes::KeyInterp interp;
            const char* said;
        };
        for (const Ease& ease : {Ease{"timeline.easeLinear", "Ease the selected keys: linear", jitnodes::KeyInterp::linear, "Linear"},
                                 Ease{"timeline.easeSmooth", "Ease the selected keys: smooth", jitnodes::KeyInterp::smooth, "Smooth"},
                                 Ease{"timeline.easeStep", "Ease the selected keys: step (hold)", jitnodes::KeyInterp::constant, "Step"},
                                 Ease{"timeline.easeBezier", "Ease the selected keys: bezier (keeps the curve, adds handles)",
                                      jitnodes::KeyInterp::bezier, "Bezier"}}) {
            onKeys(ease.id, ease.title, [ease](TimelineController& timeline) {
                timeline.setSelectedInterp(ease.interp);
                timeline.context_.model.say(std::string(ease.said) + ": " + timeline.ringTitle());
            });
        }
        struct Preset {
            const char* id;
            const char* title;
            bool easeIn;
            bool easeOut;
            const char* said;
        };
        for (const Preset& preset : {Preset{"timeline.easeIn", "Ease into the selected keys", true, false, "Ease in"},
                                     Preset{"timeline.easeOut", "Ease out of the selected keys", false, true, "Ease out"},
                                     Preset{"timeline.easeInOut", "Ease into and out of the selected keys", true, true, "Ease in-out"}}) {
            onKeys(preset.id, preset.title, [preset](TimelineController& timeline) {
                timeline.easeSelectedKeys(preset.easeIn, preset.easeOut);
                timeline.context_.model.say(std::string(preset.said) + ": " + timeline.ringTitle());
            });
        }
        onKeys("timeline.autoTangents", "Automatic tangents for the selected keys", [](TimelineController& timeline) {
            timeline.autoTangentSelectedKeys();
            timeline.context_.model.say("Automatic tangents: " + timeline.ringTitle());
        });
        onKeys("timeline.copyKeys", "Copy the selected keys", [](TimelineController& timeline) { timeline.copySelectedKeys(); });
        CommandRegistry::Entry& paste = commands.add(*this, "timeline.pasteKeys", "Paste keys at the playhead", "Timeline", [this] { pasteKeys(); });
        paste.enabled = [this] { return context_.model.documentOpen() && !copied_.empty(); };
        onKeys("timeline.deleteKeys", "Delete the selected keys", [](TimelineController& timeline) { timeline.deleteSelectedKeys(); });
        struct Scale {
            const char* id;
            const char* title;
            double factor;
            const char* said;
        };
        for (const Scale& scale : {Scale{"timeline.scaleKeys50", "Scale the selected keys' timing to 50%", 0.5, "50%"},
                                   Scale{"timeline.scaleKeys80", "Scale the selected keys' timing to 80%", 0.8, "80%"},
                                   Scale{"timeline.scaleKeys125", "Scale the selected keys' timing to 125%", 1.25, "125%"},
                                   Scale{"timeline.scaleKeys200", "Scale the selected keys' timing to 200%", 2.0, "200%"}}) {
            onKeys(scale.id, scale.title, [scale](TimelineController& timeline) {
                timeline.scaleSelectedKeys(scale.factor);
                timeline.context_.model.say("Scaled the timing of " + timeline.ringTitle() + " to " + scale.said + " about frame " +
                                            std::to_string(timeline.frame()));
            });
        }
        transport("timeline.scope", "Timeline rows: the selection's / all layers", [](TimelineController& timeline) { timeline.toggleScope(); });
        transport("timeline.pin", "Pin the timeline rows / follow the selection", [](TimelineController& timeline) { timeline.togglePinned(); });
        transport("timeline.curves", "Timeline: keys / curves", [](TimelineController& timeline) {
            timeline.setShown(true);
            timeline.setCurves(!timeline.isCurves());
            timeline.context_.model.say(timeline.isCurves() ? "Curves: drag a key in time and value, Shift one axis, a handle to ease, Alt breaks it"
                                                            : "Keys");
        })->label = [this] { return isCurves() ? std::string("Keys") : std::string("Curves"); };
        transport("timeline.fullView", "Timeline: full view in the canvas area", [](TimelineController& timeline) {
            timeline.setFullView(!timeline.isFullView());
        });
        transport("timeline.normalise", "Timeline curves: normalise on / off", [](TimelineController& timeline) {
            timeline.setNormalised(!timeline.isNormalised());
            timeline.context_.model.say(timeline.isNormalised() ? "Normalise on: each curve spans the height" : "Normalise off: one value scale");
        });
        CommandRegistry::Entry& fit = commands.add(*this, "timeline.fit", "Timeline curves: fit the shown curves", "Timeline", [this] { fitCurves(); });
        fit.enabled = [this] { return context_.model.documentOpen() && curves_; };
    }

    void TimelineController::setCurves(bool on) {
        curves_ = on;
        view_.showCurves(curves_, normalise_);
    }

    void TimelineController::setNormalised(bool on) {
        normalise_ = on;
        view_.showCurves(curves_, normalise_);
    }

    void TimelineController::setFullView(bool on) {
        if (on == isFullView()) {
            return;
        }
        if (on && !context_.model.documentOpen()) {
            context_.model.say("Open or start a document first");
            return;
        }
        if (on) {
            dockCollapsedBeforeFullView_ = panels_.dockCollapsed(DockSide::Bottom);
            view_.setFullView(&context_.canvas);
            panels_.setDockCollapsed(DockSide::Bottom, true);
            context_.model.say("Dope sheet: Esc, Tab or the crumb back to the canvas");
        } else {
            view_.setFullView(nullptr);
            panels_.setDockCollapsed(DockSide::Bottom, dockCollapsedBeforeFullView_);
            if (dockCollapsedBeforeFullView_) {
                stop();
            }
            context_.model.say("Canvas");
        }
        onFullViewChanged(*this);
    }

    void TimelineController::setWorkStart() {
        if (!canMove()) {
            return;
        }
        const int at = std::max(frame(), 0);
        const std::optional<FrameRange> work = context_.document.workRange();
        const int end = work && work->last >= at ? work->last : std::max(context_.document.frameRange().last, at);
        context_.document.setWorkRange(FrameRange{at, end});
    }

    void TimelineController::setWorkEnd() {
        if (!canMove()) {
            return;
        }
        const int at = std::max(frame(), 0);
        const std::optional<FrameRange> work = context_.document.workRange();
        const int start = work && work->first <= at ? work->first : std::min(context_.document.frameRange().first, at);
        context_.document.setWorkRange(FrameRange{start, at});
    }

    void TimelineController::clearWorkRange() {
        if (canMove()) {
            context_.document.setWorkRange(std::nullopt);
        }
    }

    void TimelineController::setShown(bool shown) {
        if (isFullView()) {
            if (shown) {
                return;
            }
            setFullView(false);
        }
        if (!shown) {
            stop();
        }
        panels_.setDockCollapsed(DockSide::Bottom, !shown);
    }

    int TimelineController::frame() const {
        return int(std::lround(context_.document.time() * fps()));
    }

    double TimelineController::fps() const {
        return context_.document.network().fps();
    }

    void TimelineController::setFrame(int frame) {
        if (canMove()) {
            const FrameRange& range = context_.document.frameRange();
            context_.document.setTime(double(std::clamp(frame, range.first, range.last)) / fps());
        }
        refresh();
    }

    void TimelineController::play() {
        if (isPlaying() || !canMove()) {
            return;
        }
        position_ = -1.0;
        lastTick_ = std::chrono::steady_clock::now();
        const std::uint64_t run = ++run_;
        timer_ = context_.loop.postDelayed(std::chrono::milliseconds(16), [this, run] {
            if (run != run_) {
                return true;   // true ends the timer
            }
            const auto now = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(now - lastTick_).count();
            lastTick_ = now;
            if (!isShown() || !advance(seconds)) {   // the dock can be hidden by its splitter or the settings too
                stop();
                return true;
            }
            return false;
        });
        // After the timer is set, so what hears of this move hears that it is playing.
        const FrameRange range = context_.document.playRange();
        if (!range.contains(frame()) || frame() == range.last) {
            setFrame(range.first);
        }
        refresh();
    }

    void TimelineController::stop() {
        if (!isPlaying()) {
            return;
        }
        cancelTimer();
        refresh();
    }

    void TimelineController::togglePlay() {
        if (isPlaying()) {
            stop();
        } else {
            play();
        }
    }

    bool TimelineController::advance(double seconds) {
        if (!canMove()) {
            return false;
        }
        const int shown = frame();
        if (position_ < 0.0 || shown != int(std::floor(position_))) {
            position_ = shown;   // moved by someone else since the last step
        }
        position_ += seconds * fps();
        const FrameRange range = context_.document.playRange();
        bool ended = false;
        if (position_ < range.first) {
            position_ = range.first;
        } else if (position_ >= range.last + 1.0) {
            if (loop_) {
                position_ = range.first + std::fmod(position_ - range.first, double(range.count()));
            } else {
                position_ = range.last;
                ended = true;
            }
        }
        const int next = int(std::floor(position_));
        if (next != shown) {
            context_.document.setTime(double(next) / fps());
        }
        if (ended) {
            cancelTimer();
        }
        refresh();
        return true;
    }

    void TimelineController::setLooping(bool on) {
        loop_ = on;
        refresh();
    }

    void TimelineController::documentChanged() {
        refresh();
        rows_->rebuild();
        pruneKeys();
    }

    void TimelineController::documentShown() {
        stop();
        refresh();
        keys_.clear();
        copied_.clear();   // they name nodes of the other document
        rows_->setPinned(false);
        rows_->rebuild();
        showKeys();
    }

    // ---- Selected keys ----

    void TimelineController::setSelectedKeys(const std::vector<KeyRef>& keys) {
        keys_.clear();
        for (const KeyRef& key : keys) {
            if (rows_->hasKey(key)) {
                keys_.insert(key);
            }
        }
        showKeys();
    }

    bool TimelineController::pickKeys(std::size_t row, double frame, bool additive) {
        if (row >= rows_->rows().size()) {
            return false;
        }
        const std::vector<KeyRef> keys = rows_->keysOf(rows_->rows()[row], frame);
        if (keys.empty()) {
            return false;
        }
        const bool allSelected = std::all_of(keys.begin(), keys.end(), [this](const KeyRef& key) { return keys_.count(key) != 0; });
        if (additive) {
            for (const KeyRef& key : keys) {
                if (allSelected) {
                    keys_.erase(key);
                } else {
                    keys_.insert(key);
                }
            }
        } else if (!allSelected) {
            keys_ = std::set<KeyRef>(keys.begin(), keys.end());
        }
        showKeys();
        return allSelected && !additive;
    }

    void TimelineController::boxKeys(std::size_t firstRow, std::size_t lastRow, double firstFrame, double lastFrame, bool additive) {
        if (!additive) {
            keys_.clear();
        }
        const double fps = this->fps();
        const std::vector<TimelineRow>& rows = rows_->rows();
        for (std::size_t row = firstRow; row <= lastRow && row < rows.size(); ++row) {
            for (const KeyRef& key : rows_->keysOf(rows[row])) {
                const double frame = key.time * fps;
                if (frame >= firstFrame - 1e-6 && frame <= lastFrame + 1e-6) {
                    keys_.insert(key);
                }
            }
        }
        showKeys();
    }

    void TimelineController::moveSelectedKeys(int frames) {
        if (keys_.empty() || frames == 0 || !canMove() || refusedOnLockedLayer(selectedKeys())) {
            return;
        }
        const std::vector<KeyRef> moved = context_.document.retimeGraphKeys(selectedKeys(), double(frames) / fps(), 1.0, 0.0, "Move Keys");
        keys_ = std::set<KeyRef>(moved.begin(), moved.end());
        pruneKeys();
        context_.model.say("Moved " + std::to_string(keys_.size()) + (keys_.size() == 1 ? " key " : " keys ") + std::to_string(frames) +
                           (std::abs(frames) == 1 ? " frame" : " frames"));
    }

    void TimelineController::scaleSelectedKeys(double factor) {
        if (keys_.empty() || !(factor > 0.0) || !canMove() || refusedOnLockedLayer(selectedKeys())) {
            return;
        }
        const std::vector<KeyRef> moved = context_.document.retimeGraphKeys(selectedKeys(), 0.0, factor, double(frame()) / fps(), "Scale Keys");
        keys_ = std::set<KeyRef>(moved.begin(), moved.end());
        pruneKeys();
    }

    void TimelineController::deleteSelectedKeys() {
        if (keys_.empty() || !canMove() || refusedOnLockedLayer(selectedKeys())) {
            return;
        }
        const std::size_t removed = context_.document.deleteGraphKeys(selectedKeys(), "Delete Keys");
        keys_.clear();
        showKeys();
        context_.model.say("Deleted " + std::to_string(removed) + (removed == 1 ? " key" : " keys"));
    }

    void TimelineController::setSelectedInterp(jitnodes::KeyInterp interp) {
        if (keys_.empty() || !canMove() || refusedOnLockedLayer(selectedKeys())) {
            return;
        }
        context_.document.setGraphKeyInterp(selectedKeys(), interp, "Key Interpolation");
    }

    void TimelineController::easeSelectedKeys(bool easeIn, bool easeOut) {
        if (keys_.empty() || !canMove() || refusedOnLockedLayer(selectedKeys())) {
            return;
        }
        context_.document.easeGraphKeys(selectedKeys(), easeIn, easeOut, kEaseInfluence, "Ease Keys");
    }

    void TimelineController::autoTangentSelectedKeys() {
        if (keys_.empty() || !canMove() || refusedOnLockedLayer(selectedKeys())) {
            return;
        }
        KeyHandleEdit edit;
        edit.tangent = jitnodes::KeyTangent::automatic;
        context_.document.setGraphKeyHandles(selectedKeys(), edit, "Automatic Tangents");
    }

    void TimelineController::copySelectedKeys() {
        if (keys_.empty()) {
            context_.model.say("Select keys to copy");
            return;
        }
        copied_ = context_.document.copyGraphKeys(selectedKeys());
        context_.model.say("Copied " + std::to_string(copied_.size()) + (copied_.size() == 1 ? " key" : " keys"));
    }

    void TimelineController::pasteKeys(std::optional<int> frame) {
        if (copied_.empty()) {
            context_.model.say("Copy keys first");
            return;
        }
        if (!canMove()) {
            return;
        }
        const int at = frame.value_or(this->frame());
        std::vector<KeyRef> pasted;
        try {
            pasted = context_.document.pasteGraphKeys(copied_, double(at) / fps(), "Paste Keys");
        } catch (const LayerRefusal&) {
            return;   // reported by the document
        }
        keys_ = std::set<KeyRef>(pasted.begin(), pasted.end());
        pruneKeys();
        context_.model.say(pasted.empty() ? "Nothing to paste: the copied keys' parameters are gone or driven by expressions"
                                          : "Pasted " + std::to_string(pasted.size()) + (pasted.size() == 1 ? " key" : " keys") +
                                                " at frame " + std::to_string(at));
    }

    void TimelineController::toggleScope() {
        const bool all = rows_->scope() != TimelineScope::All;
        rows_->setScope(all ? TimelineScope::All : TimelineScope::Selected);
        context_.model.say(all ? "Timeline: all layers" : "Timeline: the selection's layers");
    }

    void TimelineController::togglePinned() {
        rows_->setPinned(!rows_->isPinned());
        context_.model.say(rows_->isPinned() ? "Timeline rows pinned" : "Timeline rows follow the selection");
    }

    std::string TimelineController::ringTitle() const {
        if (keys_.empty()) {
            return "Timeline";
        }
        return std::to_string(keys_.size()) + (keys_.size() == 1 ? " key" : " keys");
    }

    void TimelineController::startDrag(const std::string& description) {
        dragging_ = true;
        dragDescription_ = description;
        dragBefore_ = context_.document.snapshotGraph();
        dragKeys_.clear();
        dragOriginals_.clear();
    }

    void TimelineController::dragKeys(const TimelineKeyDrag& drag) {
        dragSelected(drag.from, drag.to, drag.scale, nullptr);
    }

    void TimelineController::dragCurveKeys(const TimelineCurveDrag& drag) {
        dragSelected(drag.from, drag.to, drag.scale, &drag.valueOffset);
    }

    void TimelineController::dragSelected(double from, double to, bool scale, const std::map<CurveId, double>* valueOffset) {
        if (keys_.empty() || !canMove()) {
            return;
        }
        SketchDocument& document = context_.document;
        if (!dragging_) {
            std::vector<KeyRef> keys = selectedKeys();
            if (refusedOnLockedLayer(keys)) {
                return;
            }
            startDrag(valueOffset != nullptr ? "Move Keys" : "Retime Keys");
            dragKeys_ = std::move(keys);
            for (const KeyRef& key : dragKeys_) {
                dragOriginals_.emplace(std::make_tuple(key.node, key.param, key.layer), keysOnLayer(document.node(key.node), key.param, key.layer));
            }
        }
        const double rate = fps();
        double offset = 0.0, factor = 1.0, pivot = 0.0;
        if (scale) {
            const double pivotFrame = double(frame());
            if (std::fabs(from - pivotFrame) >= 0.5) {
                factor = (std::max)((to - pivotFrame) / (from - pivotFrame), 0.05);
            }
            pivot = pivotFrame / rate;
        } else {
            offset = std::round(to - from) / rate;
        }
        std::set<KeyRef> moved;
        for (const auto& [param, original] : dragOriginals_) {
            const auto& [node, name, layer] = param;
            std::vector<double> moving;
            for (const KeyRef& key : dragKeys_) {
                if (key.node == node && key.param == name && key.layer == layer) {
                    moving.push_back(key.time);
                }
            }
            std::vector<jitnodes::Keyframe> shifted = original;
            const auto found = valueOffset != nullptr ? valueOffset->find(CurveId(node, name)) : std::map<CurveId, double>::const_iterator();
            if (valueOffset != nullptr && found != valueOffset->end() && found->second != 0.0) {
                for (jitnodes::Keyframe& key : shifted) {
                    if (std::find(moving.begin(), moving.end(), key.time) != moving.end()) {
                        key.value = float(double(key.value) + found->second);
                    }
                }
            }
            std::vector<double> placed;
            std::vector<jitnodes::Keyframe> keys = GraphDocument::retimeKeyframes(shifted, moving, offset, factor, pivot, rate, &placed);
            for (double time : placed) {
                moved.insert(KeyRef{node, name, time, layer});
            }
            document.setGraphKeyframesLive(node, name, std::move(keys), layer);
        }
        keys_ = std::move(moved);
        showKeys();
    }

    void TimelineController::dragHandle(const TimelineHandleDrag& drag) {
        if (!canMove() || !context_.document.hasNode(drag.key.node)) {
            return;
        }
        SketchDocument& document = context_.document;
        const auto param = std::make_tuple(drag.key.node, drag.key.param, drag.key.layer);
        if (!dragging_) {
            if (refusedOnLockedLayer({drag.key})) {
                return;
            }
            startDrag("Shape Key Handle");
            dragOriginals_.emplace(param, keysOnLayer(document.node(drag.key.node), drag.key.param, drag.key.layer));
        }
        const auto found = dragOriginals_.find(param);
        if (found == dragOriginals_.end()) {
            return;
        }
        std::vector<jitnodes::Keyframe> keys = found->second;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (std::fabs(keys[i].time - drag.key.time) < 1e-9) {
                timelinecurves::setHandle(keys, i, drag.out, drag.to, fps(), drag.broken);
                document.setGraphKeyframesLive(drag.key.node, drag.key.param, std::move(keys), drag.key.layer);
                return;
            }
        }
    }

    void TimelineController::endKeyDrag() {
        if (!dragging_) {
            return;
        }
        dragging_ = false;
        context_.document.commitGraphEdit(dragBefore_, dragDescription_);
        dragOriginals_.clear();
        dragKeys_.clear();
        pruneKeys();
    }

    void TimelineController::pruneKeys() {
        if (dragging_) {
            return;   // the keys are on their way; the drag keeps the selection
        }
        for (auto it = keys_.begin(); it != keys_.end();) {
            if (rows_->hasKey(*it)) {
                ++it;
            } else {
                it = keys_.erase(it);
            }
        }
        showKeys();
    }

    void TimelineController::showKeys() {
        view_.showSelection(keys_);
    }

    void TimelineController::showRows() {
        if (!context_.model.documentOpen()) {
            view_.showRows({}, {}, "");
            xsheet_.showColumns({}, "");
            return;
        }
        const std::string caption = rowsCaption();
        view_.showRows(rows_->rows(), rows_->values(), caption);
        xsheet_.showColumns(xsheetColumns(), caption);
    }

    std::vector<XsheetColumn> TimelineController::xsheetColumns() const {
        std::vector<XsheetColumn> columns;
        for (const TimelineRow& row : rows_->rows()) {
            if (row.kind != TimelineRowKind::Param || row.poses || !row.expression.empty() || row.keyframes.empty()) {
                continue;
            }
            XsheetColumn column;
            const std::string object = context_.document.itemLabel(row.object);
            column.title = object.empty() ? row.label : object + " " + row.label;
            column.colour = row.colour;
            column.node = row.node;
            column.param = row.param;
            column.layer = row.layer;
            column.held = row.stepped;
            column.keyframes = row.keyframes;
            columns.push_back(std::move(column));
        }
        return columns;
    }

    bool TimelineController::exposeCells(std::size_t column, int first, int last, float value) {
        const std::vector<XsheetColumn>& columns = xsheet_.view().columns();
        if (column >= columns.size() || !canMove() || !context_.document.hasNode(columns[column].node)) {
            return false;
        }
        const XsheetColumn target = columns[column];
        try {
            const bool changed = context_.document.setGraphExposure(target.node, target.param, first, last, value, target.held,
                                                                    target.held ? "Expose" : "Key Frames", target.layer);
            if (changed) {
                const std::string frames = first == last ? "frame " + std::to_string(first) : "frames " + std::to_string(first) + "-" + std::to_string(last);
                char number[32];
                std::snprintf(number, sizeof(number), "%g", double(value));
                context_.model.say(target.title + ": " + number + " on " + frames);
                onEdited(*this);
            }
            return changed;
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return false;
        }
    }

    std::string TimelineController::rowsCaption() const {
        if (rows_->scope() == TimelineScope::Selected && rows_->isPinned()) {
            const std::set<NodeRef> pinned = rows_->pinnedObjects();
            for (const TimelineRow& row : rows_->rows()) {
                if (row.kind != TimelineRowKind::Param && pinned.count(row.object) != 0) {
                    return pinned.size() == 1 ? row.label + " pinned" : row.label + " and " + std::to_string(pinned.size() - 1) + " more pinned";
                }
            }
            return "All layers (pinned)";
        }
        if (rows_->scope() == TimelineScope::All || selection_.empty()) {
            return "All layers";
        }
        for (const TimelineRow& row : rows_->rows()) {
            if (row.kind != TimelineRowKind::Param && row.object.valid() &&
                (row.object == selection_.primary() || row.object == selection_.enclosing(selection_.primary()))) {
                return selection_.items().size() == 1 ? row.label + " selected" : row.label + " and " + std::to_string(selection_.items().size() - 1) + " more";
            }
        }
        return std::to_string(selection_.items().size()) + " selected";
    }

    void TimelineController::beforeDestruction() {
        clearScriptTimelineHost(&scriptHost_);
        cancelTimer();
    }

    bool TimelineController::refusedOnLockedLayer(const std::vector<KeyRef>& keys) {
        try {
            for (const KeyRef& key : keys) {
                const jitnodes::AnimLayer* layer = key.layer != 0 ? context_.document.findAnimLayer(key.layer) : nullptr;
                if (layer != nullptr && layer->locked) {
                    context_.document.refuseLayerWrite("layer '" + layer->name + "' is locked: it takes no keys");
                }
            }
        } catch (const LayerRefusal&) {
            return true;
        }
        return false;
    }

    bool TimelineController::canMove() {
        if (!context_.model.documentOpen() || context_.document.isLocked()) {
            return false;
        }
        bool can = true;
        canMoveTime.syncCall(*this, can);
        return can;
    }

    void TimelineController::cancelTimer() {
        // The loop clears its timers when it ends, and refuses calls while it is not running.
        if (timer_ != RunLoop::kInvalidTimerHandle && context_.loop.isRunning()) {
            context_.loop.cancelDelayed(timer_);
        }
        timer_ = RunLoop::kInvalidTimerHandle;
        ++run_;
    }

    void TimelineController::refresh() {
        const TimelineState state{frame(), context_.document.frameRange(), context_.document.workRange(), fps(), isPlaying(),
                                  context_.document.autoKey(), loop_, context_.model.documentOpen(), context_.document.activeCamera().valid(),
                                  context_.canvas.isCameraView(), context_.canvas.effectsShown(), context_.canvas.exposure() != nullptr};
        documentOpen_ = state.documentOpen;
        view_.show(state);
        panel_.show(state);
        xsheet_.showState(state);
    }

}
