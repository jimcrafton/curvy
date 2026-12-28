#include "curvy/ui/panels/textsection.h"

#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"

#include <newui/bundle.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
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

        constexpr double kWholeSteps = 50.0;   // an axis with a range this wide moves in whole numbers

        std::string axisNumber(double value) {
            char text[32];
            std::snprintf(text, sizeof(text), "%.5g", std::round(value * 10.0) / 10.0);
            return text;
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
        font_ = need<Button>(*content_, "textFont");
        replace_ = need<Button>(*content_, "textReplace");
        missingRow_ = need<View>(*content_, "textMissingRow");
        missing_ = need<Label>(*content_, "textMissing");
        style_ = need<SegmentedControl>(*content_, "textStyle");
        align_ = need<SegmentedControl>(*content_, "textAlign");
        autoKern_ = need<SegmentedControl>(*content_, "textAutoKern");
        pairsLabel_ = need<Label>(*content_, "textPairs");
        clear_ = need<Button>(*content_, "textClearKerning");
        pathName_ = need<Label>(*content_, "textPathName");
        pathButton_ = need<Button>(*content_, "textPathButton");
        startRow_ = need<View>(*content_, "textStartRow");
        start_ = need<Slider>(*content_, "textStart");
        startValue_ = need<Label>(*content_, "textStartValue");
        sideRow_ = need<View>(*content_, "textSideRow");
        side_ = need<SegmentedControl>(*content_, "textSide");
        readsRow_ = need<View>(*content_, "textReadsRow");
        reads_ = need<SegmentedControl>(*content_, "textReads");
        start_->setRange(0.0f, 100.0f);
        side_->setSegments({"Above", "Below"});
        reads_->setSegments({"Along", "Backwards"});
        style_->setSegments({"Regular", "Bold", "Italic", "Bold Italic"});
        align_->setSegments({"Left", "Centre", "Right", "Justify"});
        autoKern_->setSegments({"Off", "Metrics"});
        connect(font_->onClick, [this](Control&) {
            onFontRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(replace_->onClick, [this](Control&) {
            const std::string font = document_.missingFontOf(text_);
            if (!font.empty()) {
                onReplaceRequested(*this, font);
            }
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
        connect(pathButton_->onClick, [this](Control&) {
            onPathToggled(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(side_->onSelectionChanged, [this](SegmentedControl& control) {
            if (!updating_) {
                setPathSide(control.selectedIndex() == 1);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(reads_->onSelectionChanged, [this](SegmentedControl& control) {
            if (!updating_) {
                setPathReversed(control.selectedIndex() == 1);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(start_->onValueChanged, [this](Slider& slider) {
            if (!updating_) {
                setPathStartLive(double(slider.value()));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        endWith(*start_);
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
        for (std::size_t i = 0; i < kAxes; ++i) {
            const std::string number = std::to_string(i);
            axes_[i].row = need<View>(*content_, "textAxis" + number);
            axes_[i].name = need<Label>(*content_, "textAxisName" + number);
            axes_[i].slider = need<Slider>(*content_, "textAxisSlider" + number);
            axes_[i].value = need<Label>(*content_, "textAxisValue" + number);
            connect(axes_[i].slider->onValueChanged, [this, i](Slider& slider) {
                if (!updating_) {
                    setAxisLive(i, double(slider.value()));
                }
                return SyncReturn(SyncReturn::Handled);
            });
            endWith(*axes_[i].slider);
        }
        animators_ = need<Label>(*content_, "textAnimators");
        animate_ = need<Button>(*content_, "textAnimate");
        connect(animate_->onClick, [this](Control&) {
            onAnimateRequested(*this, animate_->localToScreen(Point(0.0f, animate_->bounds().height())));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(need<Button>(*content_, "textOutlines")->onClick, [this](Control&) {
            onOutlinesRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            return SyncReturn(SyncReturn::Ignored);
        });
        show(kNoNode);
    }

    void TextSection::endWith(Slider& slider) {
        // A drag that starts on the thumb sends its mouse events to the thumb, not the slider, so both end it.
        const auto released = [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            finishAxis();
            return SyncReturn(SyncReturn::Ignored);
        };
        connect(slider.onMouseUp, released);
        if (slider.thumb() != nullptr) {
            connect(slider.thumb()->onMouseUp, released);
        }
        connect(slider.onKeyUp, [this](View&, std::uint32_t, int, int, std::uint32_t) {
            finishAxis();
            return SyncReturn(SyncReturn::Ignored);
        });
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
        if (axisBefore_ && !(text == text_)) {
            finishAxis();
        }
        text_ = text.valid() && document_.isText(text) ? text : kNoNode;
        setVisible(text_.valid());
        if (!text_.valid()) {
            return;
        }
        const jitnodes::Node& node = document_.node(document_.textNodeOf(text_));
        const TextStyle style = textStyleOf(node);
        updating_ = true;
        font_->setText(style.font);
        style_->setSelectedIndex((style.bold ? 1u : 0u) + (style.italic ? 2u : 0u));
        align_->setSelectedIndex(style.justify ? 3u : std::size_t(std::lround(style.align * 2.0)));
        autoKern_->setSelectedIndex(style.autoKern ? 1u : 0u);
        updating_ = false;
        if (!axisBefore_) {   // a slider that moves is not set by what it sets
            showAxes(style);
        }
        showPath(node);
        const std::string missing = document_.missingFontOf(text_);
        missingRow_->setVisible(!missing.empty());
        missing_->setText(missing + " is not installed");
        const std::size_t animators = document_.textAnimatorsOf(text_).size();
        const bool revealed = node.getFloat("revealBy") != kRevealAll;
        std::string animation = animators == 0 ? std::string() : std::to_string(animators) + (animators == 1 ? " animator" : " animators");
        if (revealed) {
            animation += animation.empty() ? "reveal" : ", reveal";
        }
        animators_->setText(animation.empty() ? "none" : animation);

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

    std::string TextSection::axisText(std::size_t row) const {
        return row < shownAxes_ ? axes_[row].name->text() + " " + axes_[row].value->text() : std::string();
    }

    void TextSection::showAxes(const TextStyle& style) {
        std::vector<TextAxis> offered = textfonts::axes(style);
        offered.erase(std::remove_if(offered.begin(), offered.end(), [](const TextAxis& axis) { return axis.hidden; }), offered.end());
        shownAxes_ = (std::min)(offered.size(), kAxes);
        updating_ = true;
        for (std::size_t i = 0; i < kAxes; ++i) {
            Axis& row = axes_[i];
            row.row->setVisible(i < shownAxes_);
            if (i >= shownAxes_) {
                continue;
            }
            row.axis = offered[i];
            const double value = textfonts::axisValue(style, row.axis);
            row.name->setText(row.axis.name);
            row.slider->setInteger(row.axis.highest - row.axis.lowest >= kWholeSteps);
            row.slider->setRange(float(row.axis.lowest), float(row.axis.highest));
            row.slider->setValue(float(value));
            row.value->setText(axisNumber(value));
        }
        updating_ = false;
    }

    void TextSection::showPath(const jitnodes::Node& node) {
        const bool on = isPathKind(node);
        const NodeRef curve = on ? document_.textCurveOf(text_) : kNoNode;
        pathName_->setText(curve.valid() ? document_.itemLabel(curve) : on ? "its curve is gone" : "none");
        pathButton_->setText(on ? "Detach" : "To path");
        startRow_->setVisible(on);
        sideRow_->setVisible(on);
        readsRow_->setVisible(on);
        if (!on) {
            return;
        }
        const double start = double(node.getFloat("pathOffset"));
        updating_ = true;
        side_->setSelectedIndex(node.getFloat("side") >= 0.5f ? 1u : 0u);
        reads_->setSelectedIndex(node.getFloat("reverse") >= 0.5f ? 1u : 0u);
        if (!axisBefore_) {
            start_->setValue(float(start));
        }
        updating_ = false;
        startValue_->setText(axisNumber(start) + "%");
    }

    void TextSection::setPathStartLive(double percent) {
        if (!text_.valid() || !document_.isPathText(text_)) {
            return;
        }
        if (!axisBefore_) {
            axisBefore_ = document_.snapshotGraph();
        }
        axisName_ = "Path Start";
        document_.setGraphFloatLive(document_.textNodeOf(text_), "pathOffset", float(percent));
        startValue_->setText(axisNumber(percent) + "%");
    }

    void TextSection::setPathSide(bool below) {
        edit([&] { document_.setTextFloats({text_}, {{"side", below ? 1.0f : 0.0f}}, "Set Side"); });
    }

    void TextSection::setPathReversed(bool reversed) {
        edit([&] { document_.setTextFloats({text_}, {{"reverse", reversed ? 1.0f : 0.0f}}, "Set Direction"); });
    }

    void TextSection::setAxisLive(std::size_t row, double value) {
        if (row >= shownAxes_ || !text_.valid() || !document_.isText(text_)) {
            return;
        }
        if (!axisBefore_) {
            axisBefore_ = document_.snapshotGraph();
        }
        const TextAxis& axis = axes_[row].axis;
        axisName_ = axis.name;
        const NodeRef inner = document_.textNodeOf(text_);
        const char* param = axis.tag == "wght" ? "weight" : axis.tag == "wdth" ? "fontWidth" : axis.tag == "slnt" ? "slant" : axis.tag == "opsz" ? "opticalSize" : nullptr;
        if (param != nullptr) {
            const bool written = document_.setGraphFloatLive(inner, param, float(value));
            if (written && axis.tag == "wght" && document_.node(inner).getFloat("bold") >= 0.5f) {
                document_.setGraphFloatLive(inner, "bold", 0.0f);
            }
        } else {
            AxisValues values = axisValuesFromText(document_.node(inner).getString("axes"));
            values.erase(std::remove_if(values.begin(), values.end(), [&axis](const auto& each) { return each.first == axis.tag; }), values.end());
            values.emplace_back(axis.tag, value);
            document_.setGraphStringLive(inner, "axes", axisValuesToText(values));
        }
        axes_[row].value->setText(axisNumber(textfonts::axisValue(textStyleOf(document_.node(inner)), axis)));
    }

    void TextSection::finishAxis() {
        if (!axisBefore_) {
            return;
        }
        const jitnodes::GraphSnapshot before = std::move(*axisBefore_);
        axisBefore_.reset();
        document_.commitGraphEdit(before, "Set " + axisName_);
        show(text_);
        onEdited(*this);
    }

}
