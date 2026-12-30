#include "curvy/ui/workspace/commandpalette.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/panels/outlinetree.h"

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

    std::vector<PaletteItem> paletteItems(SketchDocument& document, const SelectionModel& selection) {
        std::vector<PaletteItem> items;
        std::vector<std::string> around;
        for (const OutlineRow& row : outlineDocumentRows(document, selection)) {
            const bool object = row.kind == OutlineRow::Kind::Layer || row.kind == OutlineRow::Kind::Group;
            if (!object && row.kind != OutlineRow::Kind::Shape) {
                continue;
            }
            around.resize((std::min)(row.depth, around.size()));
            PaletteItem item;
            item.node = row.node;
            item.name = row.text;
            item.kind = row.kind == OutlineRow::Kind::Layer ? "Layer" : (row.kind == OutlineRow::Kind::Group ? "Group" : "Shape");
            for (std::size_t i = 0; i < around.size(); ++i) {
                item.where += (i == 0 ? "" : " > ") + around[i];
            }
            items.push_back(item);
            if (object) {
                around.push_back(row.text);
            }
        }
        return items;
    }

    PaletteChoice chooseFromPalette(newui::Frame& owner, const CommandRegistry& commands, const KeyMap& keys, const std::string& search,
                                    const std::vector<PaletteItem>& items) {
        newui::Dialog dialog;
        dialog.setName("commandPalette");
        if (!newui::Bundle::instance().loadDialog(dialog)) {
            return PaletteChoice();
        }
        CommandPaletteSession session(dialog.rootView(), commands, keys, [&dialog] { dialog.close(newui::DialogResult::Ok); }, &items);
        session.wire();
        if (!search.empty()) {
            if (auto* field = dynamic_cast<newui::TextField*>(dialog.rootView().findView("paletteSearch"))) {
                field->setText(utf8ToUtf16(search));
            }
            session.setSearch(search);
        }
#ifdef CURVY_GUI_AUTOMATION
        dialog.rootView().setName("paletteRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        newui::Automation::expose(dialog.rootView());   // so a GUI test can reach the palette's views while it is open
#endif
        if (dialog.showModal(&owner) != newui::DialogResult::Ok) {
            return PaletteChoice();
        }
        return session.choice();
    }

    CommandPaletteSession::CommandPaletteSession(newui::RootView& root, const CommandRegistry& commands, const KeyMap& keys, std::function<void()> close,
                                                 const std::vector<PaletteItem>* items)
        : root_(root), commands_(commands), keys_(keys), close_(std::move(close)), items_(items) {}

    void CommandPaletteSession::wire() {
        using namespace newui;
        list_ = dynamic_cast<ListView*>(root_.findView("paletteList"));
        search_ = dynamic_cast<TextField*>(root_.findView("paletteSearch"));
        if (list_ != nullptr) {
            list_->onSelectionChanged += [this](ListView& changed) {
                const std::optional<std::size_t> index = changed.selectedIndex();
                if (!updating_ && index.has_value() && *index < rowCount()) {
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
                setSearch(utf16ToUtf8(search_->text()));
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

    const PaletteItem* CommandPaletteSession::currentItem() const {
        if (index_ < listed_.size() || index_ >= rowCount() || items_ == nullptr) {
            return nullptr;
        }
        return &(*items_)[found_[index_ - listed_.size()]];
    }

    void CommandPaletteSession::move(int delta) {
        if (rowCount() == 0) {
            return;
        }
        const int next = std::clamp(int(index_) + delta, 0, int(rowCount()) - 1);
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
        if (const PaletteItem* item = currentItem()) {
            choice_ = PaletteChoice{std::string(), item->node};
            if (close_) {
                close_();
            }
            return true;
        }
        const std::string command = current();
        if (command.empty()) {
            return false;
        }
        if (!commands_.enabled(command)) {
            const CommandRegistry::Entry* entry = commands_.find(command);
            const std::string refusal = commands_.refusal(command);
            setHint(entry != nullptr && entry->planned ? entry->title + " is not built yet"
                    : !refusal.empty()                 ? refusal
                                                       : command + " cannot run right now (for example, it needs an open document)");
            return false;
        }
        choice_ = PaletteChoice{command, NodeRef()};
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

    std::string CommandPaletteSession::itemText(const PaletteItem& item) {
        std::string text = item.name + "   " + item.kind;
        if (!item.where.empty()) {
            text += "   " + item.where;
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
        found_.clear();
        if (items_ != nullptr && !searchText_.empty()) {
            const std::string needle = asciiLower(searchText_);
            for (std::size_t i = 0; i < items_->size(); ++i) {
                if (asciiLower((*items_)[i].name).find(needle) != std::string::npos) {
                    found_.push_back(i);
                }
            }
        }
        index_ = std::min(index_, rowCount() == 0 ? std::size_t(0) : rowCount() - 1);
        if (list_ != nullptr) {
            updating_ = true;
            auto* rows = new newui::StringListModel();
            for (const std::string& id : listed_) {
                rows->addItem(rowText(id));
            }
            for (const std::size_t i : found_) {
                rows->addItem(itemText((*items_)[i]));
            }
            list_->setModel(rows);
            list_->setSelectedIndex(rowCount() == 0 ? std::optional<std::size_t>() : std::optional<std::size_t>(index_));
            updating_ = false;
        }
        if (rowCount() == 0) {
            setHint(items_ != nullptr && !searchText_.empty() ? "No command, layer or shape matches" : "No command matches");
        } else if (const PaletteItem* item = currentItem()) {
            setHint("Enter selects " + item->name + ", Esc closes");
        } else {
            const CommandRegistry::Entry* chosen = commands_.find(current());
            setHint("Enter runs " + (chosen != nullptr ? chosen->title : current()) + ", Esc closes");
        }
    }

    void CommandPaletteSession::setHint(const std::string& text) {
        if (auto* hint = dynamic_cast<newui::Label*>(root_.findView("paletteHint"))) {
            hint->setText(text);
        }
    }

}
