#include "curvy/ui/widgets/placeholder.h"

#include <newui/layout.h>
#include <newui/viewstyle.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace curvy {

    using namespace newui;

    bool takePlaceOf(SubView& placeholder, SubView& replacement) {
        auto* host = dynamic_cast<SubView*>(placeholder.parent());
        if (host == nullptr) {
            return false;
        }
        const std::vector<SubView*>& siblings = host->childViews();
        const std::size_t index = std::size_t(std::find(siblings.begin(), siblings.end(), &placeholder) - siblings.begin());

        if (const auto* loaded = dynamic_cast<const FlexLayout*>(placeholder.layout())) {
            auto layout = std::make_unique<FlexLayout>(loaded->orientation());
            layout->setMainAxisAlignment(loaded->mainAxisAlignment());
            layout->setCrossAxisAlignment(loaded->crossAxisAlignment());
            layout->setSpacing(loaded->spacing());
            layout->setPadding(loaded->padding());
            layout->setWrap(loaded->wrap());
            layout->setLineSpacing(loaded->lineSpacing());
            layout->setAlignContent(loaded->alignContent());
            replacement.setLayout(std::move(layout));
        }
        if (const auto* params = dynamic_cast<const FlexLayoutParams*>(placeholder.layoutParams())) {
            auto copy = std::make_unique<FlexLayoutParams>(params->weight());
            copy->setCrossAxisAlignment(params->crossAxisAlignment());
            replacement.setLayoutParams(std::move(copy));
        }
        replacement.setBounds(placeholder.bounds());
        if (placeholder.hasDesiredSizeOverride()) {
            replacement.setDesiredSize(placeholder.desiredSize());
        }
        replacement.style().setBackgroundRole(placeholder.style().backgroundRole());
        replacement.setVisible(placeholder.isVisible());

        for (SubView* child : std::vector<SubView*>(placeholder.childViews())) {
            child->setParent(&replacement);
        }
        const std::string name = placeholder.name();
        placeholder.free();
        replacement.setName(name);
        host->addChild(&replacement);
        host->reorderChild(&replacement, index);
        return true;
    }

}
