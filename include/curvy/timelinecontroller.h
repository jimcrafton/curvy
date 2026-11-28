#pragma once

#include "curvy/dockcontroller.h"
#include "curvy/timelinebar.h"
#include "curvy/timelinepanel.h"
#include "curvy/workspacecontext.h"

#include <newui/callback.h>
#include <newui/componentref.h>

#include <chrono>
#include <cstdint>

namespace curvy {

    // The playhead of the workspace and its strip (TimelineBar): the document's time is frame() / fps(), so every move calls
    // GraphDocument::setTime and what depends on the time follows. The frame range, work range and frame rate are the document's. Play
    // runs on a run loop timer, by the wall clock, shows whole frames (dropping those it is late for), loops over the document's play range
    // and stops when the bottom dock is hidden. Owned by the root view; whoever owns what `context` and `docks` refer to frees it first.
    // @reflect ignore=true
    class TimelineController : public newui::Controller {
    public:
        // Puts the strip in the bottom dock. Throws std::runtime_error when the window has no view named "bottomAreaBody".
        TimelineController(WorkspaceContext& context, DockController& docks);

        // view.timeline and the timeline.* transport commands.
        void registerCommands(CommandRegistry& commands);

        TimelineBar& bar() { return *bar_; }
        // The right dock's Timeline panel, which shows the settings and has what is typed there applied to the document; a value the
        // document refuses, or a work range outside the animation, is said in the status bar. The panel's owner is its caller.
        void setPanel(TimelinePanel& panel);
        TimelinePanel& panel() { return *panel_; }
        void choose(TimelinePanel::Setting setting, std::optional<double> value);
        // The timeline is on show when the bottom dock is, which Settings::docks remembers.
        bool isShown() const { return !docks_.collapsed(DockSide::Bottom); }
        // Shows or hides the bottom dock; hiding it stops playback.
        void setShown(bool shown);

        int frame() const;
        double fps() const;
        // Moves the playhead (clamped to the document's frame range). Nothing happens while the time cannot move (see canMoveTime).
        void setFrame(int frame);
        void step(int frames) { setFrame(frame() + frames); }
        // The ends of what Play runs over: the work range, or the frame range without one.
        void goToStart() { setFrame(context_.document.playRange().first); }
        void goToEnd() { setFrame(context_.document.playRange().last); }

        // Start or end the work range at the playhead; the other end stays, or is the frame range's when there is none or it would be on
        // the wrong side.
        void setWorkStart();
        void setWorkEnd();
        void clearWorkRange();

        bool isPlaying() const { return timer_ != newui::RunLoop::kInvalidTimerHandle; }
        // Needs a running run loop. From the end of the play range, or from outside it, playback starts at its first frame.
        void play();
        void stop();
        void togglePlay();
        // Plays `seconds` of the animation from where the playhead is, wrapping from the end of the play range to its start; false, and
        // nothing moves, while the time cannot move. The play timer calls this with the time that passed.
        bool advance(double seconds);

        // Another document is on show (New or an open): playback stops and the strip reads it.
        void documentShown();

        // Asked before every move, besides there being an open, unlocked document. Unset: yes.
        newui::Callback<bool()> canMoveTime;
        // A click or Return in the strip or the panel is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelineController> onControlUsed;

    protected:
        void beforeDestruction() override;

    private:
        bool canMove() const;
        void cancelTimer();
        void refresh();   // the strip and the panel show the document as it is

        WorkspaceContext& context_;
        DockController& docks_;
        newui::ComponentRef<TimelineBar> bar_;
        newui::ComponentRef<TimelinePanel> panel_;
        double position_ = -1.0;   // where playback is, in frames and fractions; only whole frames are shown
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        std::uint64_t run_ = 0;   // a tick of an earlier play() finds another number and ends its timer
        std::chrono::steady_clock::time_point lastTick_;
    };

}
