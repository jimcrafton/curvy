#include "curvy/ui/canvas/symbolbar.h"

#include <newui/bundle.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kTop = 32.0f;   // under the ruler
    }

    SymbolBar::SymbolBar() {
        setName("symbolBar");
        setVisible(false);
        View* loaded = Bundle::instance().loadView("symbolBar");
        auto* content = dynamic_cast<SubView*>(loaded);
        if (content == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/symbolBar.newui did not load");
        }
        content->setName("symbolBarContent");
        addChild(content);
        content->setBounds(Rect(0.0f, 0.0f, kWidth, kHeight));
        text_ = dynamic_cast<Label*>(content->findView("symbolBarText"));
        done_ = dynamic_cast<Button*>(content->findView("symbolBarDone"));
        if (text_ == nullptr || done_ == nullptr) {
            throw std::runtime_error("Resources/symbolBar.newui lacks symbolBarText or symbolBarDone");
        }
        connect(done_->onClick, [this](Control&) {
            onDone(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        content->themeChanged();
    }

    void SymbolBar::show(const std::string& name) {
        if (name.empty()) {
            setVisible(false);
            return;
        }
        text_->setText("Editing symbol " + name);
        if (const auto* host = dynamic_cast<const SubView*>(parent())) {
            const float room = host->bounds().width();
            setBounds(Rect((std::max)(0.0f, std::floor((room - kWidth) * 0.5f)), kTop, kWidth, kHeight));
        }
        setVisible(true);
    }

}
