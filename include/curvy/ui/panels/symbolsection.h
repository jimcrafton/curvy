#pragma once

#include "curvy/base/utf8.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/widgets/keydiamond.h"
#include "curvy/ui/widgets/numberscrubber.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Node panel's section for symbols (DG-55, docs/mockups/nodePanelSymbol.html, Resources/nodePanelSymbol.newui). For an instance: how it runs
    // through its symbol (DG-56: mode, offset, speed, frame, and the symbol's length), and what the symbol exposes, each with its value and Reset. For an object in a symbol: "Expose on instances" for each parameter that can be. It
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

        // The numbers of an instance's time. `Length` is the symbol's.
        enum class Time { Offset, Speed, Frame, Length };
        jitnodes::InstanceTime mode() const;
        bool timeShown(Time which) const { return time_[std::size_t(which)].holder->isVisible(); }
        std::string timeText(Time which) const { return utf16ToUtf8(time_[std::size_t(which)].field->text()); }
        KeyDiamond* timeKey(Time which) const { return time_[std::size_t(which)].key; }
        KeyDiamond& paramKey(std::size_t row) const { return *rows_.at(row).key; }
        // The numbers that are keyed show the current time's value.
        void followTime();

        // What the controls do, for them and for tests.
        void setMode(jitnodes::InstanceTime mode);
        void setTime(Time which, const std::string& text);
        void toggleTimeKey(Time which);
        void toggleKey(std::size_t row);
        void setValue(std::size_t row, const std::string& text);
        void reset(std::size_t row);
        void setExposed(std::size_t row, bool on);

        newui::Delegate<SymbolSection> onEdited;
        newui::Delegate<SymbolSection> onEditRequested;
        newui::Delegate<SymbolSection, const std::string&> onRefused;
        // The swatch of an exposed colour was clicked.
        newui::Delegate<SymbolSection, const SketchDocument::InstanceParam&> onColourRequested;

    private:
        // @reflect ignore=true
        struct Row {
            newui::SubView* holder = nullptr;
            newui::Toggle* expose = nullptr;
            KeyDiamond* key = nullptr;
            newui::SubView* swatch = nullptr;
            newui::Label* caption = nullptr;
            newui::TextField* field = nullptr;
            newui::Button* reset = nullptr;
        };
        // @reflect ignore=true
        struct TimeRow {
            newui::SubView* holder = nullptr;
            newui::Label* caption = nullptr;
            newui::TextField* field = nullptr;
            KeyDiamond* key = nullptr;   // none for the length
            std::string param;           // empty for the length
        };
        // What a row stands for: a parameter of the instance, or one of an object in the symbol.
        // @reflect ignore=true
        struct Shown {
            SketchDocument::InstanceParam own;
            SketchDocument::ExposableParam inside;
        };

        void addRow();
        void buildTime();
        void showTime();
        void fillRow(std::size_t row);
        // A drag on `caption` changes the number `target` gives, live, and is one undo step.
        void makeScrub(newui::Label& caption, const std::function<bool(NodeRef&, std::string&)>& target, double unit);
        bool numberAt(std::size_t row, NodeRef& node, std::string& param) const;
        void applyText(const NodeRef& node, const std::string& param, const std::string& text, bool length);
        std::string numberText(const NodeRef& node, const std::string& param, bool length) const;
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
        newui::SubView* timeBox_ = nullptr;
        newui::SubView* modeRow_ = nullptr;
        newui::Label* modeCaption_ = nullptr;
        newui::DropDownList* mode_ = nullptr;
        newui::Button* lastKey_ = nullptr;
        TimeRow time_[4];   // by Time
        std::optional<jitnodes::GraphSnapshot> scrubBefore_;
        std::vector<Row> rows_;   // the first shown_.size() show a parameter, the rest are hidden
        std::vector<Shown> shown_;
        bool updating_ = false;
    };

}
