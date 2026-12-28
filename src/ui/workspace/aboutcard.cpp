#include "curvy/ui/workspace/aboutcard.h"

#include "curvy/base/utf8.h"

#include <newui/bundle.h>
#include <newui/clipboardmgr.h>

#include <algorithm>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kWidth = 300.0f;
        constexpr float kHeight = 352.0f;
        constexpr const char* kValueNames[AboutCard::kRows] = {
            "versionValue", "librariesValue", "pythonValue", "appMemoryValue", "artworkMemoryValue",
            "undoValue", "shapesValue", "cookValue", "paintValue", "threadsValue",
        };
    }

    AboutCard::AboutCard() {
        setName("aboutCard");
        setVisible(false);   // shown by show()
        values_.assign(kRows, nullptr);
        View* loaded = Bundle::instance().loadView("aboutCard");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            return;
        }
        content_->setName("aboutCardContent");   // the card itself is aboutCard, which automation finds by name
        content_->setVisible(true);
        addChild(content_);
        for (std::size_t i = 0; i < kRows; ++i) {
            values_[i] = dynamic_cast<Label*>(content_->findView(kValueNames[i]));
        }
        if (auto* close = dynamic_cast<ToolbarButton*>(content_->findView("aboutClose"))) {
            close->setIcon("icons/close.svg");
            close->setIconSize(14.0f);
            connect(close->onClick, [this](Control&) {
                this->close();
                onDismissed.syncCall(*this);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (auto* copy = dynamic_cast<Button*>(content_->findView("aboutCopy"))) {
            connect(copy->onClick, [this](Control&) {
                copyToClipboard();
                return SyncReturn(SyncReturn::Handled);
            });
        }
        content_->themeChanged();
    }

    void AboutCard::show(const SystemStats& stats, const Point& at) {
        setStats(stats);
        float x = at.x;
        float y = at.y;
        if (auto* host = dynamic_cast<SubView*>(parent())) {
            const Rect client = host->getClientBounds();
            x = std::clamp(x, 0.0f, std::max(0.0f, client.width() - kWidth));
            y = std::clamp(y, 0.0f, std::max(0.0f, client.height() - kHeight));
        }
        setBounds(Rect(x, y, kWidth, kHeight));
        if (content_ != nullptr) {
            content_->setBounds(Rect(0.0f, 0.0f, kWidth, kHeight));
        }
        setVisible(true);
        stopRefreshing();
        RunLoop& loop = RunLoop::current();
        if (loop) {   // a test has no run loop: it calls refresh() itself
            loop_ = &loop;
            timer_ = loop.postDelayed(this, kRefresh, [this]() {
                refresh();
                return false;   // again, until close() stops it
            });
        }
    }

    void AboutCard::refresh() {
        SystemStats stats = stats_;
        statsWanted.syncCallFirst(*this, stats);
        setStats(stats);
    }

    void AboutCard::setStats(const SystemStats& stats) {
        stats_ = stats;
        const std::vector<std::pair<std::string, std::string>> rows = systemStatsRows(stats);
        for (std::size_t i = 0; i < kRows && i < rows.size(); ++i) {
            if (values_[i] != nullptr) {
                values_[i]->setText(rows[i].second);
            }
        }
    }

    void AboutCard::close() {
        stopRefreshing();
        setVisible(false);
    }

    void AboutCard::stopRefreshing() {
        if (loop_ != nullptr && timer_ != RunLoop::kInvalidTimerHandle) {
            loop_->cancelDelayed(timer_);
        }
        timer_ = RunLoop::kInvalidTimerHandle;
    }

    void AboutCard::beforeDestruction() {
        stopRefreshing();
        if (loop_ != nullptr) {
            loop_->cancelPosts(this);
        }
        SubView::beforeDestruction();
    }

    bool AboutCard::contains(const Point& pt) const {
        return isVisible() && bounds().contains(pt);
    }

    std::string AboutCard::valueText(std::size_t row) const {
        return row < values_.size() && values_[row] != nullptr ? values_[row]->text() : std::string();
    }

    void AboutCard::copyToClipboard() const {
        ClipboardManager::setText(utf8ToUtf16(systemStatsText(stats_)));
    }

}
