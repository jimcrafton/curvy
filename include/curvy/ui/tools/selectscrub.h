#pragma once

#include "curvy/document/scrubtags.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/ui/tools/textguides.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/ui/widgets/numberscrubber.h"

#include <jitnodes/graph/serialize.h>
#include <newui/color.h>
#include <newui/geometry.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Hold-key scrubbing in the Select tool (docs/shell-plan.md S5, docs/tools.md). When the pointer rests on a part of a shape (its outline or
    // its fill) the part is outlined dashed and a chip beside the pointer shows the keys of the parameters tagged scrub:<key> there
    // (scrubEntries). While the chip shows, one of its keys is taken from the key map: holding it and moving along the scrub axis (sideways by
    // default, Settings::scrubAxis) scrubs that parameter from where the key went down, Shift snaps, the release makes one undo step and Esc
    // puts the value back. The pointer is hidden while scrubbing and put back where the key went down. The card with the value and its slider
    // stays where the key went down. DG-45: the move, rotate and scale keys follow the Select tool's Object / Local mode (scrubEntries with
    // the mode): their key boxes are drawn in the handles' colour of that mode and the hint names "(object)" or "(local)".
    // EX-22: with an artboard selected, resting on its name or on it where there is no artwork shows the artboard's own keys (scrubEntriesOf).
    // EX-25: with a camera selected, resting on its edge or name shows the camera's.
    // TX-13: over a text the parts are a letter (outlined as the font draws it) and the gap between two letters (an amber line), found in the
    // text's layout; the chip stays while the pointer goes from letter to letter. A kerning scrub shows the pair and its value at the gap,
    // a font scrub a list of the fonts around the one shown. A tap on the font's key runs that key's own command.
    // @reflect ignore=true
    // @ui role=tool: the Select tool's scrub chip and card: handles the held key and the pointer while scrubbing, paints the part's outline, the chip and the card
    class SelectScrub {
    public:
        // How long the pointer rests on a part before the chip shows.
        static constexpr int restMs = 150;
        // A font key let go sooner than this, without a change, was a tap.
        static constexpr int tapMs = 400;

        explicit SelectScrub(const ToolContext& context);
        ~SelectScrub();
        SelectScrub(const SelectScrub&) = delete;
        SelectScrub& operator=(const SelectScrub&) = delete;

        // The pointer moved with no button down: a new part hides the chip and starts the rest again; off every part it hides.
        void hover(const newui::Point& view);
        // The rest is over: shows the chip for the part under the pointer (what the timer started by hover does).
        void settle();
        // Hides the chip and forgets the part (a press, another tool, the graph or a ring).
        void hide();

        bool chipShown() const { return chip_; }
        ShapePart part() const { return part_; }
        // The artboard or camera whose keys the chip is for; invalid when it is for a part of a shape.
        const NodeRef& sheet() const { return sheet_; }
        // The text whose letter or gap the pointer is on, and the letter's first character or the gap's (TextCarets); else invalid.
        const NodeRef& textTarget() const { return text_; }
        // The text at a canvas point, its strokes included; invalid under another shape.
        NodeRef textAt(const newui::Point& view);
        std::size_t character() const { return character_; }
        const GapFlash& flash() const { return flash_; }
        // What the chip offers, in chain order (an expression-driven entry is listed but never scrubbed).
        const std::vector<ScrubEntry>& entries() const { return entries_; }

        // True when the chip shows and `key` (no Ctrl or Alt) is one of its keys that can be scrubbed, so the key map does not get it.
        bool claims(const ToolKeyEvent& key) const;
        // A key went down: starts a scrub on a claimed key; while scrubbing, Esc puts the value back and the held key's repeats are used.
        // True when the key was used.
        bool keyDown(const ToolKeyEvent& key);
        // The held key went up: the scrub ends as one undo step. True when the key was used.
        bool keyUp(const ToolKeyEvent& key);
        // The pointer moved while scrubbing (Shift snaps).
        void move(const newui::Point& view, std::uint32_t keys);
        // Drops a scrub in progress, putting the value back, and hides the chip.
        void cancel();

        bool scrubbing() const { return scrubbing_; }
        // The entry being scrubbed and its value now; only while scrubbing.
        const ScrubEntry& scrubbed() const { return scrubbed_; }
        double value() const { return value_; }

        // The card while scrubbing, in canvas pixels: placed so the thumb lies under the pointer where the key went down, then moved only as
        // far as it takes to stay inside the canvas. It stays there for the whole scrub. The thumb's centre for the value now; a value
        // without a range has no slider, and its card is centred on that point instead.
        newui::Rect cardBounds() const;
        std::optional<newui::Point> thumbCentre() const;

        void paint(BLContext& ctx) const;

        // How far the pointer at `view` has travelled along the scrub axis (Settings::scrubAxis; up is more on the vertical axis), scaled
        // by Settings::scrubSensitivity (100 = one pixel, one unit of travel).
        double travel(const newui::Point& view) const;
        // True while this scrub keeps the pointer hidden (from the key going down until the scrub ends, however it ends).
        bool hidesPointer() const { return pointerHidden_; }

    private:
        void hidePointer();
        void showPointer();
        std::optional<double> fraction(double value) const;
        const ScrubEntry* entryFor(const ToolKeyEvent& key) const;
        bool mayShow() const;
        bool hasTarget() const { return part_ != ShapePart::None || sheet_.valid(); }
        // The selected artboard when `view` is on it or its name; `overShape`: only its name counts.
        NodeRef artboardUnder(const newui::Point& view, bool overShape) const;
        // The selected camera when `view` is on its edge or name.
        NodeRef cameraUnder(const newui::Point& view) const;
        // What the pointer is on in a text; None when it is on none, or on something above it.
        struct TextTarget {
            NodeRef text;
            ShapePart part = ShapePart::None;
            std::size_t character = 0;
        };
        TextTarget textUnder(const newui::Point& view, const std::optional<ShapeHit>& hit);
        // Whether the shape is drawn above every letter of the text.
        bool covers(const ShapeHit& hit, const NodeRef& text);
        bool sheetSelected(const NodeRef& sheet) const;
        std::vector<ScrubEntry> readEntries() const;
        std::string targetName() const;
        void begin(const ScrubEntry& entry);
        void finish(bool keep);
        void restartRest();
        void stopRest();
        void paintPart(BLContext& ctx) const;
        void paintChip(BLContext& ctx) const;
        void paintCard(BLContext& ctx) const;
        void paintFontCard(BLContext& ctx, const newui::Rect& card) const;

        ToolContext context_;
        newui::Point pointer_;
        std::string shapeKey_;
        std::size_t shape_ = 0;
        ShapePart part_ = ShapePart::None;
        NodeRef sheet_;
        NodeRef text_;
        std::size_t character_ = 0;
        GapFlash flash_;
        // covers()'s last answer, and for what.
        jitnodes::GeometryHandle coveredIn_;
        std::string coveredBy_;
        NodeRef coveredText_;
        bool covered_ = false;
        NodeRef node_;
        std::vector<ScrubEntry> entries_;
        TransformMode mode_ = TransformMode::Local;   // the Select tool's mode the entries were read for
        bool chip_ = false;
        std::uintptr_t timer_ = 0;

        bool scrubbing_ = false;
        ScrubEntry scrubbed_;
        std::uint32_t heldVk_ = 0;
        std::chrono::steady_clock::time_point heldSince_;
        newui::Point anchor_;
        double startValue_ = 0.0;
        double value_ = 0.0;
        double raw_ = 0.0;   // where the drag has led, before Shift's snap
        newui::HSVColor startColor_;
        jitnodes::GraphSnapshot before_;
        ScrubDrag drag_;
        bool pointerHidden_ = false;
        newui::Point pointerBefore_;   // in screen pixels, where the key went down
    };

}
