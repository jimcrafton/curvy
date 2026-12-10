#include "curvy/ui/graph/graphcrumbs.h"

#include "curvy/ui/workspace/theme.h"

#include <newui/layout.h>
#include <newui/viewstyle.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace curvy {

    using namespace newui;

    GraphCrumbs::GraphCrumbs() {
        setName("graphCrumbs");
        setVisible(true);
    }

    bool GraphCrumbs::takePlaceOf(SubView& placeholder) {
        auto* host = dynamic_cast<SubView*>(placeholder.parent());
        auto* label = dynamic_cast<Label*>(placeholder.findView("graphCrumb"));
        if (host == nullptr || label == nullptr || label->parent() != &placeholder) {
            return false;
        }
        const std::vector<SubView*>& siblings = host->childViews();
        const std::size_t index = std::size_t(std::find(siblings.begin(), siblings.end(), &placeholder) - siblings.begin());

        auto layout = std::make_unique<FlexLayout>(Orientation::Horizontal);
        if (const auto* loaded = dynamic_cast<const FlexLayout*>(placeholder.layout())) {
            layout->setOrientation(loaded->orientation());
            layout->setMainAxisAlignment(loaded->mainAxisAlignment());
            layout->setCrossAxisAlignment(loaded->crossAxisAlignment());
            layout->setSpacing(loaded->spacing());
            layout->setPadding(loaded->padding());
        }
        setLayout(std::move(layout));
        setBounds(placeholder.bounds());
        setDesiredSize(placeholder.desiredSize());

        label->setParent(this);
        current_ = label;
        placeholder.free();   // its name goes with it, before this one takes it again in the window's names
        setName("graphCrumbs");
        host->addChild(this);
        host->reorderChild(this, index);
        return true;
    }

    void GraphCrumbs::fit(Label& label, const std::string& text) const {
        const auto* style = dynamic_cast<const LabelStyle*>(&label.style());
        const float height = current_->bounds().size().height;
        if (style != nullptr) {
            label.setDesiredSize(Size(std::ceil(style->resolvedFont().measureText(text).width) + 4.0f, height));
        }
    }

    void GraphCrumbs::addSegment() {
        const Theme& theme = Theme::current();
        const auto* currentStyle = dynamic_cast<const LabelStyle*>(&current_->style());
        Segment segment;
        segment.name = new Label();
        segment.separator = new Label();
        for (Label* label : {segment.name, segment.separator}) {
            label->setTextAlignment(TextAlignment::Left);
            if (auto* style = dynamic_cast<LabelStyle*>(&label->style()); style != nullptr && currentStyle != nullptr) {
                style->setFont(currentStyle->font());
                style->setWordWrap(false);
            }
        }
        segment.separator->setTextColor(BLRgba32(Theme::argb(theme.textMuted)));
        segment.separator->setText(">");
        fit(*segment.separator, ">");
        segment.name->setHotLink(true);
        segment.name->setLinkColor(BLRgba32(Theme::argb(theme.textMuted)));
        segment.name->setHoveredLinkColor(BLRgba32(Theme::argb(theme.accent)));

        const std::size_t level = segments_.size();
        connect(segment.name->onLinkClicked, [this, level](Label&) {
            onNavigate.syncCall(*this, level);
            return SyncReturn(SyncReturn::Handled);
        });
        addChild(segment.name);
        addChild(segment.separator);
        reorderChild(segment.name, level * 2);
        reorderChild(segment.separator, level * 2 + 1);
        segments_.push_back(segment);
    }

    void GraphCrumbs::show(const std::vector<std::string>& names) {
        if (current_ == nullptr) {
            return;
        }
        const std::size_t links = names.empty() ? 0 : names.size() - 1;
        while (segments_.size() < links) {
            addSegment();
        }
        for (std::size_t i = 0; i < segments_.size(); ++i) {
            const bool on = i < links;
            segments_[i].name->setVisible(on);
            segments_[i].separator->setVisible(on);
            if (on) {
                segments_[i].name->setText(names[i]);
                fit(*segments_[i].name, names[i]);
            }
        }
        used_ = links;
        const std::string last = names.empty() ? std::string() : names.back();
        current_->setText(last);
        fit(*current_, last);
        updateLayout();
    }

}
