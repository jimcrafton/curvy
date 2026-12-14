#include "curvy/ui/workspace/topbarmiddle.h"

#include "curvy/ui/widgets/placeholder.h"
#include "curvy/ui/workspace/pathandsearch.h"
#include "curvy/ui/workspace/recentdocumentsview.h"

#include <newui/layout.h>

#include <memory>

namespace curvy {

    using namespace newui;

    TopBarMiddle::TopBarMiddle() {
        setName("topBarMiddle");
        setVisible(true);
        pathAndSearch_ = new PathAndSearch();
        pathAndSearch_->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        addChild(pathAndSearch_);
        recent_ = new RecentDocumentsView();
        recent_->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        addChild(recent_);
        setMode(mode_);
    }

    bool TopBarMiddle::takePlaceOf(SubView& placeholder) {
        if (!curvy::takePlaceOf(placeholder, *this)) {
            return false;
        }
        auto layout = std::make_unique<FlexLayout>(Orientation::Horizontal);
        layout->setCrossAxisAlignment(CrossAxisAlignment::Stretch);
        setLayout(std::move(layout));
        return true;
    }

    void TopBarMiddle::setMode(Settings::MiddleMode mode) {
        mode_ = mode;
        pathAndSearch_->setVisible(mode == Settings::MiddleMode::PathAndSearch);
        recent_->setVisible(mode == Settings::MiddleMode::RecentDocuments);
        updateLayout();
    }

}
