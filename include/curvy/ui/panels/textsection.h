#pragma once

#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/segmentedcontrol.h>
#include <newui/subview.h>

#include <array>
#include <cstddef>
#include <functional>
#include <string>

namespace curvy {

    // The Node panel's section for a text (docs/mockups/nodePanelText.html, Resources/nodePanelText.newui): its font, style, alignment, the
    // font's own kerning on or off, and the pairs kerned by hand. It reads the document each time it shows; every edit is one undo step.
    // @reflect ignore=true
    class TextSection : public newui::SubView {
    public:
        static constexpr std::size_t kPairs = 6;

        // Throws std::runtime_error when Resources/nodePanelText.newui does not load.
        explicit TextSection(SketchDocument& document);

        // Shows this text; for anything else the section hides.
        void show(const NodeRef& text);
        const NodeRef& text() const { return text_; }

        // What the controls do, for them and for tests.
        void setFont(const std::string& font);
        void setStyle(std::size_t index);       // Regular, Bold, Italic, Bold Italic
        void setAlignment(std::size_t index);   // the Text node's `align`
        void setAutoKern(bool on);
        void removePair(std::size_t row);
        void clearKerning();
        // The keyboard in the font list, where the arrow keys pick a font.
        void focusFont();

        std::string missingText() const { return missingRow_->isVisible() ? missing_->text() : std::string(); }
        // The rows shown now, "A|V -40" each.
        std::size_t pairCount() const { return shownPairs_; }
        std::string pairText(std::size_t row) const;
        newui::DropDownList& fontList() { return *font_; }
        newui::SegmentedControl& styles() { return *style_; }
        newui::SegmentedControl& alignments() { return *align_; }
        newui::SegmentedControl& autoKern() { return *autoKern_; }

        newui::Delegate<TextSection> onEdited;
        newui::Delegate<TextSection, const std::string&> onRefused;

    private:
        struct Pair {
            newui::View* row = nullptr;
            newui::Label* name = nullptr;
            newui::Label* value = nullptr;
            newui::Button* remove = nullptr;
            std::size_t character = 0;
        };

        void edit(const std::function<void()>& change);
        void fitHeight();

        SketchDocument& document_;
        NodeRef text_;
        newui::SubView* content_ = nullptr;
        newui::DropDownList* font_ = nullptr;
        newui::View* missingRow_ = nullptr;
        newui::Label* missing_ = nullptr;
        newui::SegmentedControl* style_ = nullptr;
        newui::SegmentedControl* align_ = nullptr;
        newui::SegmentedControl* autoKern_ = nullptr;
        newui::Label* pairsLabel_ = nullptr;
        newui::Button* clear_ = nullptr;
        std::array<Pair, kPairs> pairs_;
        std::size_t shownPairs_ = 0;
        bool updating_ = false;
    };

}
