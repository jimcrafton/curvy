#include "curvy/ui/panels/documentpanel.h"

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
        constexpr float kTabInset = 5.0f;       // beside the tab headers
        constexpr float kMostTrimmed = 18.0f;   // of a header: the rest is its text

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
        artboards_ = new ArtboardList(document_);
        documentPage->addChild(artboards_);
        connect(document_.onGraphChanged, [this](GraphDocument&) {
            showArtboards();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(document_.onActiveArtboardChanged, [this](SketchDocument&) {
            showArtboards();
            return SyncReturn(SyncReturn::Ignored);
        });

        auto* swatchTab = new TabPage();
        swatchTab->setTitle("Swatches");
        swatchPage_ = tabs_->addTab("Swatches", swatchTab);
        auto* metadataTab = new TabPage();
        metadataTab->setTitle("Metadata");
        metadataPage_ = tabs_->addTab("Metadata", metadataTab);
        metadata_ = new MetadataTab(document_);
        metadataPage_->addChild(metadata_);
        connect(metadata_->onContentHeightChanged, [this](MetadataTab&) {
            fitHeight();
            return SyncReturn::Handled;
        });
        auto* fontsTab = new TabPage();
        fontsTab->setTitle("Fonts");
        fontsPage_ = tabs_->addTab("Fonts", fontsTab);
        for (std::size_t i = 0; i < tabs_->tabCount(); ++i) {
            tabWidths_.push_back(tabs_->tabButton(i)->desiredSize().width);
        }
        fonts_ = new FontsTab(document_);
        fontsPage_->addChild(fonts_);
        connect(fonts_->onContentHeightChanged, [this](FontsTab&) {
            fitHeight();
            return SyncReturn::Handled;
        });
        tabs_->onTabChanged += [this](TabControl&, std::size_t index) {
            if (index == 3) {
                fonts_->refresh();
            }
            if (index >= 1) {
                layoutParts();   // the page gets its size as it is shown, after the panel last laid out, so it is laid out again now
            }
            if (index == 1) {
                swatchesShown.syncCall(*this);
            }
            fitHeight();
            return SyncReturn::Handled;
        };

        body().onSizeChanged += [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        };
        refresh();
    }

    void DocumentPanel::fitTabs(float width) {
        float wanted = 0.0f;
        for (const float each : tabWidths_) {
            wanted += each;
        }
        const float over = wanted - (width - 2.0f * kTabInset);
        const float trimmed = std::clamp(std::ceil(over / float((std::max)(tabWidths_.size(), std::size_t(1)))), 0.0f, kMostTrimmed);
        for (std::size_t i = 0; i < tabWidths_.size(); ++i) {
            SubView* header = tabs_->tabButton(i);
            header->setDesiredSize(Size(tabWidths_[i] - trimmed, header->desiredSize().height));
        }
    }

    void DocumentPanel::fitHeight() {
        constexpr float kDocumentRows = 190.0f;   // the name, the page, the colour mode and the units
        constexpr float kMostSwatches = 560.0f;   // beyond this the page scrolls
        float content = kDocumentRows + artboards_->preferredHeight() + kPad;
        float swatches = 0.0f;
        if (tabs_->selectedIndex() == 1 && swatchesContentHeight.syncCallFirst(*this, swatches).handled()) {
            content = (std::min)(swatches, kMostSwatches);
        }
        if (tabs_->selectedIndex() == 2 && metadata_ != nullptr && metadata_->contentHeight() > 0.0f) {
            content = (std::min)(metadata_->contentHeight(), kMostSwatches);
        }
        if (tabs_->selectedIndex() == 3 && fonts_ != nullptr) {
            content = (std::min)(fonts_->contentHeight(), kMostSwatches);
        }
        setPreferredBodyHeight(kTabStripHeight + content);
    }

    void DocumentPanel::showPage() {
        const DocumentUnits& units = document_.units();
        const double ppi = double(document_.ppi());
        page_->setText(units::number(units::fromPoints(double(document_.pageWidth()), units.length, ppi)) + " x " +
                       units::number(units::fromPoints(double(document_.pageHeight()), units.length, ppi)) + " " + units::name(units.length));
    }

    void DocumentPanel::showArtboards() {
        const float was = artboards_->preferredHeight();
        showPage();
        artboards_->refresh();
        if (artboards_->preferredHeight() != was) {
            layoutParts();
        }
    }

    void DocumentPanel::refresh() {
        name_->setText(document_.name());
        const DocumentUnits& units = document_.units();
        showPage();
        artboards_->refresh();
        refreshing_ = true;
        lengthUnit_->setSelectedIndex(std::size_t(units.length));
        angleUnit_->setSelectedIndex(std::size_t(units.angle));
        refreshing_ = false;
        mode_->setText(document_.colorMode() == ColorSpace::CMYK ? "CMYK" : document_.colorMode() == ColorSpace::Gray ? "Gray" : "RGB");
        metadata_->refresh();
        fonts_->refresh();
        layoutParts();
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
        fitTabs(own.width());
        tabs_->setBounds(Rect(0.0f, 0.0f, own.width(), own.height()));
        tabs_->updateLayout();
        const float width = (std::max)(40.0f, own.width() - 2.0f * kPad);
        if (swatchPage_ != nullptr) {
            const Rect page = swatchPage_->bounds();
            layoutSwatches.syncCall(*this, page.width(), page.height());
        }
        if (metadataPage_ != nullptr && metadata_ != nullptr) {
            const Rect page = metadataPage_->bounds();
            if (page.width() > 0.0f) {
                metadata_->layoutFor(page.width(), page.height());
            }
        }
        if (fontsPage_ != nullptr && fonts_ != nullptr) {
            const Rect page = fontsPage_->bounds();
            if (page.width() > 0.0f) {
                fonts_->layoutFor(page.width(), page.height());
            }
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
        y += kLine + 4.0f + kPad;
        artboards_->setBounds(Rect(kPad, y, width, artboards_->preferredHeight()));
        style().markDirty();
    }

}
