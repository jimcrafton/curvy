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

    // One symbol of the Symbols panel: its preview, name and number of instances. SymbolsPanel says what a press on it does.
    // @reflect ignore=true
    class SymbolRow : public newui::SubView {
    public:
        static constexpr float kHeight = 48.0f;
        static constexpr int kPreview = 40;

        explicit SymbolRow(std::size_t index);

        void show(SketchDocument& document, const NodeRef& symbol, std::size_t instances, bool selected);
        const NodeRef& symbol() const { return symbol_; }
        void paint(BLContext& ctx) override;

        newui::Label& name() { return *name_; }
        newui::Label& count() { return *count_; }
        // For tests.
        const BLImage& preview() const { return preview_; }

    private:
        NodeRef symbol_;
        newui::Label* name_ = nullptr;
        newui::Label* count_ = nullptr;
        BLImage preview_;
        jitnodes::GeometryHandle drawn_;   // what preview_ shows
        bool selected_ = false;
    };

    // The Symbols panel (DG-55, docs/mockups/symbolsPanel.html, Resources/symbolsPanel.newui): the document's symbols. A click picks a row, a
    // double-click on the name renames, one elsewhere on the row edits the symbol, and a drag onto the canvas asks for an instance there. It
    // keeps no list: every refresh reads the document.
    // @reflect ignore=true
    class SymbolsPanel : public Panel {
    public:
        // Throws std::runtime_error when the resource does not load.
        SymbolsPanel(SketchDocument& document, SelectionModel& selection);

        void refresh();
        std::size_t count() const { return shown_.size(); }
        SymbolRow& row(std::size_t index) { return *rows_.at(index); }
        // The symbol picked; kNoNode when there is none.
        const NodeRef& picked() const { return picked_; }
        void pick(const NodeRef& symbol);
        std::string note() const { return note_->isVisible() ? note_->text() : std::string(); }

        bool beginRename(const NodeRef& symbol);
        // False (said through onMessage) when refused.
        bool rename(const NodeRef& symbol, const std::string& name);
        newui::TextField& renameField() { return *renameField_; }

        newui::Delegate<SymbolsPanel, const std::string&> onMessage;
        newui::Delegate<SymbolsPanel> onMakeRequested;
        newui::Delegate<SymbolsPanel, const NodeRef&> onEditRequested;
        newui::Delegate<SymbolsPanel, const NodeRef&> onDeleteRequested;
        // A row was dropped at a screen point.
        newui::Delegate<SymbolsPanel, const NodeRef&, const newui::Point&> onDropped;
        // A rename ended, kept or not: the field gives the keyboard back.
        newui::Delegate<SymbolsPanel> onRenameEnded;

    private:
        void wire(SymbolRow& row);
        void layoutParts();
        void endRename(bool keep);

        SketchDocument& document_;
        SelectionModel& selection_;
        newui::SubView* content_ = nullptr;
        newui::SubView* box_ = nullptr;
        newui::Label* note_ = nullptr;
        newui::ScrollView* rowsBox_ = nullptr;
        newui::SubView* buttons_ = nullptr;
        newui::Button* make_ = nullptr;
        newui::Button* edit_ = nullptr;
        newui::Button* delete_ = nullptr;
        newui::TextField* renameField_ = nullptr;
        std::vector<SymbolRow*> rows_;   // as many as were ever needed; those past count() are hidden
        std::vector<NodeRef> shown_;
        NodeRef picked_;
        NodeRef renaming_;
        std::optional<newui::Point> pressed_;   // on screen, while the button is down on a row
        bool dragging_ = false;
        bool updating_ = false;
    };

}
