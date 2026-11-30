#include "curvy/timelinecontroller.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    TimelineController::TimelineController(WorkspaceContext& context, DockController& docks, TimelineBar& bar, TimelinePanel& panel,
                                           const SelectionModel& selection)
        : context_(context), docks_(docks), bar_(bar), panel_(panel), selection_(selection) {
        connect(bar_.onAction, [this](TimelineBar&, TimelineBar::Action action) {
            switch (action) {
                case TimelineBar::Action::First:
                    goToStart();
                    break;
                case TimelineBar::Action::Previous:
                    step(-1);
                    break;
                case TimelineBar::Action::PlayStop:
                    togglePlay();
                    break;
                case TimelineBar::Action::Next:
                    step(1);
                    break;
                case TimelineBar::Action::Last:
                    goToEnd();
                    break;
            }
            return SyncReturn::Handled;
        });
        connect(bar_.onFrameChosen, [this](TimelineBar&, int frame) {
            setFrame(frame);
            return SyncReturn::Handled;
        });
        connect(bar_.onUsed, [this](TimelineBar&) {
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(context_.document.onTimeMoved, [this](GraphDocument&) {
            refresh();   // a script moves the time too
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
        refresh();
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
        if (position_ < range.first) {
            position_ = range.first;
        } else if (position_ >= range.last + 1.0) {
            position_ = range.first + std::fmod(position_ - range.first, double(range.count()));
        }
        const int next = int(std::floor(position_));
        if (next != shown) {
            context_.document.setTime(double(next) / fps());
        }
        refresh();
        return true;
    }

    void TimelineController::documentShown() {
        stop();
        refresh();
    }

    void TimelineController::beforeDestruction() {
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
                                  context_.document.autoKey()};
        bar_.show(state);
        panel_.show(state);
    }

}
