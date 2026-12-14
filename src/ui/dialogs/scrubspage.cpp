#include "curvy/ui/dialogs/scrubspage.h"

#include "curvy/ui/widgets/placeholder.h"

#include <newui/bundle.h>
#include <newui/layout.h>
#include <newui/models.h>

#include <functional>
#include <memory>

namespace curvy {

    using namespace newui;

    namespace {

        std::string plural(std::size_t count, const char* one) {
            return std::to_string(count) + " " + one + (count == 1 ? "" : "s");
        }

        std::string padded(std::string text, std::size_t width) {
            if (text.size() < width) {
                text.append(width - text.size(), ' ');
            }
            return text;
        }

    }

    ScrubsPage::ScrubsPage(ScrubSet& scrubs) : scrubs_(scrubs) {
        setName("pageScrubbing");
        setVisible(true);
    }

    bool ScrubsPage::takePlaceOf(SubView& placeholder) {
        View* loaded = Bundle::instance().loadView("settingsScrubbing");
        auto* content = dynamic_cast<SubView*>(loaded);
        if (content == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            return false;
        }
        if (!curvy::takePlaceOf(placeholder, *this)) {
            content->free();
            return false;
        }
        content->setVisible(true);
        content->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));   // fills the page, so its list shrinks in a short dialog
        addChild(content);
        wire();
        return true;
    }

    void ScrubsPage::setLabel(const char* name, const std::string& text) {
        if (auto* label = dynamic_cast<Label*>(findView(name))) {
            label->setText(text);
        }
    }

    void ScrubsPage::wire() {
        list_ = dynamic_cast<ListView*>(findView("scrubsChanges"));
        if (list_ != nullptr) {
            connect(list_->onSelectionChanged, [this](ListView& changed) {
                const std::optional<std::size_t> row = changed.selectedIndex();
                if (!updating_ && row.has_value()) {
                    select(*row);
                }
                return SyncReturn::Handled;
            });
        }
        const auto click = [this](const char* name, std::function<void()> action) {
            if (auto* button = dynamic_cast<Button*>(findView(name))) {
                connect(button->onClick, [action](Control&) {
                    action();
                    return SyncReturn::Handled;
                });
            }
        };
        click("scrubsResetChange", [this] { resetSelected(); });
        click("scrubsResetAll", [this] { resetAll(); });
        click("scrubsImport", [this] {
            std::string path;
            choosePath.syncCallFirst(*this, false, path);
            if (!path.empty()) {
                importFrom(path);
            }
        });
        click("scrubsExport", [this] {
            std::string path;
            choosePath.syncCallFirst(*this, true, path);
            if (!path.empty()) {
                exportTo(path);
            }
        });
        click("scrubsOpenDesigner", [this] { onOpenDesigner(*this); });
        refresh();
    }

    void ScrubsPage::refresh() {
        differences_ = scrubs_.differences();
        if (selected_ && *selected_ >= differences_.size()) {
            selected_ = differences_.empty() ? std::nullopt : std::optional<std::size_t>(differences_.size() - 1);
        }
        auto* rows = new StringListModel();
        for (const ScrubSet::Difference& difference : differences_) {
            rows->addItem(padded(difference.type, 16) + "  " + difference.summary);
        }
        if (list_ != nullptr) {
            updating_ = true;
            list_->setModel(rows);
            list_->setSelectedIndex(selected_);
            updating_ = false;
        } else {
            rows->free();
        }
        setLabel("scrubsSummary", differences_.empty() ? std::string("The scrub keys are as shipped.")
                                                       : plural(differences_.size(), "node type") + " changed.");
        setLabel("scrubsChangeText", selected_ ? differences_[*selected_].detail : std::string("Pick a row to see what changed."));
        setLabel("scrubsFileNote", fileNote_);
        if (auto* reset = dynamic_cast<Button*>(findView("scrubsResetChange"))) {
            reset->setEnabled(selected_.has_value());
        }
        if (auto* reset = dynamic_cast<Button*>(findView("scrubsResetAll"))) {
            reset->setEnabled(!differences_.empty());
        }
    }

    void ScrubsPage::select(std::size_t row) {
        selected_ = row < differences_.size() ? std::optional<std::size_t>(row) : std::nullopt;
        refresh();
    }

    void ScrubsPage::edited() {
        refresh();
        onChanged(*this);
    }

    void ScrubsPage::resetSelected() {
        if (!selected_) {
            return;
        }
        const std::string type = differences_[*selected_].type;
        scrubs_.resetType(type);
        fileNote_ = type + " is as shipped again";
        edited();
    }

    void ScrubsPage::resetAll() {
        scrubs_.resetAll();
        selected_.reset();
        fileNote_.clear();
        edited();
    }

    void ScrubsPage::importFrom(const std::string& path) {
        const std::string why = scrubs_.importOverrides(path);
        if (!why.empty()) {
            fileNote_ = why;
            refresh();
            return;
        }
        fileNote_ = "Imported " + plural(scrubs_.differences().size(), "change");
        const std::vector<ScrubSet::Problem>& skipped = scrubs_.overrideProblems();
        if (!skipped.empty()) {
            const ScrubSet::Problem& first = skipped.front();
            fileNote_ += "; skipped " + std::to_string(skipped.size()) + (skipped.size() == 1 ? " entry" : " entries") + " (" +
                         (first.type.empty() ? first.message : first.type + ": " + first.message) + ")";
        }
        selected_.reset();
        edited();
    }

    void ScrubsPage::exportTo(const std::string& path) {
        const std::string why = scrubs_.exportOverrides(path);
        fileNote_ = why.empty() ? "Exported " + plural(scrubs_.differences().size(), "change") + " to " + path : why;
        refresh();
    }

}
