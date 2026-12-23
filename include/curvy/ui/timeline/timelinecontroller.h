#pragma once

#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/scripting/scriptmodule.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/timeline/timelinepanel.h"
#include "curvy/document/timelinerows.h"
#include "curvy/ui/timeline/timelineview.h"
#include "curvy/ui/workspace/workspacecontext.h"
#include "curvy/ui/timeline/xsheetpanel.h"

#include <newui/delegate.h>


#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace curvy {

    // The playhead of the workspace and its timeline (TimelineView): the document's time is frame() / fps(), so every move calls
    // GraphDocument::setTime and what depends on the time follows. The frame range, work range and frame rate are the document's. Play
    // runs on a run loop timer, by the wall clock, shows whole frames (dropping those it is late for), loops over the document's play range
    // (or stops at its end with Loop off) and stops when the bottom dock is hidden. Owned by the root view; whoever owns what `context`
    // and `panels` refer to frees it first.
    // @reflect ignore=true
    class TimelineController : public newui::Controller, public ScriptTimeline {
    public:
        // The timeline in the bottom dock and the right dock's Timeline panel, both made before this. The panel shows the settings and has
        // what is typed there applied to the document; a value the document refuses, or a work range outside the animation, is said in
        // the status bar.
        // `selection` is what Key and Unkey work on, and what the rows follow. The Xsheet panel shows the same rows' keyed parameters as
        // columns and has what is typed into its cells applied (exposeCells).
        TimelineController(WorkspaceContext& context, PanelsController& panels, TimelineView& view, TimelinePanel& panel, XsheetPanel& xsheet,
                           SelectionModel& selection);

        // view.timeline, the timeline.* transport commands, timeline.loop, timeline.key (K) / timeline.unkey (Shift+K), timeline.autoKey,
        // and what the timeline ring runs (docs/command-index.md): the key verbs, Selected / All, Pin, Keys / Curves, Full view, Normalise
        // and Fit.
        void registerCommands(CommandRegistry& commands);

        // Keys the transforms of the selection at the playhead (SketchDocument::keyTransforms), or removes those keys; one undo step,
        // and what happened is said in the status bar.
        void keySelection();
        void unkeySelection();
        void setAutoKey(bool on);

        TimelineView& view() { return view_; }
        // The timeline's rows: rebuilt after every graph change, selection change and new document, and when a row is opened or closed.
        TimelineRowModel& rows() override { return *rows_; }

        // ---- Selected keys ----
        // The keys picked in the timeline (not the canvas selection). Keys that an edit or undo removed drop out; a key that was moved is
        // followed to its new time.
        std::vector<KeyRef> selectedKeys() const override { return std::vector<KeyRef>(keys_.begin(), keys_.end()); }
        void setSelectedKeys(const std::vector<KeyRef>& keys) override;
        void clearSelectedKeys() { setSelectedKeys({}); }
        // A press on a key of row `row` (index into rows().rows()) at `frame`: a parameter's key, or every key on that frame under a
        // summary row. Replaces the selection unless those keys are all selected already (so a drag can start on any of them);
        // `additive` adds them, or removes them when all are selected. True when, without `additive`, they were all selected already:
        // a tap there opens the timeline ring.
        bool pickKeys(std::size_t row, double frame, bool additive);
        // The keys of rows firstRow..lastRow (summary rows bring every key under them) between the two frames, both included;
        // replaces the selection unless `additive`.
        void boxKeys(std::size_t firstRow, std::size_t lastRow, double firstFrame, double lastFrame, bool additive);
        // Moves the selected keys by whole frames, or scales their times about the playhead; one undo step each, said in the status bar.
        void moveSelectedKeys(int frames);
        void scaleSelectedKeys(double factor);
        void deleteSelectedKeys();
        void setSelectedInterp(jitnodes::KeyInterp interp);
        // Eases into and / or out of the selected keys (bezier, flat handles reaching kEaseInfluence of the segment); one undo step.
        void easeSelectedKeys(bool easeIn, bool easeOut);
        // Gives the selected keys automatic bezier tangents (the segments on both sides become bezier); one undo step.
        void autoTangentSelectedKeys();
        // How far an ease preset's flat handle reaches: a half of the segment, a firmer ease than Smooth (which is a third).
        static constexpr float kEaseInfluence = 0.5f;
        // Copy keeps the selected keys (GraphDocument::copyGraphKeys); Paste puts them back on their parameters with the earliest at
        // `frame` (the playhead without one), as one undo step, and selects what it pasted. Both say what they did in the status bar.
        void copySelectedKeys() override;
        void pasteKeys(std::optional<int> frame = std::nullopt) override;
        const std::vector<KeyCopy>& copiedKeys() const override { return copied_; }
        // Selected / All and Pin (TimelineRowModel), said in the status bar.
        void toggleScope();
        void togglePinned();
        // The hub of the timeline ring: how many keys are selected, or "Timeline".
        std::string ringTitle() const;
        // A drag of the selection, from the lanes: live while it goes, one undo step at the end.
        void dragKeys(const TimelineKeyDrag& drag);
        // The same in Curves mode, the keys' values moving too (by each curve's offset).
        void dragCurveKeys(const TimelineCurveDrag& drag);
        // A drag of a tangent handle in Curves mode (timelinecurves::setHandle): live, one undo step at the end (endKeyDrag).
        void dragHandle(const TimelineHandleDrag& drag);
        void endKeyDrag();
        bool isDraggingKeys() const { return dragging_; }
        TimelinePanel& panel() { return panel_; }
        void choose(TimelinePanel::Setting setting, std::optional<double> value);
        // The timeline is on show when the bottom dock is, which Settings::docks remembers, or in the full view.
        bool isShown() const { return view_.isFullView() || !panels_.dockCollapsed(DockSide::Bottom); }
        // Shows or hides the bottom dock; hiding it stops playback (and leaves the full view first, which already counts as shown).
        void setShown(bool shown);

        // ---- Curves mode and the full view (docs/timeline-research.md, stage 5) ----
        // Keys mode (rows of keys) or Curves mode (one graph of value against time); the selection is the same in both.
        bool isCurves() const override { return curves_; }
        void setCurves(bool on) override;
        // Normalise on: each curve spans the height; off: one shared scale with a value axis.
        bool isNormalised() const override { return normalise_; }
        void setNormalised(bool on) override;
        void fitCurves() override { view_.fitCurves(); }
        // The timeline over the canvas area with the "Canvas > Dope sheet" crumb (Tab over the timeline; Esc or the crumb leave). The
        // bottom dock is collapsed meanwhile and comes back as it was. Needs an open document.
        bool isFullView() const override { return view_.isFullView(); }
        void setFullView(bool on) override;
        // Which curves Curves mode shows and which one it edits (TimelineView).
        bool isCurveShown(const CurveId& curve) const override { return view_.isCurveShown(curve); }
        void setCurveShown(const CurveId& curve, bool shown) override { view_.setCurveShown(curve, shown); }
        std::optional<CurveId> editedCurve() const override { return view_.editedCurve(); }
        void setEditedCurve(std::optional<CurveId> curve) override { view_.setEditedCurve(curve); }

        // ---- The Xsheet (docs/timeline-research.md, stage 6) ----
        XsheetPanel& xsheet() { return xsheet_; }
        // The Xsheet's columns: every parameter row of the timeline with keys (not an expression), titled by its object and caption.
        std::vector<XsheetColumn> xsheetColumns() const;
        // A number typed over frames first..last of an Xsheet column (GraphDocument::setGraphExposure: held for a held column, keys on
        // every frame for another); one undo step, said in the status bar. False when nothing changed.
        bool exposeCells(std::size_t column, int first, int last, float value);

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
        // On (the default): playback starts the play range over at its end. Off: it stops on the last frame. Not saved.
        bool isLooping() const { return loop_; }
        void setLooping(bool on);
        // Needs a running run loop. From the end of the play range, or from outside it, playback starts at its first frame.
        void play();
        void stop();
        void togglePlay();
        // Plays `seconds` of the animation from where the playhead is, wrapping from the end of the play range to its start (with Loop
        // off it stops there instead); false, and nothing moves, while the time cannot move. The play timer calls this with the time
        // that passed.
        bool advance(double seconds);

        // Another document is on show (New or an open): playback stops and the strip reads it.
        void documentShown();
        // The document's graph changed: the bar, the rows and the picked keys follow. A graph change calls it, except while a script runs; the
        // workspace calls it when the script is done.
        void documentChanged();

        // Asked before every move, besides there being an open, unlocked document. The answer starts true and every listener is asked;
        // any of them may set it false, none sets it back to true.
        newui::Delegate<TimelineController, bool&> canMoveTime;
        // A click or Return in the strip or the panel is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelineController> onControlUsed;
        // Key or Unkey changed the document, so the panels show it again.
        newui::Delegate<TimelineController> onEdited;
        // The timeline ring is asked for at a point of the lanes (their coordinates): a right press there, or a tap on keys that were
        // selected already.
        newui::Delegate<TimelineController, const newui::Point&> onRingRequested;
        // The full view came or went.
        newui::Delegate<TimelineController> onFullViewChanged;

    protected:
        void beforeDestruction() override;

    private:
        bool canMove();
        // Whether any of the keys is on a locked animation layer; the document then reports it (onLayerRefused).
        bool refusedOnLockedLayer(const std::vector<KeyRef>& keys);
        void cancelTimer();
        void refresh();   // the strip and the panel show the document as it is
        void showRows();
        std::string rowsCaption() const;
        void pruneKeys();
        void showKeys();
        void startDrag(const std::string& description);
        void dragSelected(double from, double to, bool scale, const std::map<CurveId, double>* valueOffset);

        WorkspaceContext& context_;
        PanelsController& panels_;
        TimelineView& view_;     // owned by the view it sits in (the bottom dock, or the canvas in the full view)
        TimelinePanel& panel_;
        XsheetPanel& xsheet_;
        SelectionModel& selection_;
        TimelineRowModel* rows_ = nullptr;   // owned by this controller, made first in the constructor
        ScriptTimelineHost scriptHost_;   // what curvy.timeline reaches
        std::set<KeyRef> keys_;
        std::vector<KeyCopy> copied_;
        bool tapOpensRing_ = false;   // the last press was on keys that were all selected already
        // A key drag: the graph before it, the keys as they were, and where the selection started.
        bool dragging_ = false;
        std::string dragDescription_;
        jitnodes::GraphSnapshot dragBefore_;
        std::map<std::tuple<NodeRef, std::string, std::uint32_t>, std::vector<jitnodes::Keyframe>> dragOriginals_;   // by node, parameter, animation layer
        std::vector<KeyRef> dragKeys_;
        bool loop_ = true;
        bool curves_ = false;
        bool normalise_ = true;
        bool dockCollapsedBeforeFullView_ = false;
        bool documentOpen_ = false;
        double position_ = -1.0;   // where playback is, in frames and fractions; only whole frames are shown
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        std::uint64_t run_ = 0;   // a tick of an earlier play() finds another number and ends its timer
        std::chrono::steady_clock::time_point lastTick_;
    };

}
