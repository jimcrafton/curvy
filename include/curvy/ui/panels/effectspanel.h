#pragma once

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/panel.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/geometry.h>
#include <newui/subview.h>

#include <blend2d/blend2d.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // One image node of the Effects panel (docs/mockups/effectRow.html, Resources/effectRow.newui).
    // @reflect ignore=true
    class EffectRow : public newui::SubView {
    public:
        static constexpr float kHeight = 40.0f;

        // Throws std::runtime_error when Resources/effectRow.newui does not load.
        explicit EffectRow(std::size_t index);

        void show(SketchDocument& document, const NodeRef& effect, bool selected);
        const NodeRef& effect() const { return effect_; }
        // The accent line above the row (0) or below it (1) while a drag would drop there.
        void setDrop(std::optional<int> side);
        void paint(BLContext& ctx) override;

        newui::View& grip() { return *grip_; }
        newui::Toggle& tick() { return *tick_; }
        newui::Label& name() { return *name_; }
        newui::Label& summary() { return *summary_; }
        newui::ToolbarButton& remove() { return *remove_; }

    private:
        newui::View* grip_ = nullptr;
        newui::Toggle* tick_ = nullptr;
        newui::Label* name_ = nullptr;
        newui::Label* summary_ = nullptr;
        newui::ToolbarButton* remove_ = nullptr;
        NodeRef effect_;
        bool selected_ = false;
        std::optional<int> drop_;
    };

    // The Effects panel (docs/image-effects-plan.md EX-27, layout B of docs/mockups/effectsList.html; docs/mockups/effectsPanel.html,
    // Resources/effectsPanel.newui): the image nodes between the render node and the image display node, in the order the picture goes through
    // them. It keeps no list: every refresh reads the graph (SketchDocument::imageEffects), and every edit is one of the document's undo steps.
    // Picking a row selects the node, so the Node panel shows its parameters.
    // @reflect ignore=true
    class EffectsPanel : public Panel {
    public:
        // Throws std::runtime_error when a resource does not load.
        EffectsPanel(SketchDocument& document, SelectionModel& selection);

        void refresh();
        // The rows shown now.
        std::size_t count() const { return shown_.size(); }
        EffectRow& row(std::size_t index) { return *rows_.at(index); }
        std::string note() const { return note_->text(); }
        // Whether Camera view shows the effects; the head says when it does not.
        void setEffectsShown(bool shown);

        // What the controls do, for them and for tests; false (said through onMessage) when refused.
        bool addEffect(const std::string& type);
        bool removeEffect(std::size_t index);
        bool moveEffect(std::size_t from, std::size_t to);
        bool setEffectOn(std::size_t index, bool on);
        void pick(std::size_t index);

        newui::Delegate<EffectsPanel, const std::string&> onMessage;
        // "+ Add" was pressed; where its menu opens (screen coordinates).
        newui::Delegate<EffectsPanel, const newui::Point&> onAddRequested;

    private:
        void layoutParts();
        void wire(EffectRow& row, std::size_t index);
        bool attempt(const std::function<void()>& edit);
        // The gap between rows nearest to `y` in effectRows: 0 above the first.
        std::size_t gapAt(float y) const;
        void showDrop(std::optional<std::size_t> gap);

        SketchDocument& document_;
        SelectionModel& selection_;
        newui::SubView* content_ = nullptr;
        newui::SubView* box_ = nullptr;
        newui::Label* from_ = nullptr;
        newui::SubView* rowsBox_ = nullptr;
        newui::Label* note_ = nullptr;
        newui::Label* to_ = nullptr;
        newui::Button* add_ = nullptr;
        std::vector<EffectRow*> rows_;   // as many as were ever needed; those past count() are hidden
        std::vector<NodeRef> shown_;
        std::optional<std::size_t> dragging_;
        bool effectsShown_ = true;
        bool updating_ = false;
    };

}
