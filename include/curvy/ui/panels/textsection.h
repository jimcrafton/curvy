#pragma once

#include "curvy/document/sketchdocument.h"
#include "curvy/document/textlayout.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/segmentedcontrol.h>
#include <newui/subview.h>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>

namespace curvy {

    // The Node panel's section for a text (docs/mockups/nodePanelText.html, Resources/nodePanelText.newui): its font, style, a slider for each
    // axis of a variable font, alignment, the font's own kerning on or off, and the pairs kerned by hand. It reads the document each time it shows; every edit is one undo step.
    // @reflect ignore=true
    class TextSection : public newui::SubView {
    public:
        static constexpr std::size_t kPairs = 6;
        static constexpr std::size_t kAxes = 5;

        // Throws std::runtime_error when Resources/nodePanelText.newui does not load.
        explicit TextSection(SketchDocument& document);

        // Shows this text; for anything else the section hides.
        void show(const NodeRef& text);
        const NodeRef& text() const { return text_; }

        // What the controls do, for them and for tests.
        void setStyle(std::size_t index);       // Regular, Bold, Italic, Bold Italic
        void setAlignment(std::size_t index);   // the Text node's `align`
        void setAutoKern(bool on);
        void removePair(std::size_t row);
        void clearKerning();
        // Sets the axis of a row while its slider moves, recording nothing; the weight turns bold off. finishAxis() makes one undo step of it all.
        void setAxisLive(std::size_t row, double value);
        // One step of a drag of the start along the curve, in percent; finishAxis ends that too.
        void setPathStartLive(double percent);
        void setPathSide(bool below);
        void setPathReversed(bool reversed);
        void finishAxis();

        std::string missingText() const { return missingRow_->isVisible() ? missing_->text() : std::string(); }
        // The rows shown now, "A|V -40" each.
        std::size_t pairCount() const { return shownPairs_; }
        std::string pairText(std::size_t row) const;
        std::size_t axisCount() const { return shownAxes_; }
        // "Weight 400".
        std::string axisText(std::size_t row) const;
        newui::Slider& axisSlider(std::size_t row) { return *axes_.at(row).slider; }
        newui::Button& fontButton() { return *font_; }
        newui::Button& replaceButton() { return *replace_; }
        newui::SegmentedControl& styles() { return *style_; }
        newui::SegmentedControl& alignments() { return *align_; }
        newui::Button& pathButton() { return *pathButton_; }
        newui::Slider& pathStart() { return *start_; }
        newui::SegmentedControl& pathSides() { return *side_; }
        newui::SegmentedControl& pathDirections() { return *reads_; }
        std::string pathName() const { return pathName_->text(); }
        newui::SegmentedControl& autoKern() { return *autoKern_; }
        newui::Button& animateButton() { return *animate_; }
        // "none", "reveal", "1 animator", "2 animators, reveal" ...
        std::string animationText() const { return animators_->text(); }

        newui::Delegate<TextSection> onEdited;
        // The font button: another font is wanted for this text.
        newui::Delegate<TextSection> onFontRequested;
        // Replace: another font is wanted for every text in this missing one.
        newui::Delegate<TextSection, const std::string&> onReplaceRequested;
        // To path, or Detach for a path text.
        newui::Delegate<TextSection> onPathToggled;
        // Add...: the menu of text animations is wanted at this place on the screen.
        newui::Delegate<TextSection, const newui::Point&> onAnimateRequested;
        // Convert to outlines.
        newui::Delegate<TextSection> onOutlinesRequested;
        newui::Delegate<TextSection, const std::string&> onRefused;

    private:
        struct Pair {
            newui::View* row = nullptr;
            newui::Label* name = nullptr;
            newui::Label* value = nullptr;
            newui::Button* remove = nullptr;
            std::size_t character = 0;
        };

        struct Axis {
            newui::View* row = nullptr;
            newui::Label* name = nullptr;
            newui::Slider* slider = nullptr;
            newui::Label* value = nullptr;
            TextAxis axis;
        };

        void edit(const std::function<void()>& change);
        void showAxes(const TextStyle& style);
        void showPath(const jitnodes::Node& node);
        // Lets the end of a drag of this slider end its undo step.
        void endWith(newui::Slider& slider);
        void fitHeight();

        SketchDocument& document_;
        NodeRef text_;
        newui::SubView* content_ = nullptr;
        newui::Button* font_ = nullptr;
        newui::Button* replace_ = nullptr;
        newui::View* missingRow_ = nullptr;
        newui::Label* missing_ = nullptr;
        newui::SegmentedControl* style_ = nullptr;
        newui::SegmentedControl* align_ = nullptr;
        newui::SegmentedControl* autoKern_ = nullptr;
        newui::Label* pathName_ = nullptr;
        newui::Button* pathButton_ = nullptr;
        newui::View* startRow_ = nullptr;
        newui::Slider* start_ = nullptr;
        newui::Label* startValue_ = nullptr;
        newui::View* sideRow_ = nullptr;
        newui::SegmentedControl* side_ = nullptr;
        newui::View* readsRow_ = nullptr;
        newui::SegmentedControl* reads_ = nullptr;
        newui::Label* pairsLabel_ = nullptr;
        newui::Button* clear_ = nullptr;
        newui::Label* animators_ = nullptr;
        newui::Button* animate_ = nullptr;
        std::array<Pair, kPairs> pairs_;
        std::size_t shownPairs_ = 0;
        std::array<Axis, kAxes> axes_;
        std::size_t shownAxes_ = 0;
        std::optional<jitnodes::GraphSnapshot> axisBefore_;   // while a slider moves
        std::string axisName_;                                // what the slider sets
        bool updating_ = false;
    };

}
