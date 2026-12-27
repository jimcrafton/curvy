#include "curvy/ui/panels/textsection.h"

#include "curvy/base/utf8.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"

#include <newui/bundle.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <optional>
#include <stdexcept>
#include <vector>

namespace curvy {

    using namespace newui;

    namespace {

        template <typename T>
        T* need(SubView& root, const std::string& name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error("the text section has no view named \"" + name + "\"");
            }
            return found;
        }

    }

    TextSection::TextSection(SketchDocument& document) : document_(document) {
        setName("nodePanelTextSection");
        View* loaded = Bundle::instance().loadView("nodePanelText");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/nodePanelText.newui did not load");
        }
        addChild(content_);
        font_ = need<DropDownList>(*content_, "textFont");
        missingRow_ = need<View>(*content_, "textMissingRow");
        missing_ = need<Label>(*content_, "textMissing");
        style_ = need<SegmentedControl>(*content_, "textStyle");
        align_ = need<SegmentedControl>(*content_, "textAlign");
        autoKern_ = need<SegmentedControl>(*content_, "textAutoKern");
        pairsLabel_ = need<Label>(*content_, "textPairs");
        clear_ = need<Button>(*content_, "textClearKerning");
        style_->setSegments({"Regular", "Bold", "Italic", "Bold Italic"});
        align_->setSegments({"Left", "Centre", "Right", "Justify"});
        autoKern_->setSegments({"Off", "Metrics"});
        auto* fonts = new StringListModel();
        for (const std::string& family : textfonts::families()) {
            fonts->addItem(family);
        }
        font_->setModel(fonts);

        connect(font_->onSelectionChanged, [this](DropDownList& list) {
            if (!updating_ && list.selectedIndex()) {
                setFont(textfonts::families().at(*list.selectedIndex()));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(need<Button>(*content_, "textReplace")->onClick, [this](Control&) {
            focusFont();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(style_->onSelectionChanged, [this](SegmentedControl& control) {
            if (!updating_) {
                setStyle(control.selectedIndex());
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(align_->onSelectionChanged, [this](SegmentedControl& control) {
            if (!updating_) {
                setAlignment(control.selectedIndex());
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(autoKern_->onSelectionChanged, [this](SegmentedControl& control) {
            if (!updating_) {
                setAutoKern(control.selectedIndex() == 1);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(clear_->onClick, [this](Control&) {
            clearKerning();
            return SyncReturn(SyncReturn::Handled);
        });
        for (std::size_t i = 0; i < kPairs; ++i) {
            const std::string number = std::to_string(i);
            pairs_[i].row = need<View>(*content_, "textPair" + number);
            pairs_[i].name = need<Label>(*content_, "textPairName" + number);
            pairs_[i].value = need<Label>(*content_, "textPairValue" + number);
            pairs_[i].remove = need<Button>(*content_, "textPairRemove" + number);
            connect(pairs_[i].remove->onClick, [this, i](Control&) {
                removePair(i);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        need<Button>(*content_, "textOutlines")->setEnabled(false);   // TX-16
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            return SyncReturn(SyncReturn::Ignored);
        });
        show(kNoNode);
    }

    void TextSection::fitHeight() {
        float height = 0.0f;
        for (const SubView* row : content_->childViews()) {
            if (row->isVisible()) {
                height += row->desiredSize().height;
            }
        }
        setDesiredSize(Size(content_->desiredSize().width, height));
        content_->updateLayout();
    }

    void TextSection::show(const NodeRef& text) {
        text_ = text.valid() && document_.isText(text) ? text : kNoNode;
        setVisible(text_.valid());
        if (!text_.valid()) {
            return;
        }
        const jitnodes::Node& node = document_.node(document_.textNodeOf(text_));
        const TextStyle style = textStyleOf(node);
        updating_ = true;
        const std::vector<std::string>& families = textfonts::families();
        const auto found = std::find(families.begin(), families.end(), style.font);
        font_->setSelectedIndex(found == families.end() ? std::nullopt : std::optional<std::size_t>(std::size_t(found - families.begin())));
        style_->setSelectedIndex((style.bold ? 1u : 0u) + (style.italic ? 2u : 0u));
        align_->setSelectedIndex(style.justify ? 3u : std::size_t(std::lround(style.align * 2.0)));
        autoKern_->setSelectedIndex(style.autoKern ? 1u : 0u);
        updating_ = false;
        const std::string missing = document_.missingFontOf(text_);
        missingRow_->setVisible(!missing.empty());
        missing_->setText(missing + " is not installed");

        const std::string words = node.getString("text");
        const KerningOverrides kerning = document_.textKerning(text_);
        const TextCarets carets(textLayoutOf(node));
        pairsLabel_->setText("Kerned pairs: " + std::to_string(kerning.size()));
        clear_->setEnabled(!kerning.empty());
        shownPairs_ = (std::min)(kerning.size(), kPairs);
        for (std::size_t i = 0; i < kPairs; ++i) {
            Pair& pair = pairs_[i];
            pair.row->setVisible(i < shownPairs_);
            if (i >= shownPairs_) {
                continue;
            }
            const auto& [character, amount] = kerning[i];
            pair.character = character;
            const TextCarets::Gap* gap = carets.gapOf(character);
            pair.name->setText(gap != nullptr ? kerningPair(words, *gap) : "at " + std::to_string(character));
            const std::string number = std::to_string(std::lround(std::fabs(amount)));
            pair.value->setText((amount < 0.0 ? "\xE2\x88\x92" : "+") + number);
        }
        fitHeight();
    }

    std::string TextSection::pairText(std::size_t row) const {
        return row < shownPairs_ ? pairs_[row].name->text() + " " + pairs_[row].value->text() : std::string();
    }

    void TextSection::edit(const std::function<void()>& change) {
        if (!text_.valid() || !document_.isText(text_)) {
            return;
        }
        std::string refused;
        try {
            change();
        } catch (const std::exception& problem) {
            refused = problem.what();
        }
        show(text_);
        if (refused.empty()) {
            onEdited(*this);
        } else {
            onRefused(*this, refused);
        }
    }

    void TextSection::setFont(const std::string& font) {
        edit([&] { document_.setTextFont({text_}, font); });
    }

    void TextSection::setStyle(std::size_t index) {
        edit([&] {
            document_.setTextFloats({text_}, {{"bold", index % 2 == 1 ? 1.0f : 0.0f}, {"italic", index >= 2 ? 1.0f : 0.0f}}, "Set Style");
        });
    }

    void TextSection::setAlignment(std::size_t index) {
        edit([&] { document_.setTextFloats({text_}, {{"align", float(index)}}, "Set Alignment"); });
    }

    void TextSection::setAutoKern(bool on) {
        edit([&] { document_.setTextFloats({text_}, {{"autoKern", on ? 1.0f : 0.0f}}, "Set Auto Kern"); });
    }

    void TextSection::removePair(std::size_t row) {
        if (row < shownPairs_) {
            edit([&, character = pairs_[row].character] {
                document_.setTextKerning(text_, kerningWith(document_.textKerning(text_), character, 0.0));
            });
        }
    }

    void TextSection::clearKerning() {
        edit([&] { document_.clearTextKerning({text_}); });
    }

    void TextSection::focusFont() {
        if (RootView* root = rootView(); root != nullptr && isVisible()) {
            root->setFocusedSubView(font_);
        }
    }

}
