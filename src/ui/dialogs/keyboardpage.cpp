#include "curvy/ui/dialogs/keyboardpage.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/widgets/placeholder.h"

#include <newui/keyboard_constants.h>
#include <newui/models.h>
#include <newui/rootview.h>

#include <algorithm>
#include <functional>

namespace curvy {

    namespace {

        template <typename T>
        T* findAs(newui::View& page, const char* name) {
            return dynamic_cast<T*>(page.findView(name));
        }

    }

    void KeyboardPage::setLabel(const char* name, const std::string& text) {
        if (auto* label = findAs<newui::Label>(*this, name)) {
            label->setText(text);
        }
    }

    void KeyboardPage::setButtonEnabled(const char* name, bool enabled) {
        if (auto* button = findAs<newui::Button>(*this, name)) {
            button->setEnabled(enabled);
        }
    }

    std::string KeyboardPage::contextTitle(const std::string& context) {
        if (context == "global") {
            return "Global";
        }
        if (context == "canvas") {
            return "Canvas";
        }
        if (context == "trace") {
            return "Trace";
        }
        if (context == "graph") {
            return "Graph";
        }
        if (context == "textInput") {
            return "Text input";
        }
        if (context == "ring") {
            return "Ring";
        }
        return context;
    }

    KeyboardPage::KeyboardPage(const CommandRegistry& commands, KeyMap& keys, const newui::ActionContextTree& tree)
        : commands_(commands), keys_(keys), tree_(tree) {
        setName("pageKeyboard");
        setVisible(true);
    }

    bool KeyboardPage::takePlaceOf(newui::SubView& placeholder) {
        if (!curvy::takePlaceOf(placeholder, *this)) {
            return false;
        }
        wire();
        return true;
    }

    void KeyboardPage::wire() {
        using namespace newui;
        list_ = findAs<ListView>(*this, "keyboardList");
        if (list_ == nullptr) {
            return;
        }
        connect(list_->onSelectionChanged, [this](ListView& changed) {
            const std::optional<std::size_t> index = changed.selectedIndex();
            if (!updating_ && index.has_value() && *index < listed_.size()) {
                select(listed_[*index]);
            }
            return SyncReturn::Handled;
        });

        search_ = findAs<TextField>(*this, "keyboardSearch");
        if (search_ != nullptr) {
            connect(search_->onKeyUp, [this](View&, std::uint32_t, int, int, std::uint32_t) {
                setSearch(utf16ToUtf8(search_->text()));
                return SyncReturn::Ignored;
            });
        }

        auto fillDropDown = [this](const char* name, bool withAll) {
            auto* box = findAs<DropDownList>(*this, name);
            if (box == nullptr) {
                return static_cast<DropDownList*>(nullptr);
            }
            auto* model = new StringListModel();
            if (withAll) {
                model->addItem("All contexts");
            }
            for (const std::string& context : KeyMap::contexts()) {
                model->addItem(contextTitle(context));
            }
            box->setModel(model);
            box->setSelectedIndex(0);
            return box;
        };
        filter_ = fillDropDown("keyboardContextFilter", true);
        if (filter_ != nullptr) {
            connect(filter_->onSelectionChanged, [this](DropDownList& changed) {
                const std::optional<std::size_t> index = changed.selectedIndex();
                if (!updating_ && index.has_value()) {
                    setFilterContext(*index == 0 ? std::string() : KeyMap::contexts()[*index - 1]);
                }
                return SyncReturn::Handled;
            });
        }
        contextBox_ = fillDropDown("keyboardContext", false);
        if (contextBox_ != nullptr) {
            connect(contextBox_->onSelectionChanged, [this](DropDownList& changed) {
                const std::optional<std::size_t> index = changed.selectedIndex();
                if (!updating_ && index.has_value()) {
                    setContext(KeyMap::contexts()[*index]);
                }
                return SyncReturn::Handled;
            });
        }

        capture_ = findAs<TextField>(*this, "keyboardCapture");
        if (capture_ != nullptr) {
            capture_->setWantsTabKey(true);
            capture_->inputTraits().setReadOnly(true);   // the field shows the chosen key; typed characters never edit it
            connect(capture_->onKeyDown, [this](View&, std::uint32_t mask, int, int, std::uint32_t vk) {
                capture(vk, mask);
                return SyncReturn::Handled;
            });
            connect(capture_->onKeyPress, [this](View&, std::uint32_t, int, int, std::uint32_t) { return SyncReturn::Handled; });   // no typed characters
        }

        const auto click = [this](const char* name, std::function<void()> action) {
            if (auto* button = findAs<Button>(*this, name)) {
                connect(button->onClick, [action](Control&) {
                    action();
                    return SyncReturn::Handled;
                });
            }
        };
        click("keyboardAdd", [this] { addPending(); });
        click("keyboardSecondKey", [this] { startSequence(); });
        click("keyboardRemove", [this] { unbind(); });
        click("keyboardResetCommand", [this] { resetCommand(); });
        click("keyboardResetAll", [this] { resetAll(); });

        refresh();
    }

