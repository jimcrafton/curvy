#pragma once

#include "curvy/document/artboardsession.h"
#include "curvy/document/noderef.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/tool.h"

#include <blend2d/blend2d.h>
#include <newui/cursor.h>
#include <newui/geometry.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace curvy {

    // Selects the artboard, makes it the active one and says its name.
    void chooseArtboard(const ToolContext& context, const NodeRef& artboard);

    // EX-22: a press on an artboard and the drag after it, for the Artboard and Select tools. Without a handle it moves the artboard (Alt: a
    // copy of it), with what is on it while Settings::artboardsMoveArtwork is on; Shift keeps to 45-degree steps. A handle resizes it (Shift
    // keeps its proportions, Alt its centre). It snaps as the snap settings say (Ctrl: not at all), and lands on whole points where it did
    // not. A finished drag is one undo step.
    // @reflect ignore=true
    class ArtboardDrag {
    public:
        explicit ArtboardDrag(const ToolContext& context);

        // From press() to release() or cancel(), whether it has moved or not.
        bool pressed() const { return phase_ != Phase::None; }
        bool dragging() const { return phase_ == Phase::Moving || phase_ == Phase::Resizing; }

        // `handle` not valid: a move.
        void press(const NodeRef& artboard, const BoxHandle& handle, const ToolEvent& event);
        void move(const ToolEvent& event);
        void release(const ToolEvent& event);
        // Puts back what was dragged.
        void cancel();

        newui::CursorKind cursor() const;
        std::string readout() const;
        void paint(BLContext& ctx) const;

    private:
        enum class Phase { None, Pressed, Moving, Resizing };

        void begin(const ToolEvent& event);
        void update(const ToolEvent& event);
        BLRect movedRect(const ToolEvent& event);
        BLRect resizedRect(const ToolEvent& event);

        ToolContext context_;
        ArtboardSession session_;
        Snapper snapper_;
        SnapResult lastSnap_;
        std::optional<SnapHold> hold_;   // from the start of a drag to its end
        Phase phase_ = Phase::None;
        NodeRef artboard_;
        BoxHandle handle_;
        BLPoint pressAt_;
        newui::Point pressView_;
        newui::Point pointer_;
        std::uint32_t pressKeys_ = 0;
        NodeRef original_;               // the artboard an Alt-drag copied; invalid otherwise
        std::size_t duplicateMark_ = 0;  // the undo depth before the copy
    };

}
