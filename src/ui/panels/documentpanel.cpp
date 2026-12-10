#include "curvy/ui/panels/documentpanel.h"

#include "curvy/document/documentstats.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/base/units.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 10.0f;
        constexpr float kLine = 22.0f;

        Label* makeLabel(SubView& parent, bool muted) {
            auto* label = new Label();
            label->setTextAlignment(TextAlignment::Left);
            label->setTextRole(muted ? "MutedText" : "ControlText");
            parent.addChild(label);
            return label;
        }
    }

    DocumentPanel::DocumentPanel(SketchDocument& document) : Panel("document", "Document"), document_(document) {
        tabs_ = new TabControl();
        tabs_->setName("documentTabs");
        body().addChild(tabs_);

        auto* documentPage = new TabPage();
        documentPage->setTitle("Document");
        tabs_->addTab("Document", documentPage);
        const auto row = [&](const char* caption) {
            Label* title = makeLabel(*documentPage, true);
            title->setText(caption);
            rows_.push_back(title);
            Label* value = makeLabel(*documentPage, false);
            rows_.push_back(value);
            return value;
        };
        name_ = row("Name");
        page_ = row("Page");
        mode_ = row("Colour mode");
        Label* unitsTitle = makeLabel(*documentPage, true);
        unitsTitle->setText("Units");
        rows_.push_back(unitsTitle);
        const auto makeCombo = [&](const char* name, std::vector<std::string> items) {
            auto* combo = new DropDownList();
            combo->setName(name);
            auto* model = new StringListModel();
            for (const std::string& item : items) {
                model->addItem(item);
            }
            combo->setModel(model);
            documentPage->addChild(combo);
            return combo;
        };
        std::vector<std::string> lengthNames;
        for (int i = 0; i < units::kLengthCount; ++i) {
            lengthNames.push_back(units::name(LengthUnit(i)));
        }
        lengthUnit_ = makeCombo("documentLengthUnit", lengthNames);
        angleUnit_ = makeCombo("documentAngleUnit", {units::name(AngleUnit::Degrees), units::name(AngleUnit::Radians)});
        const auto commit = [this](DropDownList&) {
            if (!refreshing_ && lengthUnit_->selectedIndex() && angleUnit_->selectedIndex()) {
                document_.setUnits(DocumentUnits{LengthUnit(*lengthUnit_->selectedIndex()), AngleUnit(*angleUnit_->selectedIndex())});
                refresh();
            }
            return SyncReturn::Handled;
        };
        lengthUnit_->onSelectionChanged += commit;
        angleUnit_->onSelectionChanged += commit;

        memoryTitle_ = makeLabel(*documentPage, true);
        memoryTitle_->setText("Memory");
        for (const char* caption : {"Shapes", "Primitives", "Points", "Artwork memory", "App memory", "Cook pass"}) {
            Label* title = makeLabel(*documentPage, true);
            title->setText(caption);
            memoryCaptions_.push_back(title);
            memoryValues_.push_back(makeLabel(*documentPage, false));
        }
        graphChanged_ = document_.onGraphChanged.add([this](GraphDocument&) {
            if (!collapsed() && tabs_->selectedIndex() == 0) {
                refreshMemory();
            }
            return SyncReturn::Ignored;
        });

        auto* swatchTab = new TabPage();
        swatchTab->setTitle("Swatches");
        swatchPage_ = tabs_->addTab("Swatches", swatchTab);
        tabs_->onTabChanged += [this](TabControl&, std::size_t index) {
            if (index == 0) {
                refreshMemory();
            }
            if (index == 1) {
                layoutParts();   // the page gets its size as it is shown, after the panel last laid out, so it is laid out again now
                swatchesShown.syncCall(*this);
            }
            fitHeight();
            return SyncReturn::Handled;
        };

        onCollapsedChanged += [this](Panel&) {
            if (!collapsed() && tabs_->selectedIndex() == 0) {   // edits made while it was collapsed were not counted
                refreshMemory();
            }
            return SyncReturn::Handled;
        };

        body().onSizeChanged += [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        };
        refresh();
    }

    void DocumentPanel::fitHeight() {
        constexpr float kDocumentTab = 400.0f;   // the name, the page, the colour mode, the units and the memory figures
        constexpr float kMostSwatches = 560.0f;   // beyond this the page scrolls
        float content = kDocumentTab;
        float swatches = 0.0f;
        if (tabs_->selectedIndex() == 1 && swatchesContentHeight.syncCallFirst(*this, swatches).handled()) {
            content = (std::min)(swatches, kMostSwatches);
        }
        setPreferredBodyHeight(kTabStripHeight + content);
    }

    DocumentPanel::~DocumentPanel() {
        if (graphChanged_) {
            document_.onGraphChanged.remove(graphChanged_);
        }
    }

    void DocumentPanel::refresh() {
        name_->setText(document_.name());
        const DocumentUnits& units = document_.units();
        const double ppi = double(document_.ppi());
        page_->setText(units::number(units::fromPoints(double(document_.pageWidth()), units.length, ppi)) + " x " +
                       units::number(units::fromPoints(double(document_.pageHeight()), units.length, ppi)) + " " + units::name(units.length));
        refreshing_ = true;
        lengthUnit_->setSelectedIndex(std::size_t(units.length));
        angleUnit_->setSelectedIndex(std::size_t(units.angle));
        refreshing_ = false;
        mode_->setText(document_.colorMode() == ColorSpace::CMYK ? "CMYK" : document_.colorMode() == ColorSpace::Gray ? "Gray" : "RGB");
        refreshMemory();
        layoutParts();
    }

    void DocumentPanel::refreshMemory() {
        const DocumentStats stats = DocumentStats::of(document_);
        const auto count = [](std::size_t n) {
            std::string digits = std::to_string(n);
            for (int i = int(digits.size()) - 3; i > 0; i -= 3) {
                digits.insert(std::size_t(i), ",");
            }
            return digits;
        };
        const std::string values[kMemoryRows] = {count(stats.shapes), count(stats.primitives), count(stats.points),
                                                 DocumentStats::bytesText(stats.artworkBytes), DocumentStats::bytesText(stats.processBytes),
                                                 DocumentStats::millisText(stats.lastCookMs)};
        for (std::size_t i = 0; i < kMemoryRows; ++i) {
            memoryValues_[i]->setText(values[i]);
        }
    }

    std::string DocumentPanel::memoryText(std::size_t row) const {
        return row < memoryValues_.size() ? memoryValues_[row]->text() : std::string();
    }

    std::string DocumentPanel::nameText() const {
        return name_->text();
    }

    std::string DocumentPanel::pageText() const {
        return page_->text();
    }

    void DocumentPanel::layoutParts() {
        const Rect own = body().bounds();
        body().setContentSize(Size(own.width(), own.height()));   // the tab control fills the body: nothing to scroll
        tabs_->setBounds(Rect(0.0f, 0.0f, own.width(), own.height()));
        const float width = (std::max)(40.0f, own.width() - 2.0f * kPad);
        if (swatchPage_ != nullptr) {
            const Rect page = swatchPage_->bounds();
            layoutSwatches.syncCall(*this, page.width(), page.height());
        }
        fitHeight();
        float y = kPad;
        for (std::size_t i = 0; i < rows_.size() - 1; ++i) {
            rows_[i]->setBounds(Rect(kPad, y, width, kLine));
            y += (i % 2 == 0) ? kLine - 4.0f : kLine + 6.0f;
        }
        rows_.back()->setBounds(Rect(kPad, y, width, kLine));   // the Units caption, then its two lists side by side
        y += kLine + 2.0f;   // more than a caption has above a text value: a list has a border and would crowd the caption
        const float lengthWidth = std::floor(width * 0.58f);
        lengthUnit_->setBounds(Rect(kPad, y, lengthWidth, kLine + 4.0f));
        angleUnit_->setBounds(Rect(kPad + lengthWidth + 6.0f, y, (std::max)(20.0f, width - lengthWidth - 6.0f), kLine + 4.0f));
        y += kLine + 4.0f + 14.0f;
        memoryTitle_->setBounds(Rect(kPad, y, width, kLine));
        y += kLine;
        const float captionWidth = std::floor(width * 0.55f);
        for (std::size_t i = 0; i < memoryCaptions_.size(); ++i) {
            memoryCaptions_[i]->setBounds(Rect(kPad, y, captionWidth, kLine));
            memoryValues_[i]->setBounds(Rect(kPad + captionWidth, y, (std::max)(20.0f, width - captionWidth), kLine));
            y += kLine - 2.0f;
        }
        style().markDirty();
    }

}
