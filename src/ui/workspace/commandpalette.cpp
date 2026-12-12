#include "curvy/ui/workspace/commandpalette.h"

#include "curvy/base/utf8.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/keyboard_constants.h>
#include <newui/models.h>

#include <algorithm>
#include <optional>

namespace curvy {

    namespace {

        // The palette does not list itself.
        constexpr const char* kPaletteCommand = "app.commandPalette";

    }

    std::string chooseCommand(newui::Frame& owner, const CommandRegistry& commands, const KeyMap& keys, const std::string& search) {
        newui::Dialog dialog;
        dialog.setName("commandPalette");
        if (!newui::Bundle::instance().loadDialog(dialog)) {
            return std::string();
        }
        CommandPaletteSession session(dialog.rootView(), commands, keys, [&dialog] { dialog.close(newui::DialogResult::Ok); });
        session.wire();
        if (!search.empty()) {
            if (auto* field = dynamic_cast<newui::TextField*>(dialog.rootView().findView("paletteSearch"))) {
                field->setText(utf8ToWide(search));
            }
            session.setSearch(search);
        }
#ifdef CURVY_GUI_AUTOMATION
        dialog.rootView().setName("paletteRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        newui::Automation::expose(dialog.rootView());   // so a GUI test can reach the palette's views while it is open
#endif
        if (dialog.showModal(&owner) != newui::DialogResult::Ok) {
            return std::string();
        }
        return session.chosen();
    }

    CommandPaletteSession::CommandPaletteSession(newui::RootView& root, const CommandRegistry& commands, const KeyMap& keys, std::function<void()> close)
        : root_(root), commands_(commands), keys_(keys), close_(std::move(close)) {}

    void CommandPaletteSession::wire() {
        using namespace newui;
        list_ = dynamic_cast<ListView*>(root_.findView("paletteList"));
        search_ = dynamic_cast<TextField*>(root_.findView("paletteSearch"));
        if (list_ != nullptr) {
            list_->onSelectionChanged += [this](ListView& changed) {
                const std::optional<std::size_t> index = changed.selectedIndex();
                if (!updating_ && index.has_value() && *index < listed_.size()) {
                    index_ = *index;
                }
                return SyncReturn::Handled;
            };
            // A click only picks the row (it may be a slip) and takes the keyboard focus from the search field, so Enter runs the command from the
            // list as well; a double-click runs it.
            list_->onMouseDblClick += [this](View&, const Point&, std::uint32_t, std::uint32_t) {
                accept();
                return SyncReturn::Handled;
            };
            list_->onKeyDown += [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
                if (vk == vkReturn) {
                    accept();
                    return SyncReturn::Handled;
                }
                return SyncReturn::Ignored;
            };
        }
        if (search_ != nullptr) {
            search_->onKeyUp += [this](View&, std::uint32_t, int, int, std::uint32_t) {
                setSearch(wideToUtf8(search_->text()));
                return SyncReturn::Ignored;
            };
            search_->onKeyDown += [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
                if (vk == vkDownArrow) {
                    move(1);
                    return SyncReturn::Handled;
                }
                if (vk == vkUpArrow) {
                    move(-1);
                    return SyncReturn::Handled;
                }
                return SyncReturn::Ignored;
            };
            search_->onReturnPressed += [this](TextField&) {
                accept();
                return SyncReturn::Handled;
            };
            root_.setFocusedSubView(search_);
        }
        rebuild();
    }

    void CommandPaletteSession::setSearch(const std::string& text) {
        if (text == searchText_) {
            return;
        }
        searchText_ = text;
        index_ = 0;
        rebuild();
    }

    const std::string& CommandPaletteSession::current() const {
        static const std::string none;
        return index_ < listed_.size() ? listed_[index_] : none;
    }

    void CommandPaletteSession::move(int delta) {
        if (listed_.empty()) {
            return;
        }
        const int next = std::clamp(int(index_) + delta, 0, int(listed_.size()) - 1);
        index_ = std::size_t(next);
        rebuild();
    }

    void CommandPaletteSession::setCurrent(const std::string& command) {
        const auto found = std::find(listed_.begin(), listed_.end(), command);
        if (found != listed_.end()) {
            index_ = std::size_t(found - listed_.begin());
            rebuild();
        }
    }

    bool CommandPaletteSession::accept() {
        const std::string command = current();
        if (command.empty()) {
            return false;
        }
        if (!commands_.enabled(command)) {
            const CommandRegistry::Entry* entry = commands_.find(command);
            setHint(entry != nullptr && entry->planned ? entry->title + " is not built yet"
                                                       : command + " cannot run right now (for example, it needs an open document)");
            return false;
        }
        chosen_ = command;
        if (close_) {
            close_();
        }
        return true;
    }

    std::string CommandPaletteSession::rowText(const std::string& command) const {
        const CommandRegistry::Entry* entry = commands_.find(command);
        std::string text = entry != nullptr ? entry->title : command;
        text += "   " + (entry != nullptr ? entry->category : std::string());
        const std::vector<KeyMap::Binding> bindings = keys_.bindingsFor(command);
        if (!bindings.empty()) {
            text += "   " + KeyMap::formatKey(bindings.front().key);
        }
        if (entry != nullptr && entry->planned) {
            text += "   (not built yet)";
        } else if (!commands_.enabled(command)) {
            text += "   (unavailable)";
        }
        return text;
    }

    void CommandPaletteSession::rebuild() {
        listed_.clear();
        for (const CommandRegistry::Entry* entry : commands_.search(searchText_)) {
            if (entry->id != kPaletteCommand) {
                listed_.push_back(entry->id);
            }
        }
        index_ = std::min(index_, listed_.empty() ? std::size_t(0) : listed_.size() - 1);
        if (list_ != nullptr) {
            updating_ = true;
            auto* rows = new newui::StringListModel();
            for (const std::string& id : listed_) {
                rows->addItem(rowText(id));
            }
            list_->setModel(rows);
            list_->setSelectedIndex(listed_.empty() ? std::optional<std::size_t>() : std::optional<std::size_t>(index_));
            updating_ = false;
        }
        const CommandRegistry::Entry* chosen = listed_.empty() ? nullptr : commands_.find(current());
        setHint(listed_.empty() ? "No command matches" : "Enter runs " + (chosen != nullptr ? chosen->title : current()) + ", Esc closes");
    }

    void CommandPaletteSession::setHint(const std::string& text) {
        if (auto* hint = dynamic_cast<newui::Label*>(root_.findView("paletteHint"))) {
            hint->setText(text);
        }
    }

}
