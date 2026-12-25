#pragma once

#include "curvy/ui/tools/tool.h"

#include <optional>
#include <string>
#include <utility>

namespace curvy {

    // EX-31, the Focus tool: in Camera view a click on a layer puts the active camera's focus on that layer's plane, and one beside the artwork
    // on the artboard's. One undo step; with auto-key on, or keys on the focus, it sets a key. It is current only while Camera view shows
    // (CanvasInputController).
    // @reflect ignore=true
    class FocusTool : public Tool {
    public:
        explicit FocusTool(ToolContext context) : context_(std::move(context)) {}

        std::string id() const override { return "focus"; }
        std::string title() const override { return "Focus"; }
        bool worksInCameraView() const override { return true; }
        bool inputDown(const ToolEvent& event) override;
        std::optional<newui::CursorKind> cursorAt(const ToolEvent& event) const override;

    private:
        bool inPicture(const newui::Point& at) const;

        ToolContext context_;
    };

}
