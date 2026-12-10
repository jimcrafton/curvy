#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "curvy/services/keymap.h"
#include "curvy/services/settings.h"

#include <newui/keyboard_constants.h>
#include <newui/utils.h>

#include <json5/json5.hpp>
#include <json5/json5_builder.hpp>
#include <json5/json5_input.hpp>
#include <json5/json5_output.hpp>

#include <algorithm>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace curvy {

    namespace {

        struct KeyName {
            std::uint32_t key;
            const char* name;
        };

        // Letters, digits and F1 to F12 are computed; these are the rest.
        constexpr KeyName otherNames[] = {
            {newui::vkTab, "Tab"},
            {newui::vkReturn, "Enter"},
            {newui::vkBackSpace, "Backspace"},
            {newui::vkDelete, "Delete"},
            {newui::vkInsert, "Insert"},
            {newui::vkHome, "Home"},
            {newui::vkEnd, "End"},
            {newui::vkPgUp, "PgUp"},
            {newui::vkPgDown, "PgDn"},
            {newui::vkUpArrow, "Up"},
            {newui::vkDownArrow, "Down"},
            {newui::vkLeftArrow, "Left"},
            {newui::vkRightArrow, "Right"},
            {newui::vkSpaceBar, "Space"},
            {newui::vkEscape, "Esc"},
            {newui::vkLeftApostrophe, "`"},
            {newui::vkHyphen, "-"},
            {newui::vkEqualsSign, "="},
            {newui::vkOpenBracket, "["},
            {newui::vkCloseBracket, "]"},
            {newui::vkBackSlash, "\\"},
            {newui::vkSemiColon, ";"},
            {newui::vkSingleQuote, "'"},
            {newui::vkComma, ","},
            {newui::vkPeriod, "."},
            {newui::vkForwardSlash, "/"},
        };

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        std::string keyName(std::uint32_t key) {
            if (key >= newui::vkLetterA && key <= newui::vkLetterZ) {
                return std::string(1, char('A' + (key - newui::vkLetterA)));
            }
            if (key >= newui::vkNumber0 && key <= newui::vkNumber9) {
                return std::string(1, char('0' + (key - newui::vkNumber0)));
            }
            if (key >= newui::vkF1 && key <= newui::vkF12) {
                return "F" + std::to_string(key - newui::vkF1 + 1);
            }
            for (const KeyName& other : otherNames) {
                if (other.key == key) {
                    return other.name;
                }
            }
            return std::string();
        }

        bool keyFromName(const std::string& name, std::uint32_t& key) {
            const std::string wanted = lower(name);
            if (wanted.size() == 1 && wanted[0] >= 'a' && wanted[0] <= 'z') {
                key = newui::vkLetterA + std::uint32_t(wanted[0] - 'a');
                return true;
            }
            if (wanted.size() == 1 && wanted[0] >= '0' && wanted[0] <= '9') {
                key = newui::vkNumber0 + std::uint32_t(wanted[0] - '0');
                return true;
            }
            if (wanted.size() >= 2 && wanted[0] == 'f' && std::all_of(wanted.begin() + 1, wanted.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
                const int number = wanted.size() <= 3 ? std::stoi(wanted.substr(1)) : 0;
                if (number >= 1 && number <= 12) {
                    key = newui::vkF1 + std::uint32_t(number - 1);
                    return true;
                }
                return false;
            }
            for (const KeyName& other : otherNames) {
                if (lower(other.name) == wanted) {
                    key = other.key;
                    return true;
                }
            }
            if (wanted == "escape") {
                key = newui::vkEscape;
                return true;
            }
            if (wanted == "return") {
                key = newui::vkReturn;
                return true;
            }
            return false;
        }

        bool usable(const KeyMap::Key& key) {
            return !KeyMap::isReserved(key) && !keyName(key.key).empty() && (!key.isSequence() || !keyName(key.secondKey).empty());
        }

        bool strokeReserved(std::uint32_t key) {
            return key == newui::vkEscape || key == newui::vkSpaceBar || key == newui::vkAlt || key == newui::vkShift || key == newui::vkCtrl ||
                   key == newui::vkUndefined;
        }

        // One stroke ("Ctrl+K"); false for an unknown modifier or key name or a reserved key.
        bool parseStroke(const std::string& rest, std::uint32_t& key, std::uint32_t& mask) {
            std::vector<std::string> parts;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= rest.size(); ++i) {
                if (i == rest.size() || rest[i] == '+') {
                    parts.push_back(rest.substr(start, i - start));
                    start = i + 1;
                }
            }
            std::uint32_t parsedMask = 0;
            for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
                const std::string modifier = lower(parts[i]);
                if (modifier == "ctrl" || modifier == "control") {
                    parsedMask |= newui::kmCtrl;
                } else if (modifier == "alt") {
                    parsedMask |= newui::kmAlt;
                } else if (modifier == "shift") {
                    parsedMask |= newui::kmShift;
                } else {
                    return false;
                }
            }
            std::uint32_t parsedKey = 0;
            if (!keyFromName(parts.back(), parsedKey) || strokeReserved(parsedKey)) {
                return false;
            }
            key = parsedKey;
            mask = parsedMask;
            return true;
        }

        std::string formatStroke(std::uint32_t key, std::uint32_t mask) {
            const std::string name = keyName(key);
            if (name.empty()) {
                return std::string();
            }
            std::string text;
            if ((mask & newui::kmCtrl) != 0) {
                text += "Ctrl+";
            }
            if ((mask & newui::kmAlt) != 0) {
                text += "Alt+";
            }
            if ((mask & newui::kmShift) != 0) {
                text += "Shift+";
            }
            return text + name;
        }

        // Where a key sequence's two keys are split: the first ", " whose comma is not the key name after a "+" ("Ctrl+," is the comma key).
        std::size_t sequenceSplit(const std::string& text) {
            for (std::size_t i = 1; i + 1 < text.size(); ++i) {
                if (text[i] == ',' && text[i + 1] == ' ' && text[i - 1] != '+') {
                    return i;
                }
            }
            return std::string::npos;
        }

    }

    const std::vector<std::string>& KeyMap::contexts() {
        static const std::vector<std::string> names = {"global", "canvas", "trace", "graph", "textInput", "ring"};
        return names;
    }

    bool KeyMap::clashes(const Key& a, const Key& b) {
        if (a.isSequence() == b.isSequence()) {
            return a == b;
        }
        return a.key == b.key && a.mask == b.mask;
    }

    bool KeyMap::parseKey(const std::string& text, Key& out) {
        Key result;
        const std::size_t split = sequenceSplit(text);
        if (split != std::string::npos) {
            std::size_t secondStart = split + 1;
            while (secondStart < text.size() && text[secondStart] == ' ') {
                ++secondStart;
            }
            if (!parseStroke(text.substr(0, split), result.key, result.mask) || !parseStroke(text.substr(secondStart), result.secondKey, result.secondMask)) {
                return false;
            }
            out = result;
            return true;
        }
        if (!parseStroke(text, result.key, result.mask)) {
            return false;
        }
        out = result;
        return true;
    }

    std::string KeyMap::formatKey(const Key& key) {
        const std::string first = formatStroke(key.key, key.mask);
        if (first.empty() || !key.isSequence()) {
            return first;
        }
        const std::string second = formatStroke(key.secondKey, key.secondMask);
        return second.empty() ? std::string() : first + ", " + second;
    }

    bool KeyMap::isReserved(const Key& key) {
        return strokeReserved(key.key) || (key.isSequence() && strokeReserved(key.secondKey));
    }

    bool KeyMap::allowedIn(const std::string& context, const Key& key) {
        if (context != "global" && context != "textInput") {
            return true;
        }
        const std::string name = keyName(key.key);
        const bool functionKey = name.size() >= 2 && name[0] == 'F' && std::isdigit(static_cast<unsigned char>(name[1])) != 0;
        return (key.mask & (newui::kmCtrl | newui::kmAlt)) != 0 || functionKey;
    }

    std::string KeyMap::defaultPath() {
        const std::string folder = Settings::dataFolder();
        return folder.empty() ? std::string() : folder + "/keymap.json5";
    }

    void KeyMap::setDefaults(const CommandRegistry& registry) {
        defaults_.clear();
        order_.clear();
        for (const CommandRegistry::Entry& entry : registry.all()) {
            order_.push_back(entry.id);
            for (const CommandRegistry::Binding& binding : entry.bindings) {
                defaults_[{entry.id, binding.context}].push_back(Key{binding.key, binding.mask, binding.secondKey, binding.secondMask});
            }
        }
        // An override for a command the registry does not have (yet) waits in pending_: a script registers its commands after the key file was read.
        for (auto it = overrides_.begin(); it != overrides_.end();) {
            if (std::find(order_.begin(), order_.end(), it->first.first) == order_.end()) {
                pending_[it->first] = it->second;
                it = overrides_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = pending_.begin(); it != pending_.end();) {
            if (std::find(order_.begin(), order_.end(), it->first.first) != order_.end()) {
                overrides_[it->first] = it->second;
                it = pending_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void KeyMap::addDefaults(const CommandRegistry::Entry& entry) {
        if (std::find(order_.begin(), order_.end(), entry.id) == order_.end()) {
            order_.push_back(entry.id);
        }
        for (auto it = defaults_.begin(); it != defaults_.end();) {
            it = it->first.first == entry.id ? defaults_.erase(it) : std::next(it);
        }
        for (const CommandRegistry::Binding& binding : entry.bindings) {
            defaults_[{entry.id, binding.context}].push_back(Key{binding.key, binding.mask, binding.secondKey, binding.secondMask});
        }
        for (auto it = pending_.begin(); it != pending_.end();) {
            if (it->first.first == entry.id) {
                setKeys(it->first.first, it->first.second, it->second);
                it = pending_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void KeyMap::removeDefaults(const std::string& command) {
        order_.erase(std::remove(order_.begin(), order_.end(), command), order_.end());
        for (auto it = defaults_.begin(); it != defaults_.end();) {
            it = it->first.first == command ? defaults_.erase(it) : std::next(it);
        }
        for (auto it = overrides_.begin(); it != overrides_.end();) {
            if (it->first.first == command) {
                pending_[it->first] = it->second;
                it = overrides_.erase(it);
            } else {
                ++it;
            }
        }
    }

    std::vector<KeyMap::Binding> KeyMap::bindings() const {
        std::vector<Binding> result;
        for (const std::string& command : order_) {
            for (const Binding& binding : bindingsFor(command)) {
                result.push_back(binding);
            }
        }
        return result;
    }

    std::vector<KeyMap::Binding> KeyMap::bindingsFor(const std::string& command) const {
        std::vector<Binding> result;
        for (const auto& [slot, keys] : defaults_) {
            if (slot.first == command && overrides_.count(slot) == 0) {
                for (const Key& key : keys) {
                    result.push_back({command, slot.second, key});
                }
            }
        }
        for (const auto& [slot, keys] : overrides_) {
            if (slot.first == command) {
                for (const Key& key : keys) {
                    result.push_back({command, slot.second, key});
                }
            }
        }
        return result;
    }

    std::vector<KeyMap::Key> KeyMap::keysFor(const std::string& command, const std::string& context) const {
        std::vector<Key> result;
        for (const Binding& binding : bindingsFor(command)) {
            if (binding.context == context) {
                result.push_back(binding.key);
            }
        }
        return result;
    }

    bool KeyMap::setKeys(const std::string& command, const std::string& context, const std::vector<Key>& keys) {
        if (context.empty() || std::find(order_.begin(), order_.end(), command) == order_.end()) {
            return false;
        }
        for (const Key& key : keys) {
            if (!usable(key) || !allowedIn(context, key)) {
                return false;
            }
        }
        std::vector<Key> unique;
        for (const Key& key : keys) {
            if (std::find(unique.begin(), unique.end(), key) == unique.end()) {
                unique.push_back(key);
            }
        }
        const Slot slot{command, context};
        const auto original = defaults_.find(slot);
        if (original != defaults_.end() && original->second == unique) {
            overrides_.erase(slot);
        } else if (original == defaults_.end() && unique.empty()) {
            overrides_.erase(slot);
        } else {
            overrides_[slot] = unique;
        }
        return true;
    }

    void KeyMap::reset(const std::string& command) {
        for (auto it = overrides_.begin(); it != overrides_.end();) {
            if (it->first.first == command) {
                it = overrides_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void KeyMap::resetAll() {
        overrides_.clear();
        pending_.clear();
    }

    bool KeyMap::isOverridden(const std::string& command) const {
        return std::any_of(overrides_.begin(), overrides_.end(), [&command](const auto& entry) { return entry.first.first == command; });
    }

    std::vector<KeyMap::Conflict> KeyMap::conflicts(const newui::ActionContextTree& tree) const {
        const std::vector<Binding> all = bindings();
        std::vector<Conflict> found;
        for (std::size_t i = 0; i < all.size(); ++i) {
            for (std::size_t j = i + 1; j < all.size(); ++j) {
                if (clashes(all[i].key, all[j].key) && all[i].command != all[j].command &&
                    tree.overlaps(newui::ActionContext(all[i].context), newui::ActionContext(all[j].context))) {
                    found.push_back({all[i], all[j], all[i].context != all[j].context});
                }
            }
        }
        return found;
    }

    void KeyMap::applyTo(newui::Action& action, const std::string& command) const {
        action.clearBindings();
        for (const Binding& binding : bindingsFor(command)) {
            action.addBinding({newui::ActionContext(binding.context), static_cast<newui::VirtualKeyCode>(binding.key.key), binding.key.mask,
                               static_cast<newui::VirtualKeyCode>(binding.key.secondKey), binding.key.secondMask});
        }
    }

    std::string KeyMap::toText() const {
        json5::document out;
        json5::builder b(out);
        // A list of entries, not an object keyed by command: the json5 reader only takes identifier-like keys and command ids have dots.
        b.push_object();
        b.push_array();
        for (const std::string& command : order_) {
            for (const auto& [slot, keys] : overrides_) {
                if (slot.first != command) {
                    continue;
                }
                b.push_object();
                b["command"] = b.new_string(slot.first);
                b["context"] = b.new_string(slot.second);
                b.push_array();
                for (const Key& key : keys) {
                    b += b.new_string(formatKey(key));
                }
                b["keys"] = b.pop();
                b += b.pop();
            }
        }
        for (const auto& [slot, keys] : pending_) {   // kept for the commands a script has not registered yet
            b.push_object();
            b["command"] = b.new_string(slot.first);
            b["context"] = b.new_string(slot.second);
            b.push_array();
            for (const Key& key : keys) {
                b += b.new_string(formatKey(key));
            }
            b["keys"] = b.pop();
            b += b.pop();
        }
        b["bindings"] = b.pop();
        b.pop();
        json5::writer_params params;
        std::ostringstream os;
        json5::to_stream(os, out, params);
        return os.str();
    }

    void KeyMap::fromText(const std::string& text) {
        overrides_.clear();
        pending_.clear();
        json5::document parsed;
        if (json5::from_string(text, parsed)) {
            return;
        }
        const json5::value root = parsed;
        const json5::object_view object(root);
        if (!object.is_valid()) {
            return;
        }
        const json5::array_view entries(object["bindings"]);
        if (!entries.is_valid()) {
            return;
        }
        for (std::size_t e = 0; e < entries.size(); ++e) {
            const json5::object_view entry(entries[e]);
            const json5::value command = entry["command"];
            const json5::value context = entry["context"];
            const json5::array_view keys(entry["keys"]);
            if (!entry.is_valid() || !command.is_string() || !context.is_string() || !keys.is_valid()) {
                continue;
            }
            std::vector<Key> parsedKeys;
            bool good = true;
            for (std::size_t i = 0; i < keys.size() && good; ++i) {
                const json5::value text = keys[i];
                Key key;
                good = text.is_string() && parseKey(text.get_c_str(), key);
                if (good) {
                    parsedKeys.push_back(key);
                }
            }
            if (!good) {
                continue;
            }
            if (std::find(order_.begin(), order_.end(), command.get_c_str()) != order_.end()) {
                setKeys(command.get_c_str(), context.get_c_str(), parsedKeys);
            } else if (std::strlen(context.get_c_str()) > 0) {
                pending_[{command.get_c_str(), context.get_c_str()}] = parsedKeys;
            }
        }
    }

    void KeyMap::load(const std::string& path) {
        if (path.empty()) {
            return;
        }
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (in) {
            std::ostringstream buffer;
            buffer << in.rdbuf();
            fromText(buffer.str());
        }
    }

    bool KeyMap::save(const std::string& path) const {
        if (path.empty()) {
            return false;
        }
        const std::filesystem::path file = std::filesystem::u8path(path);
        std::error_code problem;
        std::filesystem::create_directories(file.parent_path(), problem);
        const std::filesystem::path temp = file.u8string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out << toText();
            if (!out) {
                return false;
            }
        }
        std::filesystem::rename(temp, file, problem);
        return !problem;
    }

}
