#pragma once

#include "curvy/dockcontroller.h"
#include "curvy/timelinebar.h"
#include "curvy/workspacecontext.h"

#include <newui/callback.h>
#include <newui/componentref.h>

#include <chrono>
#include <cstdint>

namespace curvy {

    // The playhead of the workspace and its strip (TimelineBar): the document's time is frame() / fps(), so every move calls
    // GraphDocument::setTime and what depends on the time follows. Play runs on a run loop timer, by the wall clock, loops over
    // 0..lastFrame() and stops when the bottom dock is hidden. Owned by the root view; whoever owns what `context` and `docks` refer to
    // frees it first.
    // @reflect ignore=true
    class TimelineController : public newui::Controller {
    public:
        // Puts the strip in the bottom dock. Throws std::runtime_error when the window has no view named "bottomAreaBody".
        TimelineController(WorkspaceContext& context, DockController& docks);

        // view.timeline and the timeline.* transport commands.
        void registerCommands(CommandRegistry& commands);

        TimelineBar& bar() { return *bar_; }
        // The timeline is on show when the bottom dock is, which Settings::docks remembers.
        bool isShown() const { return !docks_.collapsed(DockSide::Bottom); }
        // Shows or hides the bottom dock; hiding it stops playback.
        void setShown(bool shown);

        int frame() const;
        int lastFrame() const { return lastFrame_; }
        double fps() const;
        // The last frame the scrubber and Play reach (at least 1).
        void setLastFrame(int frame);
        // Moves the playhead (clamped to 0..lastFrame()). Nothing happens while the time cannot move (see canMoveTime).
        void setFrame(int frame);
        void step(int frames) { setFrame(frame() + frames); }

        bool isPlaying() const { return timer_ != newui::RunLoop::kInvalidTimerHandle; }
        // Needs a running run loop. From the last frame it starts over.
        void play();
        void stop();
        void togglePlay();
        // Plays `seconds` of the animation from where the playhead is, wrapping from the last frame to the first; false, and nothing moves,
        // while the time cannot move. The play timer calls this with the time that passed.
        bool advance(double seconds);

        // Another document is on show (New or an open): playback stops and the strip reads it.
        void documentShown();

        // Asked before every move, besides there being an open, unlocked document. Unset: yes.
        newui::Callback<bool()> canMoveTime;
        // A click or Return in the strip is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelineController> onControlUsed;

    protected:
        void beforeDestruction() override;

    private:
        bool canMove() const;
        void cancelTimer();
        void refreshBar();

        WorkspaceContext& context_;
        DockController& docks_;
        newui::ComponentRef<TimelineBar> bar_;
        int lastFrame_ = 48;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        std::uint64_t run_ = 0;   // a tick of an earlier play() finds another number and ends its timer
        std::chrono::steady_clock::time_point lastTick_;
    };

}
