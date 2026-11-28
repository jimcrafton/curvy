#include "curvy/timelinecontroller.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    TimelineController::TimelineController(WorkspaceContext& context, DockController& docks) : context_(context), docks_(docks) {
        auto* body = dynamic_cast<SubView*>(context_.frame.rootView().findView("bottomAreaBody"));
        if (body == nullptr) {
            throw std::runtime_error("TimelineController: the window has no view named \"bottomAreaBody\"");
        }
        bar_ = createOwned<TimelineBar>(*body);
        connect(bar_->onAction, [this](TimelineBar&, TimelineBar::Action action) {
            switch (action) {
                case TimelineBar::Action::First:
                    setFrame(0);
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
                    setFrame(lastFrame_);
                    break;
            }
            return SyncReturn::Handled;
        });
        connect(bar_->onFrameChosen, [this](TimelineBar&, int frame) {
            setFrame(frame);
            return SyncReturn::Handled;
        });
        connect(bar_->onUsed, [this](TimelineBar&) {
            onControlUsed(*this);
            return SyncReturn::Handled;
        });
        connect(context_.document.onTimeMoved, [this](GraphDocument&) {
            refreshBar();   // a script moves the time too
            return SyncReturn::Handled;
        });
        refreshBar();
    }

    void TimelineController::registerCommands(CommandRegistry& commands) {
        const ComponentRef<TimelineController> self(this);
        commands.add("view.timeline", "Show / hide the timeline", "View", [self] {
            if (self) {
                self->setShown(!self->isShown());
                self->context_.model.say(self->isShown() ? "Timeline on" : "Timeline off");
            }
        });
        const auto transport = [&commands, self](const char* id, const char* title, std::function<void(TimelineController&)> run) {
            CommandRegistry::Entry& entry = commands.add(id, title, "Timeline", [self, run = std::move(run)] {
                if (self) {
                    run(*self);
                }
            });
            entry.enabled = [self] { return self && self->context_.model.documentOpen(); };
        };
        transport("timeline.play", "Play / stop the animation", [](TimelineController& timeline) {
            timeline.setShown(true);
            timeline.togglePlay();
        });
        transport("timeline.previousFrame", "Previous frame", [](TimelineController& timeline) { timeline.step(-1); });
        transport("timeline.nextFrame", "Next frame", [](TimelineController& timeline) { timeline.step(1); });
        transport("timeline.firstFrame", "First frame", [](TimelineController& timeline) { timeline.setFrame(0); });
        transport("timeline.lastFrame", "Last frame", [](TimelineController& timeline) { timeline.setFrame(timeline.lastFrame()); });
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

    void TimelineController::setLastFrame(int frame) {
        lastFrame_ = std::max(1, frame);
        refreshBar();
    }

    void TimelineController::setFrame(int frame) {
        if (canMove()) {
            context_.document.setTime(double(std::clamp(frame, 0, lastFrame_)) / fps());
        }
        refreshBar();
    }

    void TimelineController::play() {
        if (isPlaying() || !canMove()) {
            return;
        }
        if (frame() >= lastFrame_) {
            setFrame(0);
        }
        lastTick_ = std::chrono::steady_clock::now();
        const std::uint64_t run = ++run_;
        timer_ = context_.loop.postDelayed(std::chrono::milliseconds(16), [this, alive = lifetime(), run] {
            if (alive.expired() || run != run_) {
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
        refreshBar();
    }

    void TimelineController::stop() {
        if (!isPlaying()) {
            return;
        }
        cancelTimer();
        refreshBar();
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
        const double length = double(lastFrame_) / fps();
        double time = context_.document.time() + seconds;
        if (time > length) {
            time = std::fmod(time, length);
        }
        context_.document.setTime(time);
        refreshBar();
        return true;
    }

    void TimelineController::documentShown() {
        stop();
        refreshBar();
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

    void TimelineController::refreshBar() {
        if (bar_) {
            bar_->show(TimelineState{frame(), lastFrame_, fps(), isPlaying()});
        }
    }

}
