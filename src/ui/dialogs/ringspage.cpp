#include "curvy/ui/dialogs/ringspage.h"

#include "curvy/ui/widgets/placeholder.h"

#include <newui/bundle.h>
#include <newui/layout.h>
#include <newui/models.h>

#include <functional>
#include <set>

namespace curvy {

    using namespace newui;

    namespace {

        std::string plural(std::size_t count, const char* one) {
            return std::to_string(count) + " " + one + (count == 1 ? "" : "s");
        }

        const char* kindName(RingSet::Difference::Kind kind) {
            switch (kind) {
                case RingSet::Difference::Kind::Ring:
                    return "changed ";
                case RingSet::Difference::Kind::UserRing:
                    return "yours   ";
                case RingSet::Difference::Kind::Context:
                    return "context ";
            }
            return "";
        }

        // RingSet::check's problems about a command the editor does not have (an unknown command, a ring.* naming no ring).
        std::set<std::string> unknownCommands(const RingSet& rings, const CommandRegistry& commands) {
            std::set<std::string> found;
            for (const RingSet::Problem& problem : rings.check(commands)) {
                const bool unknown = problem.message.find("unknown command") != std::string::npos || problem.message.find("names no ring") != std::string::npos;
                if (!problem.warning && unknown) {
                    found.insert(problem.ring + ": " + problem.message);
                }
            }
            return found;
        }

    }

    RingsPage::RingsPage(const CommandRegistry& commands, RingSet& rings) : commands_(commands), rings_(rings) {
        setName("pageRings");
        setVisible(true);
    }

    bool RingsPage::takePlaceOf(SubView& placeholder) {
        View* loaded = Bundle::instance().loadView("settingsRings");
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
        addChild(content);
        wire();
        return true;
    }

    void RingsPage::setLabel(const char* name, const std::string& text) {
        if (auto* label = dynamic_cast<Label*>(findView(name))) {
            label->setText(text);
        }
    }

    void RingsPage::wire() {
        list_ = dynamic_cast<ListView*>(findView("ringsChanges"));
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
        click("ringsResetChange", [this] { resetSelected(); });
        click("ringsResetAll", [this] { resetAll(); });
        click("ringsImport", [this] {
            std::string path;
            choosePath.syncCallFirst(*this, false, path);
            if (!path.empty()) {
                importFrom(path);
            }
        });
        click("ringsExport", [this] {
            std::string path;
            choosePath.syncCallFirst(*this, true, path);
            if (!path.empty()) {
                exportTo(path);
            }
        });
        click("ringsOpenDesigner", [this] { onOpenDesigner(*this); });
        refresh();
    }

    void RingsPage::refresh() {
        differences_ = rings_.differences();
        if (selected_ && *selected_ >= differences_.size()) {
            selected_ = differences_.empty() ? std::nullopt : std::optional<std::size_t>(differences_.size() - 1);
        }
        std::size_t changed = 0, own = 0, contexts = 0;
        auto* rows = new StringListModel();
        for (const RingSet::Difference& difference : differences_) {
            rows->addItem(std::string(kindName(difference.kind)) + "  " + difference.summary);
            changed += difference.kind == RingSet::Difference::Kind::Ring ? 1 : 0;
            own += difference.kind == RingSet::Difference::Kind::UserRing ? 1 : 0;
            contexts += difference.kind == RingSet::Difference::Kind::Context ? 1 : 0;
        }
        if (list_ != nullptr) {
            updating_ = true;
            list_->setModel(rows);
            list_->setSelectedIndex(selected_);
            updating_ = false;
        } else {
            rows->free();
        }
        setLabel("ringsSummary", differences_.empty() ? std::string("The rings are as shipped.")
                                                      : plural(changed, "ring") + " changed, " + plural(own, "ring") + " of your own, " +
                                                            plural(contexts, "context") + " opening another ring.");
        setLabel("ringsChangeText", selected_ ? differences_[*selected_].detail : std::string("Pick a row to see what changed."));
        setLabel("ringsFileNote", fileNote_);
        if (auto* reset = dynamic_cast<Button*>(findView("ringsResetChange"))) {
            reset->setEnabled(selected_.has_value());
        }
        if (auto* reset = dynamic_cast<Button*>(findView("ringsResetAll"))) {
            reset->setEnabled(!differences_.empty());
        }
    }

    void RingsPage::select(std::size_t row) {
        selected_ = row < differences_.size() ? std::optional<std::size_t>(row) : std::nullopt;
        refresh();
    }

    void RingsPage::edited() {
        refresh();
        onChanged(*this);
    }

    void RingsPage::resetSelected() {
        if (!selected_) {
            return;
        }
        const std::string why = rings_.resetDifference(differences_[*selected_]);
        fileNote_ = why;
        edited();
    }

    void RingsPage::resetAll() {
        rings_.resetAll();
        selected_.reset();
        fileNote_.clear();
        edited();
    }

    void RingsPage::importFrom(const std::string& path) {
        const std::set<std::string> unknownBefore = unknownCommands(rings_, commands_);
        const std::string why = rings_.importOverrides(path);
        if (!why.empty()) {
            fileNote_ = why;
            refresh();
            return;
        }
        std::size_t skipped = 0;
        std::string first;
        for (const RingSet::Problem& problem : rings_.problems()) {
            if (problem.message.rfind("your ring file", 0) == 0) {
                first = first.empty() ? problem.message : first;
                ++skipped;
            }
        }
        std::size_t unknown = 0;
        for (const std::string& problem : unknownCommands(rings_, commands_)) {
            unknown += unknownBefore.count(problem) == 0 ? 1 : 0;
        }
        fileNote_ = "Imported " + plural(rings_.differences().size(), "change");
        if (skipped > 0) {
            fileNote_ += "; skipped " + std::to_string(skipped) + (skipped == 1 ? " entry" : " entries") + " (" + first + ")";
        }
        if (unknown > 0) {
            fileNote_ += "; " + std::to_string(unknown) + (unknown == 1 ? " slot names" : " slots name") + " a command this editor does not have";
        }
        selected_.reset();
        edited();
    }

    void RingsPage::exportTo(const std::string& path) {
        const std::string why = rings_.exportOverrides(path);
        fileNote_ = why.empty() ? "Exported " + plural(rings_.differences().size(), "change") + " to " + path : why;
        refresh();
    }

}
