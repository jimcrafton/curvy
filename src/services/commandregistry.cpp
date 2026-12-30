#include "curvy/services/commandregistry.h"

#include "curvy/base/utf8.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace curvy {

    CommandRegistry::Entry& CommandRegistry::add(newui::Component& owner, std::string id, std::string title, std::string category,
                                                 std::function<void()> handler) {
        if (id.empty() || !handler) {
            throw std::invalid_argument("a command needs an id and a handler");
        }
        if (index_.count(id) != 0) {
            throw std::invalid_argument("command '" + id + "' is already registered");
        }
        watch(owner);
        index_[id] = entries_.size();
        Entry& entry = entries_.emplace_back();
        entry.id = std::move(id);
        entry.title = std::move(title);
        entry.category = std::move(category);
        entry.handler = std::move(handler);
        entry.owner = &owner;
        onChanged.syncCall(*this);
        return entry;
    }

    CommandRegistry::Entry& CommandRegistry::replace(newui::Component& owner, const std::string& id, std::string title, std::string category,
                                                     std::function<void()> handler) {
        const auto found = index_.find(id);
        if (found == index_.end() || !handler) {
            throw std::invalid_argument("command '" + id + "' is not registered, or has no handler");
        }
        watch(owner);
        Entry& entry = entries_[found->second];
        entry.owner = &owner;
        entry.title = std::move(title);
        entry.category = std::move(category);
        entry.handler = std::move(handler);
        entry.enabled = nullptr;
        entry.label = nullptr;
        entry.allowedWhileBusy = false;
        entry.bindings.clear();
        entry.planned = false;
        onChanged.syncCall(*this);
        return entry;
    }

    bool CommandRegistry::remove(const std::string& id) {
        const auto found = index_.find(id);
        if (found == index_.end()) {
            return false;
        }
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(found->second));
        reindex();
        onChanged.syncCall(*this);
        return true;
    }

    void CommandRegistry::watch(newui::Component& owner) {
        if (owners_.count(&owner) != 0) {
            return;
        }
        owners_.emplace(&owner, owner.onFreeing().add([this](newui::Component& going) {
            removeOwnedBy(&going);
            owners_.erase(&going);
            return newui::SyncReturn::Ignored;
        }));
    }

    void CommandRegistry::removeOwnedBy(const newui::Component* owner) {
        const auto before = entries_.size();
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [owner](const Entry& entry) { return entry.owner == owner; }), entries_.end());
        if (entries_.size() != before) {
            reindex();
            onChanged.syncCall(*this);
        }
    }

    void CommandRegistry::reindex() {
        index_.clear();
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            index_[entries_[i].id] = i;
        }
    }

    bool CommandRegistry::has(const std::string& id) const {
        return index_.count(id) != 0;
    }

    const CommandRegistry::Entry* CommandRegistry::find(const std::string& id) const {
        const auto found = index_.find(id);
        return found == index_.end() ? nullptr : &entries_[found->second];
    }

    bool CommandRegistry::enabled(const std::string& id) const {
        const Entry* entry = find(id);
        return entry != nullptr && (!entry->enabled || entry->enabled()) && (!entry->refusal || entry->refusal().empty());
    }

    std::string CommandRegistry::refusal(const std::string& id) const {
        const Entry* entry = find(id);
        return entry != nullptr && entry->refusal ? entry->refusal() : std::string();
    }

    bool CommandRegistry::run(const std::string& id) const {
        if (!enabled(id)) {
            return false;
        }
        find(id)->handler();
        return true;
    }

    std::vector<const CommandRegistry::Entry*> CommandRegistry::search(const std::string& text) const {
        std::vector<std::string> words;
        std::istringstream stream(asciiLower(text));
        for (std::string word; stream >> word;) {
            words.push_back(word);
        }
        std::vector<const Entry*> found;
        for (const Entry& entry : entries_) {
            const std::string haystack = asciiLower(entry.id + " " + entry.title + " " + entry.category);
            const bool all = std::all_of(words.begin(), words.end(), [&](const std::string& word) { return haystack.find(word) != std::string::npos; });
            if (all) {
                found.push_back(&entry);
            }
        }
        return found;
    }

}