    void KeyboardPage::refresh() {
        rebuildList();
        refreshDetail();
    }

    void KeyboardPage::select(const std::string& command) {
        if (command == selected_) {
            return;
        }
        selected_ = command;
        pending_.reset();
        note_.clear();
        refreshDetail();
    }

    void KeyboardPage::setContext(const std::string& context) {
        if (context == context_) {
            return;
        }
        context_ = context;
        pending_.reset();
        note_.clear();
        refreshDetail();
    }

    void KeyboardPage::setFilterContext(const std::string& context) {
        filterContext_ = context;
        refresh();
    }

    void KeyboardPage::setSearch(const std::string& text) {
        if (text == searchText_) {
            return;
        }
        searchText_ = text;
        refresh();
    }

    bool KeyboardPage::capture(std::uint32_t key, std::uint32_t mask) {
        const KeyMap::Key pressed{key, mask};
        if (KeyMap::formatKey(KeyMap::Key{key, 0}).empty()) {
            return false;   // a modifier on its way to a key combination, or a key with no name
        }
        if (waitingForSecondKey_ && pending_.has_value()) {
            waitingForSecondKey_ = false;
            KeyMap::Key sequence = *pending_;
            sequence.secondKey = key;
            sequence.secondMask = mask;
            if (KeyMap::isReserved(sequence)) {
                note_ = KeyMap::formatKey(pressed) + " cannot be the second key: Esc and Space belong to the rings and the pan.";
            } else {
                pending_ = sequence;
                note_.clear();
            }
            refreshDetail();
            return !KeyMap::isReserved(sequence);
        }
        waitingForSecondKey_ = false;
        if (KeyMap::isReserved(pressed)) {
            pending_.reset();
            note_ = KeyMap::formatKey(pressed) + " cannot be assigned: Esc and Space belong to the rings and the pan.";
        } else if (!KeyMap::allowedIn(context_, pressed)) {
            pending_.reset();
            note_ = KeyMap::formatKey(pressed) + " needs Ctrl or Alt in " + contextTitle(context_) + ": a bare key would fire while you type.";
        } else {
            pending_ = pressed;
            note_.clear();
        }
        refreshDetail();
        return pending_.has_value();
    }

    bool KeyboardPage::startSequence() {
        if (!pending_.has_value() || pending_->isSequence()) {
            return false;
        }
        waitingForSecondKey_ = true;
        note_ = "Press the second key of the key sequence.";
        refreshDetail();
        if (capture_ != nullptr) {
            if (newui::RootView* root = rootView()) {
                root->setFocusedSubView(capture_);
            }
        }
        return true;
    }

    bool KeyboardPage::addPending() {
        if (!pending_.has_value() || selected_.empty()) {
            return false;
        }
        waitingForSecondKey_ = false;
        std::vector<KeyMap::Key> keys = keys_.keysFor(selected_, context_);
        if (std::find(keys.begin(), keys.end(), *pending_) == keys.end()) {
            keys.push_back(*pending_);
        }
        if (!keys_.setKeys(selected_, context_, keys)) {
            return false;
        }
        pending_.reset();
        edited();
        return true;
    }

    bool KeyboardPage::unbind() {
        if (selected_.empty() || keys_.keysFor(selected_, context_).empty() || !keys_.setKeys(selected_, context_, {})) {
            return false;
        }
        edited();
        return true;
    }

    void KeyboardPage::resetCommand() {
        if (selected_.empty()) {
            return;
        }
        keys_.reset(selected_);
        pending_.reset();
        edited();
    }

    void KeyboardPage::resetAll() {
        keys_.resetAll();
        pending_.reset();
        edited();
    }

