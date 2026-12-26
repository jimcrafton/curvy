#include "curvy/ui/workspace/pathandsearch.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/graph/graphcrumbs.h"

#include <newui/bundle.h>
#include <newui/layout.h>

#include <memory>

namespace curvy {

    using namespace newui;

    PathAndSearch::PathAndSearch() {
        setName("pathAndSearch");
        setVisible(true);
        auto layout = std::make_unique<FlexLayout>(Orientation::Horizontal);
        layout->setCrossAxisAlignment(CrossAxisAlignment::Stretch);
        setLayout(std::move(layout));

        View* loaded = Bundle::instance().loadView("pathAndSearch");
        auto* content = dynamic_cast<SubView*>(loaded);
        if (content == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            return;
        }
        content->setVisible(true);
        content->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        addChild(content);

        auto* row = dynamic_cast<SubView*>(content->findView("pathCrumbs"));
        auto* crumbs = new GraphCrumbs();
        if (row == nullptr || !crumbs->takePlaceOf(*row, "pathCrumb")) {
            crumbs->free();
            return;
        }
        crumbs_ = crumbs;
        connect(crumbs_->onNavigate, [this](GraphCrumbs&, std::size_t level) {
            onNavigate(*this, level);
            return SyncReturn(SyncReturn::Handled);
        });

        key_ = dynamic_cast<Label*>(content->findView("pathSearchKey"));
        search_ = dynamic_cast<TextField*>(content->findView("pathSearch"));
        if (search_ != nullptr) {
            connect(search_->onKeyUp, [this](View&, std::uint32_t, int, int, std::uint32_t) {
                const std::string text = utf16ToUtf8(search_->text());
                if (!text.empty()) {
                    search(text);
                }
                return SyncReturn(SyncReturn::Ignored);
            });
            connect(search_->onReturnPressed, [this](TextField&) {
                search(utf16ToUtf8(search_->text()));
                return SyncReturn(SyncReturn::Handled);
            });
        }
    }

    void PathAndSearch::showPath(const std::vector<std::string>& names) {
        if (crumbs_ != nullptr) {
            crumbs_->show(names);
        }
    }

    void PathAndSearch::setKeyText(const std::string& text) {
        if (key_ != nullptr) {
            key_->setText(text);
            key_->setVisible(!text.empty());
        }
    }

    void PathAndSearch::search(const std::string& text) {
        if (search_ != nullptr) {
            search_->setText(std::u16string());
        }
        onSearch(*this, text);
    }

}
