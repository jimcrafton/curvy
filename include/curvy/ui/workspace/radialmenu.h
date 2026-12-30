#pragma once

#include "curvy/services/ringset.h"

#include <newui/delegate.h>
#include <newui/geometry.h>
#include <newui/subview.h>

#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    // Where the pointer is relative to a ring, with no drawing involved.
    namespace radiallayout {
        constexpr double hubRadius = 46.0;
        constexpr double ringRadius = 118.0;
        constexpr double reach = 200.0;     // beyond this the pointer is outside the ring
        constexpr double slotWidth = 132.0;
        constexpr double slotHeight = 34.0;
        constexpr int hub = -1;
        constexpr int outside = -2;
        // Rings of more than denseCount slots use the dense layout (docs/mockups/ringLayout.html): a larger radius, the side pills pushed
        // outward into two columns, a long label growing the pill outward, and an even count turned half a slot.
        constexpr int denseCount = 8;
        constexpr double denseRadius = 146.0;
        constexpr double densePush = 36.0;

        bool dense(int count);
        double radiusFor(int count);
        // The turn a ring is drawn with: its bottomSlot's, else half a slot for a dense ring of an even count, else none.
        double phaseOf(const RadialRing& ring);

        // Slot i of n has its point on the ring's circle, at the top for i = 0 and going clockwise.
        // `phase` turns the whole ring clockwise by that fraction of a circle.
        newui::Point slotCenter(int index, int count, double phase = 0.0);
        // The centre of the slot's pill, `width` wide: on the slot's point, or pushed outward in a dense ring.
        newui::Point pillCenter(int index, int count, double phase = 0.0, double width = slotWidth);
        // The slot nearest to the direction of (dx, dy) from the ring's centre, the hub, or outside (past `reachLimit`).
        int slotAt(double dx, double dy, int count, double phase = 0.0, double reachLimit = reach);
        // Where a slot's option box sits relative to the ring's centre: inside the slot's pill, at its outer end (the left end for a slot on
        // the left side of the ring, the right end otherwise), as in docs/mockups/tooloptions.html.
        newui::Point optionBoxCenter(int index, int count, double phase = 0.0, double width = slotWidth);
        // True when the slot's outer end is its left end.
        bool slotOnLeft(int index, int count, double phase = 0.0);
        // The pill width for a label `labelWidth` pixels wide: slotWidth, or longer in a dense ring.
        double pillWidth(int count, double labelWidth);
        constexpr double optionBoxReach = 13.0;   // the box's tap target, a pen-sized circle
    }

    // The ring menu: opened at a point (the pen or the cursor), it names itself in the hub, runs a slot's command on a tap or on its
    // key, and runs the hub's command (the "..." dialog) on a tap of the centre. A press that opened it also works as a flick:
    // release over a slot to choose it.
    // @reflect ignore=true
    class RadialMenu : public newui::SubView {
    public:
        RadialMenu();

        void open(const RadialRing& ring, const newui::Point& center, bool openedByPress);
        void close();
        bool isOpen() const { return open_; }
        const RadialRing& ring() const { return ring_; }
        int hot() const { return hot_; }
        const newui::Point& center() const { return center_; }
        // How far from the centre the pointer still picks a slot: radiallayout::reach, or past the farthest pill of a dense ring.
        double reachLimit() const { return reach_; }

        // Keys while open; returns true when the key was used. With `options` (Shift held) a slot that has options runs its optionsCommand.
        bool handleKey(const std::string& key, bool options = false);
        bool handleEscape();

        newui::Delegate<RadialMenu, const std::string&> onCommand;
        // The ring closed with no choice: Escape, or a press outside it.
        newui::Delegate<RadialMenu> onCancelled;
        // Asked for every command of the ring when it is drawn and chosen. A command it refuses is shown dimmed and does nothing (the ring
        // stays open); the answer starts true. Nobody answers: every command is enabled.
        newui::Delegate<RadialMenu, const std::string&, bool&> isEnabled;
        bool commandEnabled(const std::string& command);
        // A dimmed command was chosen: whoever knows why it cannot run says so. The ring stays open.
        newui::Delegate<RadialMenu, const std::string&> onRefused;

        // Design mode (the ring designer's preview): the ring stays open in the middle of the view, gaps are drawn as outlines and the slot
        // `picked` (radiallayout::hub for the hub) is lit. A press picks a slot or the hub (onPicked), a drag from one slot to another moves
        // it (onMoved), and nothing runs.
        // `marks` (one per slot, may be shorter) adds what only the designer shows: markChanged an amber dot, markUnknown a red slot. Each slot's
        // index is written beside it.
        static constexpr std::uint8_t markChanged = 1, markUnknown = 2;
        void design(const RadialRing& ring, int picked, const std::vector<std::uint8_t>& marks = {});
        bool designing() const { return designing_; }
        // The slot a command dragged from elsewhere would land on, lit while it is over it; radiallayout::outside for none.
        void setDropTarget(int slot);
        // The slot, the hub or outside at a point of this view.
        int slotAtPoint(const newui::Point& pt) const { return hitAt(pt); }
        newui::Delegate<RadialMenu, int> onPicked;
        newui::Delegate<RadialMenu, int, int> onMoved;
        // Design mode: a slot dragged out of the ring (let go outside it), and a double click on a slot or the hub.
        newui::Delegate<RadialMenu, int> onDraggedOut;
        newui::Delegate<RadialMenu, int> onDoubleClicked;
        // Where the option box of the slot last chosen through its options command sat (the menu's own pixels, the ring's centre included):
        // the point a card opened by that command should sit beside, so the pointer has no distance to travel.
        const newui::Point& optionAnchor() const { return optionAnchor_; }

        void paint(BLContext& ctx) override;

    private:
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseMove(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseUp(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleDoubleClick(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        void choose(int hit, bool options = false);
        int optionBoxAt(const newui::Point& pt) const;
        int hitAt(const newui::Point& pt) const;
        void measureSlots();
        double widthOf(int index) const;

        RadialRing ring_;
        double phase_ = 0.0;
        double reach_ = radiallayout::reach;
        newui::Point extent_;                   // half the width and height the pills cover around the centre
        std::vector<double> widths_;
        newui::Point center_;
        newui::Point optionAnchor_;
        bool open_ = false;
        bool openedByPress_ = false;
        int hot_ = radiallayout::outside;
        bool designing_ = false;
        int picked_ = radiallayout::outside;
        int pressed_ = radiallayout::outside;   // design mode: the slot a press started on
        int dropTarget_ = radiallayout::outside;
        std::vector<std::uint8_t> marks_;
    };

}
