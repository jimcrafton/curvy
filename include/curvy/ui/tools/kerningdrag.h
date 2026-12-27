#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/textlayout.h"
#include "curvy/ui/tools/textguides.h"
#include "curvy/ui/tools/tool.h"

#include <blend2d/blend2d.h>
#include <jitnodes/graph/serialize.h>

#include <cstddef>

namespace curvy {

    // The kerning view in the Select tool (docs/text-plan.md, TX-13; Settings::showKerning): a tick below every gap of the selected texts, with
    // its kerning above it when it has one. Dragging a tick sideways kerns that pair, as one undo step; Shift keeps to tens.
    // @reflect ignore=true
    // @ui role=tool: the Select tool's kerning ticks: draws them over the canvas and handles their drag
    class KerningDrag {
    public:
        explicit KerningDrag(const ToolContext& context) : context_(context), flash_(context) {}

        bool shown() const;
        bool pressed() const { return pressed_; }
        // Whether a tick is under the pointer.
        bool over(const newui::Point& view) const { return tickAt(view).text.valid(); }

        // False when there is no tick under the pointer.
        bool press(const ToolEvent& event);
        void move(const ToolEvent& event);
        void release(const ToolEvent& event);
        // Puts back what was dragged.
        void cancel();
        void paint(BLContext& ctx) const;

    private:
        struct Tick {
            NodeRef text;
            std::size_t character = 0;
        };
        void update(const ToolEvent& event);
        Tick tickAt(const newui::Point& view) const;
        // How far right of where the drag began the pointer is, in the text's own space.
        double travel(const newui::Point& view) const;

        ToolContext context_;
        GapFlash flash_;
        bool pressed_ = false;
        Tick tick_;
        newui::Point pressView_;
        KerningOverrides kerning_;   // when the drag began
        jitnodes::GraphSnapshot before_;
        double amount_ = 0.0;
        double start_ = 0.0;
    };

}
