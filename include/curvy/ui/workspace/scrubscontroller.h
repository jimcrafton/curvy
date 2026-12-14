#pragma once

#include "curvy/scripting/scriptmodule.h"
#include "curvy/services/scrubset.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/toolframe.h>

#include <string>

namespace curvy {

    class ScrubDesigner;

    // The scrub keys: the ScrubSet read from Resources/scrubs.json5 with the user's scrubs.json5 on top, handed to the document
    // (GraphDocument::setScrubTypes) whenever it changes; the scrubs.* commands, the scrub designer's window, and what curvy.scrubs works on.
    // Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class ScrubsController : public newui::Controller, public ScriptScrubs {
    public:
        ScrubsController(WorkspaceContext& context, GraphView& graph, CommandsController& commands);

        // curvy.scrubs: the set a script edits; scrubsChanged saves the user's scrubs.json5 and gives the document the new entries.
        ScrubSet& scrubSet() override { return scrubs_; }
        void scrubsChanged() override;

        // Reads the scrub set (`path`, default Resources/scrubs.json5, and the user's scrubs.json5), gives the document its entries and logs
        // what it could not use. The Select tool's chip reads the entries each time it shows, so nothing else needs telling.
        void loadScrubs(const std::string& path = std::string());
        void registerScrubCommands();      // scrubs.reload, scrubs.designer
        const ScrubSet& scrubs() const { return scrubs_; }
        // Makes `scrubs` the set in use, as Save does (the Settings dialog's Scrubbing page, live).
        void useScrubs(const ScrubSet& scrubs);

        // The scrub designer (docs/scrub-designer-plan.md, stage 3): a window of its own, made the first time, started from the set in use
        // whenever it is opened hidden.
        void openScrubDesigner();
        ScrubDesigner* scrubDesigner() { return scrubDesigner_; }
        newui::ToolFrame* scrubDesignerFrame() { return scrubFrame_; }
        // The designer's draft becomes the set in use (its Save): the user's scrubs.json5 is written and the document takes the entries.
        void saveScrubDesign();

    protected:
        void beforeDestruction() override;
        void notification(newui::Component& component, Operation operation) override;

    private:
        void buildScrubDesigner();
        // The designer's "This shape adds": the selected shape's own scrub keys, or hidden with nothing selected.
        void showShapeAdds();
        std::string saveDefaultScrubs();

        WorkspaceContext& context_;
        GraphView& graph_;
        CommandsController& commands_;
        ScrubSet scrubs_;
        newui::ToolFrame* scrubFrame_ = nullptr;         // owned by this
        ScrubDesigner* scrubDesigner_ = nullptr;         // the designer window's root view owns it
    };

}