    std::string KeyboardPage::rowText(const std::string& command) const {
        const CommandRegistry::Entry* entry = commands_.find(command);
        std::string text = entry != nullptr ? entry->title : command;
        std::string keys;
        for (const KeyMap::Binding& binding : keys_.bindingsFor(command)) {
            if (!keys.empty()) {
                keys += ", ";
            }
            keys += KeyMap::formatKey(binding.key);
            if (binding.context != "global") {
                keys += " (" + contextTitle(binding.context) + ")";
            }
        }
        return text + "   [" + (keys.empty() ? "unbound" : keys) + "]";
    }

    std::string KeyboardPage::conflictText() const {
        if (!pending_.has_value() || selected_.empty()) {
            return std::string();
        }
        const newui::ActionContext mine(context_);
        for (const KeyMap::Binding& binding : keys_.bindings()) {
            if (binding.command == selected_ || !KeyMap::clashes(binding.key, *pending_) || !tree_.overlaps(newui::ActionContext(binding.context), mine)) {
                continue;
            }
            const CommandRegistry::Entry* other = commands_.find(binding.command);
            const std::string name = other != nullptr ? other->title : binding.command;
            const std::string key = KeyMap::formatKey(*pending_);
            if (binding.context == context_) {
                return key + " is already used by " + name + " in " + contextTitle(context_) + ".";
            }
            return key + " is also used by " + name + " in " + contextTitle(binding.context) + "; the more specific context wins.";
        }
        return std::string();
    }

    void KeyboardPage::rebuildList() {
        listed_.clear();
        for (const CommandRegistry::Entry* entry : commands_.search(searchText_)) {
            if (filterContext_.empty() || !keys_.keysFor(entry->id, filterContext_).empty()) {
                listed_.push_back(entry->id);
            }
        }
        if (selected_.empty() || std::find(listed_.begin(), listed_.end(), selected_) == listed_.end()) {
            selected_ = listed_.empty() ? std::string() : listed_.front();
            pending_.reset();
        }
        if (list_ == nullptr) {
            return;
        }
        updating_ = true;
        auto* rows = new newui::StringListModel();
        std::optional<std::size_t> index;
        for (std::size_t i = 0; i < listed_.size(); ++i) {
            rows->addItem(rowText(listed_[i]));
            if (listed_[i] == selected_) {
                index = i;
            }
        }
        list_->setModel(rows);
        list_->setSelectedIndex(index);
        updating_ = false;
    }

    void KeyboardPage::refreshDetail() {
        if (!pending_.has_value()) {
            waitingForSecondKey_ = false;
        }
        const CommandRegistry::Entry* entry = selected_.empty() ? nullptr : commands_.find(selected_);
        setLabel("keyboardCommandTitle", entry != nullptr ? entry->title : "No command selected");
        setLabel("keyboardCommandInfo", entry != nullptr ? entry->id + " - " + entry->category : "");
        std::string keys;
        const std::vector<KeyMap::Key> current = entry != nullptr ? keys_.keysFor(selected_, context_) : std::vector<KeyMap::Key>();
        for (const KeyMap::Key& key : current) {
            keys += (keys.empty() ? "" : ", ") + KeyMap::formatKey(key);
        }
        setLabel("keyboardKeys", keys.empty() ? "none" : keys);
        setLabel("keyboardConflict", conflictText());
        setLabel("keyboardNote", note_.empty() ? "Esc, Space and bare modifier keys cannot be assigned." : note_);
        if (capture_ != nullptr) {
            updating_ = true;
            capture_->inputTraits().setReadOnly(false);   // read-only also stops setText
            capture_->setText(pending_.has_value() ? utf8ToUtf16(KeyMap::formatKey(*pending_) + (waitingForSecondKey_ ? ", ..." : "")) : std::u16string());
            capture_->inputTraits().setReadOnly(true);
            updating_ = false;
        }
        if (contextBox_ != nullptr) {
            const auto found = std::find(KeyMap::contexts().begin(), KeyMap::contexts().end(), context_);
            updating_ = true;
            contextBox_->setSelectedIndex(std::size_t(found - KeyMap::contexts().begin()));
            updating_ = false;
        }
        setButtonEnabled("keyboardAdd", entry != nullptr && pending_.has_value() && !waitingForSecondKey_);
        setButtonEnabled("keyboardSecondKey", pending_.has_value() && !pending_->isSequence() && !waitingForSecondKey_);
        setButtonEnabled("keyboardRemove", !current.empty());
        setButtonEnabled("keyboardResetCommand", entry != nullptr && keys_.isOverridden(selected_));
    }

    void KeyboardPage::edited() {
        refresh();
        onChanged.syncCall(*this);
    }

}
