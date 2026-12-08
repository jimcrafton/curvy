#pragma once

#include "curvy/ui/tools/tool.h"

#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // Never the current tool: it only carries the snap settings so the Trace ring's Snap slot can open them on the tool options card (the
    // slot's own press switches snapping on or off). The flags live in Settings::snap, which every trace tool's Snapper reads.
    // @reflect ignore=true
    class SnapTool : public Tool {
    public:
        explicit SnapTool(ToolContext context) : context_(std::move(context)) {}

        std::string id() const override { return "snap"; }
        std::string title() const override { return "Snap"; }
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Applies to every trace tool"; }

    private:
        ToolContext context_;
    };

}
