#pragma once

#include "curvy/base/utf8.h"
#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace curvy {

    // The Node panel's section for symbols (DG-55, docs/mockups/nodePanelSymbol.html, Resources/nodePanelSymbol.newui). For an instance: what its
    // symbol exposes, each with its value and Reset. For an object in a symbol: "Expose on instances" for each parameter that can be. It
    // reads the document each time it shows; every edit is one undo step.
    // @reflect ignore=true
    class SymbolSection : public newui::SubView {
    public:
        static constexpr float kRowHeight = 28.0f;

        // Throws std::runtime_error when Resources/nodePanelSymbol.newui does not load.
        explicit SymbolSection(SketchDocument& document);

        // Shows the instance or object `node` is in; for anything else the section hides.
        void show(const NodeRef& node);

        std::string titleText() const { return title_->text(); }
        std::size_t count() const { return shown_.size(); }
        std::string captionOf(std::size_t row) const { return rows_.at(row).caption->text(); }
        std::string valueOf(std::size_t row) const { return utf16ToUtf8(rows_.at(row).field->text()); }
        bool canReset(std::size_t row) const { return rows_.at(row).reset->isEnabled(); }
        bool exposed(std::size_t row) const { return rows_.at(row).expose->isChecked(); }

        // What the controls do, for them and for tests.
        void setValue(std::size_t row, const std::string& text);
        void reset(std::size_t row);
        void setExposed(std::size_t row, bool on);

        newui::Delegate<SymbolSection> onEdited;
        newui::Delegate<SymbolSection> onEditRequested;
        newui::Delegate<SymbolSection, const std::string&> onRefused;

    private:
        // @reflect ignore=true
        struct Row {
            newui::SubView* holder = nullptr;
            newui::Toggle* expose = nullptr;
            newui::Label* caption = nullptr;
            newui::TextField* field = nullptr;
            newui::Button* reset = nullptr;
        };
        // What a row stands for: a parameter of the instance, or one of an object in the symbol.
        // @reflect ignore=true
        struct Shown {
            SketchDocument::InstanceParam own;
            SketchDocument::ExposableParam inside;
        };

        void addRow();
        void layoutRows();
        std::string valueText(const SketchDocument::InstanceParam& param) const;
        void attempt(const std::function<void()>& edit);

        SketchDocument& document_;
        NodeRef node_;
        bool instance_ = false;
        newui::SubView* content_ = nullptr;
        newui::View* titleRow_ = nullptr;
        newui::Label* title_ = nullptr;
        newui::Button* edit_ = nullptr;
        newui::SubView* rowsBox_ = nullptr;
        std::vector<Row> rows_;   // the first shown_.size() show a parameter, the rest are hidden
        std::vector<Shown> shown_;
        bool updating_ = false;
    };

}
