#pragma once

#include "curvy/services/commandregistry.h"
#include "curvy/ui/timeline/animlayerspanel.h"
#include "curvy/ui/timeline/timelineview.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/runloop.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class PanelsController;
    struct PanelMenuEntry;

    // The animation layers in the editor (AN-19, layout C; docs/mockups/animLayers.html, "Owner's decisions"): the timeline bar's layer
    // chooser and its popup (AnimLayersCard), the Anim Layers panel, the layers.* commands, the list's ⋯ menu, and the cues of an active
    // layer other than the Base: the chooser and Key in the layer's colour, a thin frame and a badge on the canvas, and the layer in the
    // hint bar. A refused edit flashes its reason by the pointer. Owned by the root view; whoever owns what `context` and `panels` refer
    // to frees it first.
    // @reflect ignore=true
    class AnimLayersController : public newui::Controller {
    public:
        AnimLayersController(WorkspaceContext& context, PanelsController& panels, TimelineView& timeline, AnimLayersPanel& panel, AnimLayersCard& card);

        // layers.add, layers.remove, layers.mergeDown, layers.bake, layers.next, layers.previous, layers.toggleMute, layers.toggleSolo,
        // layers.toggleLock (docs/command-index.md). Each document change is one undo step; a refusal is said in the hint bar.
        void registerCommands(CommandRegistry& commands);

        // What the commands do, for the buttons, the menu and tests; false (said) when refused or when there is nothing to do.
        bool addLayer();
        bool removeLayer();
        bool mergeDown();
        bool bake();
        // The next layer up (or down) becomes active, the Base below the bottom one; stops at the ends.
        bool stepActive(int delta);
        bool toggleMute();
        bool toggleSolo();
        bool toggleLock();
        bool duplicateLayer();
        bool selectLayerKeys();
        bool setColour(std::uint32_t colour);
        // The ⋯ menu's lines for the active layer.
        std::vector<PanelMenuEntry> menuEntries();

        // The chooser's popup, above the chooser on the canvas.
        void toggleCard();
        AnimLayersCard& card() { return card_; }
        AnimLayersPanel& panel() { return panel_; }

        // Shows the document's layers everywhere again (the panel, the popup, the chooser, the canvas cue, the hint).
        void refresh();
        // Draws the frame, the badge and a refusal's flash over the canvas (from the workspace's paint over the canvas).
        void paintCanvasCue(BLContext& ctx);
        // The reason of a refused edit, by the pointer, for a moment.
        void flashRefusal(const std::string& message);
        const std::string& flashText() const { return flash_; }
        // What the canvas badge says, "" with the Base active.
        std::string badgeText() const;

        // The active layer, its lock, or auto-key changed: where an edit goes is shown again (the Transform and Node panels' marks).
        newui::Delegate<AnimLayersController> onTargetsChanged;
        // A layer's keys are to be selected in the timeline.
        newui::Delegate<AnimLayersController, const std::vector<KeyRef>&> onSelectKeys;

    protected:
        void beforeDestruction() override;

    private:
        bool attempt(const std::string& done, const std::function<void()>& edit);
        void say(const std::string& text);
        bool needLayer();

        WorkspaceContext& context_;
        PanelsController& panels_;
        TimelineView& timeline_;
        AnimLayersPanel& panel_;
        AnimLayersCard& card_;
        std::string targets_;   // active layer, its lock and auto-key, as last shown
        bool documentOpen_ = false;
        std::string flash_;
        newui::Point flashAt_;
        newui::RunLoop::TimerHandle flashTimer_ = newui::RunLoop::kInvalidTimerHandle;
    };

}
