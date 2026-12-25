#pragma once

#include "curvy/ui/timeline/timelinelanes.h"
#include "curvy/ui/timeline/timelineruler.h"
#include "curvy/document/timelinestate.h"

#include <newui/component.h>
#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

namespace curvy {

    // The timeline in the bottom dock (mockup docs/mockups/timeline.html, Resources/timeline.newui; design docs/timeline-research.md): one
    // bar with the frame being shown, the range and frame rate, First / Previous / Play / Next / Last, Loop, Key and Auto-key, then the
    // ruler (TimelineRuler) over the rows: the headers (TimelineHeaders) at the left and the lanes (TimelineLanes) under the ruler, scrolled
    // together. It only shows a TimelineState and the rows it is given and says what the user did; TimelineController owns the playhead and
    // the rows. In Curves mode the bar also has Normalise, Fit and the readout; in the full view (the timeline over the canvas area) it
    // starts with the "Canvas > Dope sheet" crumb. Which curves show, the edited curve and the value ranges are the view's own.
    // @reflect ignore=true
    class TimelineView : public newui::SubView {
    public:
        // @reflect ignore=true
        enum class Action { First, Previous, PlayStop, Next, Last, Loop, Key, AutoKey, Normalise, Fit, LeaveFullView, ChooseLayer, CameraView, Effects,
                            MotionBlur };

        // Loads timeline.newui as its own child and fills the space its parent's layout gives it. Throws std::runtime_error when the
        // resource does not load.
        TimelineView();

        TimelineRuler& ruler() { return *ruler_; }
        TimelineHeaders& headers() { return *headers_; }
        TimelineLanes& lanes() { return *lanes_; }
        const TimelineRowsShown& rowsShown() const { return shown_; }
        void show(const TimelineState& state);
        // New rows (the scroll position is kept, within the new height) and the caption over the headers.
        void showRows(std::vector<TimelineRow> rows, std::vector<TimelineRowValue> values, const std::string& caption);
        // The values at the playhead changed (the time moved), the rows did not.
        void showValues(std::vector<TimelineRowValue> values);
        // The selected keys, drawn in the accent.
        void showSelection(std::set<KeyRef> selected);
        // Scrolls the rows by `pixels` (down positive), within what there is.
        void scrollBy(float pixels);
        void restyle();
        // Where the pointer is over the ruler or the rows (this view's coordinates), when the mouse is over the timeline; for Space there.
        std::optional<newui::Point> pointer() const;
        // AN-19: the animation layer chooser left of Key (Action::ChooseLayer opens the layer list). Shows the active layer's name with a
        // lock when it is locked; for a layer other than the Base the chooser and Key take its colour (0xRRGGBB), for the Base they are plain.
        void showLayer(const std::string& name, std::optional<std::uint32_t> colour, bool locked);
        newui::Button& layerChooser() { return *layer_; }
        newui::Button& keyButton() { return *key_; }
        // Camera view on or off; shown while the document has a camera.
        newui::Button& cameraButton() { return *camera_; }

        // Curves mode, Normalise on or off. Entering Curves frames the curves (fitCurves).
        void showCurves(bool curves, bool normalise);
        // Frames every shown curve again: each its own range, and one shared range over them all.
        void fitCurves();
        bool isCurveShown(const CurveId& curve) const { return shown_.hidden.count(curve) == 0; }
        void setCurveShown(const CurveId& curve, bool shown);
        std::optional<CurveId> editedCurve() const { return shown_.edited; }
        // The only curve that takes edits (the others are drawn thin); none: every shown curve does.
        void setEditedCurve(std::optional<CurveId> curve);
        std::string readout() const;

        // Moves the timeline over `over` (filling it) for the full view, or back to the parent it had before with nullptr.
        void setFullView(newui::SubView* over);
        bool isFullView() const;

        newui::Delegate<TimelineView, Action> onAction;
        // A press on the twirl of a layer, group or the document's row.
        newui::Delegate<TimelineView, const TimelineRow&> onRowToggled;
        // A frame picked on the ruler or typed in the frame field, not clamped.
        newui::Delegate<TimelineView, int> onFrameChosen;
        // A click, a scrub or Return in the timeline is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelineView> onUsed;

    private:
        void readFrame();
        void fill(newui::View& placeholder, newui::SubView& content);
        // Gives a range to every curve that has none yet (a new curve, or a shown one before the first shared range).
        void frameNewCurves();
        void markRows();

        newui::SubView* content_ = nullptr;
        newui::View* home_ = nullptr;       // the parent to go back to; set while in the full view
        newui::SubView* sizedHost_ = nullptr;
        newui::View* crumb_ = nullptr;
        newui::Button* normalise_ = nullptr;
        newui::Button* fit_ = nullptr;
        newui::Label* readout_ = nullptr;
        newui::Button* play_ = nullptr;
        newui::Button* loop_ = nullptr;
        newui::Button* autoKey_ = nullptr;
        newui::Button* layer_ = nullptr;
        newui::Button* key_ = nullptr;
        newui::Button* camera_ = nullptr;
        newui::Button* effects_ = nullptr;
        newui::Button* motionBlur_ = nullptr;
        std::optional<std::uint32_t> layerColour_;
        newui::TextField* field_ = nullptr;
        newui::Label* range_ = nullptr;
        newui::Label* caption_ = nullptr;
        std::vector<newui::Control*> barControls_;   // disabled while no document is open
        TimelineRuler* ruler_ = nullptr;
        TimelineHeaders* headers_ = nullptr;
        TimelineLanes* lanes_ = nullptr;
        TimelineRowsShown shown_;
        std::optional<newui::Point> pointer_;
        TimelineState state_;
        bool updating_ = false;
    };

}
