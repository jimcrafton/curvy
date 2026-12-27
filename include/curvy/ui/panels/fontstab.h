#pragma once

#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // The Fonts tab of the Document panel (docs/text-plan.md TX-14, as docs/mockups/documentCard.html sketches it): the fonts the document's texts
    // ask for, how many texts each has, and Replace for one that is not installed. It lists them again after every edit while it shows.
    // @reflect ignore=true
    class FontsTab : public newui::SubView {
    public:
        static constexpr float kRowHeight = 40.0f;

        explicit FontsTab(SketchDocument& document);

        void refresh();
        // Places the rows in a page of this size; they scroll when they are taller.
        void layoutFor(float width, float height);
        float contentHeight() const;

        std::size_t rowCount() const { return shown_; }
        std::string fontOf(std::size_t row) const { return rows_.at(row).name->text(); }
        // "4 texts", "not installed, 2 texts".
        std::string noteOf(std::size_t row) const { return rows_.at(row).note->text(); }
        // Null when the row's font is installed, or only assets use it.
        newui::Button* replaceButton(std::size_t row) const;

        // Another font is wanted for the texts in this one.
        newui::Delegate<FontsTab, const std::string&> onReplace;
        // contentHeight() changed.
        newui::Delegate<FontsTab> onContentHeightChanged;

    private:
        // @reflect ignore=true
        struct Row {
            newui::SubView* holder = nullptr;
            newui::Label* name = nullptr;
            newui::Label* note = nullptr;
            newui::Button* replace = nullptr;
        };

        void addRow();
        void layoutRows();

        SketchDocument& document_;
        newui::Label* title_ = nullptr;
        newui::ScrollView* rowsBox_ = nullptr;
        std::vector<Row> rows_;   // the first shown_ show a font, the rest are hidden
        std::size_t shown_ = 0;
    };

}
