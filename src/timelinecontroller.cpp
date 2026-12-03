#include "curvy/timelinecontroller.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    TimelineController::TimelineController(WorkspaceContext& context, DockController& docks, TimelineView& view, TimelinePanel& panel,
                                           SelectionModel& selection)
        : context_(context), docks_(docks), view_(view), panel_(panel), selection_(selection), rows_(context.document, selection) {
        connect(rows_.onChanged, [this](TimelineRowModel&) {
            showRows();
            return SyncReturn::Handled;
        });
        connect(view_.onRowToggled, [this](TimelineView&, const TimelineRow& row) {
            if (row.object.valid()) {
                rows_.setOpen(row.object, !row.open);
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
        connect(selection_.onChanged, [this](SelectionModel&) {
            if (!context_.document.isLocked()) {
                rows_.rebuild();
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
            }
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
            view_.showValues(rows_.values());
            return SyncReturn::Handled;
        });
        connect(context_.document.onTimelineChanged, [this](SketchDocument&) {
            refresh();
            return SyncReturn::Handled;
        });
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            // The frame rate is the graph's, so an undo of it arrives here. A load does too, on its worker thread: documentShown follows it.
            if (!context_.document.isLocked() && canMoveTime.call(true)) {
                refresh();
                rows_.rebuild();
                pruneKeys();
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
                refresh();
                showRows();
            }
            return SyncReturn::Ignored;
        });
        refresh();
        rows_.rebuild();
        scriptHost_.timeline = this;
        scriptHost_.document = &context_.document;
        setScriptTimelineHost(&scriptHost_);
    }

    void TimelineController::keySelection() {
        if (selection_.empty()) {
            context_.model.say("Select a shape, layer or group to key it");
            return;
        }
        try {
            const std::size_t keyed = context_.document.keyTransforms(selection_.items());
            if (keyed == 0) {
                context_.model.say("Nothing to key: it is keyed at this frame already, or is not a shape, layer or group");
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
            context_.model.say("Select a shape, layer or group to remove its key");
            return;
        }
        try {
            const std::size_t unkeyed = context_.document.unkeyTransforms(selection_.items());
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
        commands.add("view.timeline", "Show / hide the timeline", "View", [this] {
            setShown(!isShown());
            context_.model.say(isShown() ? "Timeline on" : "Timeline off");
        });
        const auto transport = [this, &commands](const char* id, const char* title, std::function<void(TimelineController&)> run) {
            CommandRegistry::Entry& entry = commands.add(id, title, "Timeline", [this, run = std::move(run)] {
                run(*this);
            });
            entry.enabled = [this] { return context_.model.documentOpen(); };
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
            CommandRegistry::Entry& entry = commands.add(id, title, "Timeline", [this, run = std::move(run)] {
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
            CommandRegistry::Entry& entry = commands.add(id, title, "Timeline", [this, run = std::move(run)] {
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
                                 Ease{"timeline.easeStep", "Ease the selected keys: step (hold)", jitnodes::KeyInterp::constant, "Step"}}) {
            onKeys(ease.id, ease.title, [ease](TimelineController& timeline) {
                timeline.setSelectedInterp(ease.interp);
                timeline.context_.model.say(std::string(ease.said) + ": " + timeline.ringTitle());
            });
        }
        onKeys("timeline.copyKeys", "Copy the selected keys", [](TimelineController& timeline) { timeline.copySelectedKeys(); });
        CommandRegistry::Entry& paste = commands.add("timeline.pasteKeys", "Paste keys at the playhead", "Timeline", [this] { pasteKeys(); });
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
        if (!shown) {
            stop();
        }
        docks_.setCollapsed(DockSide::Bottom, !shown);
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

    void TimelineController::documentShown() {
        stop();
        refresh();
        keys_.clear();
        copied_.clear();   // they name nodes of the other document
        rows_.setPinned(false);
        rows_.rebuild();
        showKeys();
    }

    // ---- Selected keys ----

    void TimelineController::setSelectedKeys(const std::vector<KeyRef>& keys) {
        keys_.clear();
        for (const KeyRef& key : keys) {
            if (rows_.hasKey(key)) {
                keys_.insert(key);
            }
        }
        showKeys();
    }

    bool TimelineController::pickKeys(std::size_t row, double frame, bool additive) {
        if (row >= rows_.rows().size()) {
            return false;
        }
        const std::vector<KeyRef> keys = rows_.keysOf(rows_.rows()[row], frame);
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
        const std::vector<TimelineRow>& rows = rows_.rows();
        for (std::size_t row = firstRow; row <= lastRow && row < rows.size(); ++row) {
            for (const KeyRef& key : rows_.keysOf(rows[row])) {
                const double frame = key.time * fps;
                if (frame >= firstFrame - 1e-6 && frame <= lastFrame + 1e-6) {
                    keys_.insert(key);
                }
            }
        }
        showKeys();
    }

    void TimelineController::moveSelectedKeys(int frames) {
        if (keys_.empty() || frames == 0 || !canMove()) {
            return;
        }
        const std::vector<KeyRef> moved = context_.document.retimeGraphKeys(selectedKeys(), double(frames) / fps(), 1.0, 0.0, "Move Keys");
        keys_ = std::set<KeyRef>(moved.begin(), moved.end());
        pruneKeys();
        context_.model.say("Moved " + std::to_string(keys_.size()) + (keys_.size() == 1 ? " key " : " keys ") + std::to_string(frames) +
                           (std::abs(frames) == 1 ? " frame" : " frames"));
    }

    void TimelineController::scaleSelectedKeys(double factor) {
        if (keys_.empty() || !(factor > 0.0) || !canMove()) {
            return;
        }
        const std::vector<KeyRef> moved = context_.document.retimeGraphKeys(selectedKeys(), 0.0, factor, double(frame()) / fps(), "Scale Keys");
        keys_ = std::set<KeyRef>(moved.begin(), moved.end());
        pruneKeys();
    }

    void TimelineController::deleteSelectedKeys() {
        if (keys_.empty() || !canMove()) {
            return;
        }
        const std::size_t removed = context_.document.deleteGraphKeys(selectedKeys(), "Delete Keys");
        keys_.clear();
        showKeys();
        context_.model.say("Deleted " + std::to_string(removed) + (removed == 1 ? " key" : " keys"));
    }

    void TimelineController::setSelectedInterp(jitnodes::KeyInterp interp) {
        if (keys_.empty() || !canMove()) {
            return;
        }
        context_.document.setGraphKeyInterp(selectedKeys(), interp, "Key Interpolation");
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
        const std::vector<KeyRef> pasted = context_.document.pasteGraphKeys(copied_, double(at) / fps(), "Paste Keys");
        keys_ = std::set<KeyRef>(pasted.begin(), pasted.end());
        pruneKeys();
        context_.model.say(pasted.empty() ? "Nothing to paste: the copied keys' parameters are gone or driven by expressions"
                                          : "Pasted " + std::to_string(pasted.size()) + (pasted.size() == 1 ? " key" : " keys") +
                                                " at frame " + std::to_string(at));
    }

    void TimelineController::toggleScope() {
        const bool all = rows_.scope() != TimelineScope::All;
        rows_.setScope(all ? TimelineScope::All : TimelineScope::Selected);
        context_.model.say(all ? "Timeline: all layers" : "Timeline: the selection's layers");
    }

    void TimelineController::togglePinned() {
        rows_.setPinned(!rows_.isPinned());
        context_.model.say(rows_.isPinned() ? "Timeline rows pinned" : "Timeline rows follow the selection");
    }

    std::string TimelineController::ringTitle() const {
        if (keys_.empty()) {
            return "Timeline";
        }
        return std::to_string(keys_.size()) + (keys_.size() == 1 ? " key" : " keys");
    }

    void TimelineController::dragKeys(const TimelineKeyDrag& drag) {
        if (keys_.empty() || !canMove()) {
            return;
        }
        SketchDocument& document = context_.document;
        if (!dragging_) {
            dragging_ = true;
            dragBefore_ = document.snapshotGraph();
            dragKeys_ = selectedKeys();
            dragOriginals_.clear();
            for (const KeyRef& key : dragKeys_) {
                dragOriginals_.emplace(std::make_pair(key.node, key.param), document.node(key.node).keyframes(key.param));
            }
        }
        const double rate = fps();
        double offset = 0.0, factor = 1.0, pivot = 0.0;
        if (drag.scale) {
            const double pivotFrame = double(frame());
            if (std::fabs(drag.from - pivotFrame) >= 0.5) {
                factor = (std::max)((drag.to - pivotFrame) / (drag.from - pivotFrame), 0.05);
            }
            pivot = pivotFrame / rate;
        } else {
            offset = std::round(drag.to - drag.from) / rate;
        }
        std::set<KeyRef> moved;
        for (const auto& [param, original] : dragOriginals_) {
            std::vector<double> moving;
            for (const KeyRef& key : dragKeys_) {
                if (key.node == param.first && key.param == param.second) {
                    moving.push_back(key.time);
                }
            }
            std::vector<double> placed;
            std::vector<jitnodes::Keyframe> keys = GraphDocument::retimeKeyframes(original, moving, offset, factor, pivot, rate, &placed);
            for (double time : placed) {
                moved.insert(KeyRef{param.first, param.second, time});
            }
            document.setGraphKeyframesLive(param.first, param.second, std::move(keys));
        }
        keys_ = std::move(moved);
        showKeys();
    }

    void TimelineController::endKeyDrag() {
        if (!dragging_) {
            return;
        }
        dragging_ = false;
        context_.document.commitGraphEdit(dragBefore_, "Retime Keys");
        dragOriginals_.clear();
        dragKeys_.clear();
        pruneKeys();
    }

    void TimelineController::pruneKeys() {
        if (dragging_) {
            return;   // the keys are on their way; the drag keeps the selection
        }
        for (auto it = keys_.begin(); it != keys_.end();) {
            if (rows_.hasKey(*it)) {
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
            return;
        }
        view_.showRows(rows_.rows(), rows_.values(), rowsCaption());
    }

    std::string TimelineController::rowsCaption() const {
        if (rows_.scope() == TimelineScope::Selected && rows_.isPinned()) {
            const std::set<NodeRef> pinned = rows_.pinnedObjects();
            for (const TimelineRow& row : rows_.rows()) {
                if (row.kind != TimelineRowKind::Param && pinned.count(row.object) != 0) {
                    return pinned.size() == 1 ? row.label + " pinned" : row.label + " and " + std::to_string(pinned.size() - 1) + " more pinned";
                }
            }
            return "All layers (pinned)";
        }
        if (rows_.scope() == TimelineScope::All || selection_.empty()) {
            return "All layers";
        }
        for (const TimelineRow& row : rows_.rows()) {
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

    bool TimelineController::canMove() const {
        return context_.model.documentOpen() && !context_.document.isLocked() && canMoveTime.call(true);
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
                                  context_.document.autoKey(), loop_, context_.model.documentOpen()};
        documentOpen_ = state.documentOpen;
        view_.show(state);
        panel_.show(state);
    }

}
