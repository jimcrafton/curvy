#include "curvy/services/commandregistry.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>

namespace curvy {

    namespace {
        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }
    }

    CommandRegistry::Entry& CommandRegistry::add(std::string id, std::string title, std::string category, std::function<void()> handler) {
        if (id.empty() || !handler) {
            throw std::invalid_argument("a command needs an id and a handler");
        }
        if (index_.count(id) != 0) {
            throw std::invalid_argument("command '" + id + "' is already registered");
        }
        index_[id] = entries_.size();
        entries_.push_back(Entry{std::move(id), std::move(title), std::move(category), std::move(handler), nullptr, false});
        return entries_.back();
    }

    CommandRegistry::Entry& CommandRegistry::replace(const std::string& id, std::string title, std::string category, std::function<void()> handler) {
        const auto found = index_.find(id);
        if (found == index_.end() || !handler) {
            throw std::invalid_argument("command '" + id + "' is not registered, or has no handler");
        }
        Entry& entry = entries_[found->second];
        entry.title = std::move(title);
        entry.category = std::move(category);
        entry.handler = std::move(handler);
        entry.enabled = nullptr;
        entry.allowedWhileBusy = false;
        entry.bindings.clear();
        return entry;
    }

    bool CommandRegistry::remove(const std::string& id) {
        const auto found = index_.find(id);
        if (found == index_.end()) {
            return false;
        }
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(found->second));
        index_.clear();
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            index_[entries_[i].id] = i;
        }
        return true;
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
        return entry != nullptr && (!entry->enabled || entry->enabled());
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
        std::istringstream stream(lower(text));
        for (std::string word; stream >> word;) {
            words.push_back(word);
        }
        std::vector<const Entry*> found;
        for (const Entry& entry : entries_) {
            const std::string haystack = lower(entry.id + " " + entry.title + " " + entry.category);
            const bool all = std::all_of(words.begin(), words.end(), [&](const std::string& word) { return haystack.find(word) != std::string::npos; });
            if (all) {
                found.push_back(&entry);
            }
        }
        return found;
    }

}
