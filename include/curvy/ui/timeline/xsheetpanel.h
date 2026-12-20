#pragma once

#include "curvy/document/noderef.h"
#include "curvy/ui/workspace/panel.h"
#include "curvy/document/timelinestate.h"

#include <jitnodes/graph/animation.h>

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // One column of the Xsheet: a keyed parameter of the timeline's rows. Held columns (every key holds its value: switches, drawings)
    // read as exposures; the others show their keys' values on the frames that hold a key.
    // @reflect ignore=true
    struct XsheetColumn {
        std::string title;
        std::uint32_t colour = 0;   // the object's label colour, 0xRRGGBB
        NodeRef node;
        std::string param;
        std::uint32_t layer = 0;    // the animation layer whose keys the column shows (and typing writes)
        bool held = false;
        std::vector<jitnodes::Keyframe> keyframes;
    };

    // A number typed over cells: the column, the frames (both included) and the value.
    // @reflect ignore=true
    struct XsheetEdit {
        std::size_t column = 0;
        int first = 0;
        int last = 0;
        float value = 0.0f;
    };

    // The exposure sheet laid vertically (mockup docs/mockups/xsheetPanel.html): a frame column, then a column per keyed parameter, a row per
    // frame of the range. A held column writes its value where it changes and a bar while it holds; another column writes the value on
    // its keys. The playhead's row is highlighted, each second gets a stronger line. A press on a frame number moves the playhead; a press
    // on a cell selects it (drag or Shift: a run of the column). Typed digits, '.' and '-' go into the selection's first cell; Return sets
    // the run (onCellsTyped), Esc drops what was typed or, with nothing typed, hands the keyboard back (onDone). Up / Down move the selection.
    // @reflect ignore=true
    class XsheetView : public newui::SubView {
    public:
        static constexpr float kHeaderHeight = 22.0f;
        static constexpr float kRowHeight = 18.0f;
        static constexpr float kFrameWidth = 36.0f;
        static constexpr float kColumnWidth = 58.0f;

        XsheetView();
        void paint(BLContext& ctx) override;

        void showColumns(std::vector<XsheetColumn> columns);
        void showState(const TimelineState& state);
        const std::vector<XsheetColumn>& columns() const { return columns_; }
        // Follow: the playhead's row is scrolled into view whenever the frame changes.
        bool following() const { return follow_; }
        void setFollowing(bool follow);
        float scroll() const { return scroll_; }
        void scrollTo(float pixels);

        // Where a frame's row and a column are drawn (this view's coordinates).
        float rowTop(int frame) const;
        float columnLeft(std::size_t column) const;
        // The frame of the row under `y` (inside the range), and the column under `x` (none over the frame column).
        std::optional<int> frameAt(float y) const;
        std::optional<std::size_t> columnAt(float x) const;
        // The text a column's cell shows ("" for a held frame or no key), and whether that frame holds.
        std::string cellText(std::size_t column, int frame) const;
        bool cellHolds(std::size_t column, int frame) const;

        // The cells picked: one column and a run of frames.
        // @reflect ignore=true
        struct Selection {
            std::size_t column = 0;
            int first = 0;
            int last = 0;
        };
        std::optional<Selection> selection() const { return selection_; }
        void select(std::size_t column, int first, int last);
        const std::string& typed() const { return typed_; }

        newui::Delegate<XsheetView, int> onFrameChosen;
        newui::Delegate<XsheetView, const XsheetEdit&> onCellsTyped;
        newui::Delegate<XsheetView> onDone;

    private:
        bool key(std::uint32_t vk);
        void reveal(int frame);
        float contentHeight() const;

        std::vector<XsheetColumn> columns_;
        TimelineState state_;
        bool follow_ = true;
        float scroll_ = 0.0f;
        std::optional<Selection> selection_;
        std::optional<int> anchor_;   // the frame a drag or Shift press runs from
        bool dragging_ = false;
        std::string typed_;
    };

    // The Xsheet panel of the right dock (Resources/xsheetPanel.newui): what the timeline's rows hold, as the XsheetView, under a caption
    // naming those rows and the Follow switch. TimelineController fills it and applies what is typed.
    // @reflect ignore=true
    class XsheetPanel : public Panel {
    public:
        static constexpr float kDefaultBodyHeight = 420.0f;

        // Throws std::runtime_error when Resources/xsheetPanel.newui does not load.
        XsheetPanel();

        XsheetView& view() { return *view_; }
        void showColumns(std::vector<XsheetColumn> columns, const std::string& caption);
        void showState(const TimelineState& state) { view_->showState(state); }
        newui::Toggle& followToggle() { return *follow_; }

    private:
        newui::SubView* content_ = nullptr;
        newui::View* box_ = nullptr;
        XsheetView* view_ = nullptr;
        newui::Label* caption_ = nullptr;
        newui::Toggle* follow_ = nullptr;
    };

}
