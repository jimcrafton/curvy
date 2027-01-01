#include "curvy/ui/tools/toolbox.h"

#include <newui/bundle.h>

namespace curvy {

    using namespace newui;

    namespace {
        struct ToolButton {
            const char* name;      // in toolDock.newui
            const char* command;
            const char* icon;      // Resources/icons/<icon>.svg
        };

        constexpr ToolButton kButtons[] = {
            {"selectTool", "tool.select", "tool-select"},
            {"dimensionTool", "tool.dimension", "tool-dimension"},
            {"directSelectTool", "tool.directSelect", "tool-direct-select"},
            {"rectangleTool", "tool.rect", "tool-rectangle"},
            {"ellipseTool", "tool.ellipse", "tool-ellipse"},
            {"polygonTool", "tool.polygon", "tool-polygon"},
            {"starTool", "tool.star", "tool-star"},
            {"lineTool", "tool.line", "tool-line"},
            {"penTool", "tool.pen", "tool-pen"},
            {"pencilTool", "tool.pencil", "tool-pencil"},
            {"paintbrushTool", "tool.paintbrush", "tool-paintbrush"},
            {"scatterTool", "tool.scatter", "tool-scatter"},
            {"textTool", "tool.text", "tool-text"},
            {"scissorsTool", "tool.scissors", "tool-scissors"},
            {"eraserTool", "tool.eraser", "tool-eraser"},
            {"shapeBuilderTool", "tool.shapeBuilder", "tool-shapebuilder"},
            {"eyedropperTool", "tool.eyedropper", "tool-eyedropper"},
            {"gradientTool", "tool.gradient", "tool-gradient"},
            {"lassoTool", "tool.lasso", "tool-lasso"},
            {"artboardTool", "tool.artboard", "tool-artboard"},
            {"rotateTool", "tool.rotate", "tool-rotate"},
            {"scaleTool", "tool.scale", "tool-scale"},
            {"reflectTool", "tool.reflect", "tool-reflect"},
            {"handTool", "tool.hand", "tool-hand"},
            {"zoomTool", "tool.zoom", "tool-zoom"},
        };
        constexpr float kIconSize = 18.0f;
    }

    std::string toolIcon(const std::string& command) {
        for (const ToolButton& entry : kButtons) {
            if (command == entry.command) {
                return std::string("icons/") + entry.icon + ".svg";
            }
        }
        return std::string();
    }

    Toolbox::Toolbox() {
        setName("toolbox");
        setVisible(true);
        View* loaded = Bundle::instance().loadView("toolDock");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            return;
        }
        content_->setVisible(true);
        addChild(content_);
        for (const ToolButton& entry : kButtons) {
            auto* button = dynamic_cast<ToolbarButton*>(content_->findView(entry.name));
            if (button == nullptr) {
                continue;
            }
            const std::string command = entry.command;
            slots_.push_back({command, button});
            button->setIcon(toolIcon(command));
            button->setIconSize(kIconSize);
            button->setToggleButton(true);   // for the checked look of the current tool
            connect(button->onClick, [this, command](Control&) {
                onChosen.syncCall(*this, command);
                return SyncReturn(SyncReturn::Handled);
            });
            // A click toggles a toggle button: only the current tool's stays checked.
            connect(button->onCheckedChanged, [this, command](ToolbarButton& sender) {
                const bool want = command == current_;
                if (sender.isChecked() != want) {
                    sender.setChecked(want);
                }
                return SyncReturn(SyncReturn::Handled);
            });
            connect(button->onMouseEntered, [this, command](View&, const Point&, std::uint32_t, std::uint32_t) {
                onHover.syncCall(*this, command);
                return SyncReturn(SyncReturn::Ignored);
            });
            connect(button->onMouseLeft, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
                onHover.syncCall(*this, std::string());
                return SyncReturn(SyncReturn::Ignored);
            });
        }
        content_->themeChanged();
    }

    std::vector<std::string> Toolbox::commands() const {
        std::vector<std::string> result;
        result.reserve(slots_.size());
        for (const Slot& slot : slots_) {
            result.push_back(slot.command);
        }
        return result;
    }

    ToolbarButton* Toolbox::button(const std::string& command) const {
        for (const Slot& slot : slots_) {
            if (slot.command == command) {
                return slot.button;
            }
        }
        return nullptr;
    }

    void Toolbox::setBuilt(const std::string& command, bool built) {
        if (ToolbarButton* found = button(command)) {
            found->setEnabled(built);
        }
    }

    void Toolbox::setCurrent(const std::string& command) {
        current_ = command;
        for (const Slot& slot : slots_) {
            slot.button->setChecked(slot.command == current_);
        }
    }

    float Toolbox::preferredWidth() const {
        return content_ != nullptr ? content_->bounds().width() : 0.0f;
    }

}
