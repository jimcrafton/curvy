#include "curvy/services/ringset.h"

#include <jitnodes/core/tidyJson.h>
#include <json5/json5.hpp>
#include <json5/json5_builder.hpp>
#include <json5/json5_input.hpp>
#include <json5/json5_output.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace curvy {

    namespace {

        std::string text(const json5::value& value) {
            return value.is_string() ? std::string(value.get_c_str()) : std::string();
        }

        bool validKey(const std::string& key) {
            return key.size() == 1 && ((key[0] >= 'A' && key[0] <= 'Z') || (key[0] >= '0' && key[0] <= '9'));
        }

        bool isRingCommand(const std::string& command) {
            return command.rfind("ring.", 0) == 0;
        }

        bool sameSlot(const RadialSlot& a, const RadialSlot& b) {
            if (a.isGap() && b.isGap()) {
                return true;
            }
            return a.label == b.label && a.key == b.key && a.command == b.command && a.optionsCommand == b.optionsCommand;
        }

        RadialSlot readSlot(const json5::object_view& fields) {
            RadialSlot slot;
            slot.label = text(fields["label"]);
            slot.key = text(fields["key"]);
            slot.command = text(fields["command"]);
            slot.optionsCommand = text(fields["options"]);
            if (slot.command.empty()) {
                return RadialSlot();
            }
            return slot;
        }

        std::optional<std::string> optionalText(const json5::object_view& object, const char* name) {
            if (object.find(name) == object.end() || !object[name].is_string()) {
                return std::nullopt;
            }
            return std::string(object[name].get_c_str());
        }

        bool knownContext(const std::string& name) {
            return std::find(RingSet::contexts().begin(), RingSet::contexts().end(), name) != RingSet::contexts().end();
        }

        // One whole ring, as the shipped file and the user's own rings hold it. False when the entry has no ring.* id.
        bool readRing(const json5::value& value, std::size_t r, RadialRing& ring, std::vector<RingSet::Problem>& problems) {
            const json5::object_view entry(value);
            const std::string id = text(entry["id"]);
            if (!entry.is_valid() || !isRingCommand(id) || id.size() <= 5) {
                problems.push_back({"", "ring " + std::to_string(r + 1) + " has no ring.* id"});
                return false;
            }
            ring = RadialRing();
            ring.id = id;
            ring.title = text(entry["title"]);
            ring.caption = text(entry["caption"]);
            ring.hubCommand = text(entry["hub"]);
            ring.openAtParent = text(entry["openAt"]) == "parent";
            ring.dynamic = text(entry["dynamic"]);
            if (!ring.dynamic.empty() && ring.dynamic != "assets") {
                problems.push_back({id, "dynamic \"" + ring.dynamic + "\" is not one the editor fills; the ring shows only its own slots"});
                ring.dynamic.clear();
            }
            if (entry.find("bottomSlot") != entry.end() && entry["bottomSlot"].is_number()) {
                ring.bottomSlot = entry["bottomSlot"].get<int>(-1);
            }
            const json5::array_view slots(entry["slots"]);
            std::set<std::string> keys;
            for (std::size_t s = 0; s < slots.size(); ++s) {
                if (int(ring.slots.size()) == RingSet::maxSlots) {
                    problems.push_back({id, "has more than " + std::to_string(RingSet::maxSlots) + " slots; the rest are left out"});
                    break;
                }
                RadialSlot slot;
                const json5::object_view fields(slots[s]);
                if (fields.is_valid()) {
                    slot = readSlot(fields);
                    if (slot.isGap()) {
                        problems.push_back({id, "slot " + std::to_string(s + 1) + " has no command; it is left empty"});
                    }
                } else if (!slots[s].is_null() && !slots[s].is_number()) {   // the json5 reader reads null as the number 0
                    problems.push_back({id, "slot " + std::to_string(s + 1) + " is neither a slot nor null; it is left empty"});
                }
                if (!slot.key.empty() && !validKey(slot.key)) {
                    problems.push_back({id, "slot " + slot.label + ": key \"" + slot.key + "\" is not one capital letter or digit"});
                    slot.key.clear();
                } else if (!slot.key.empty() && !keys.insert(slot.key).second) {
                    problems.push_back({id, "slot " + slot.label + ": key " + slot.key + " is already used in this ring"});
                    slot.key.clear();
                }
                ring.slots.push_back(slot);
            }
            if (ring.bottomSlot >= int(ring.slots.size())) {
                problems.push_back({id, "bottomSlot is past the last slot"});
                ring.bottomSlot = -1;
            }
            return true;
        }

        // A whole ring for the user's file: what readRing reads back. A gap is written as null.
        void writeRing(json5::builder& b, const RadialRing& ring) {
            b.push_object();
            b["id"] = b.new_string(ring.id);
            b["title"] = b.new_string(ring.title);
            b["caption"] = b.new_string(ring.caption);
            b["hub"] = b.new_string(ring.hubCommand);
            if (ring.openAtParent) {
                b["openAt"] = b.new_string("parent");
            }
            if (!ring.dynamic.empty()) {
                b["dynamic"] = b.new_string(ring.dynamic);
            }
            if (ring.bottomSlot >= 0) {
                b["bottomSlot"] = json5::value(ring.bottomSlot);
            }
            b.push_array();
            for (const RadialSlot& slot : ring.slots) {
                if (slot.isGap()) {
                    b += json5::value(nullptr);
                    continue;
                }
                b.push_object();
                b["label"] = b.new_string(slot.label);
                if (!slot.key.empty()) {
                    b["key"] = b.new_string(slot.key);
                }
                b["command"] = b.new_string(slot.command);
                if (!slot.optionsCommand.empty()) {
                    b["options"] = b.new_string(slot.optionsCommand);
                }
                b += b.pop();
            }
            b["slots"] = b.pop();
            b += b.pop();
        }

    }

    const std::vector<std::string>& RingSet::contexts() {
        static const std::vector<std::string> names = {"timeline", "node", "graphEmpty", "noDocument", "tracing", "overPoint", "overText", "overShape", "artboard", "page", "workspace"};
        return names;
    }

    void RingSet::fromText(const std::string& source) {
        defaults_.clear();
        defaultContexts_.clear();
        defaultProblems_.clear();
        std::vector<Problem>& problems = defaultProblems_;
        json5::document parsed;
        if (json5::from_string(source, parsed)) {
            problems.push_back({"", "the ring file is not valid json5"});
            rebuild();
            return;
        }
        const json5::value root = parsed;
        const json5::object_view object(root);
        if (!object.is_valid()) {
            problems.push_back({"", "the ring file holds no object"});
            rebuild();
            return;
        }
        const json5::array_view rings(object["rings"]);
        for (std::size_t r = 0; r < rings.size(); ++r) {
            RadialRing ring;
            if (!readRing(rings[r], r, ring, problems)) {
                continue;
            }
            if (findDefault(ring.id) != nullptr) {
                problems.push_back({ring.id, "is defined twice; the first is kept"});
                continue;
            }
            defaults_.push_back(ring);
        }
        const json5::object_view contexts(object["contexts"]);
        for (const auto& [name, value] : contexts) {
            const std::string ring = text(value);
            if (!knownContext(name)) {
                problems.push_back({"", std::string("context ") + name + " is not one openRing knows"});
            } else if (findDefault(ring) == nullptr) {
                problems.push_back({"", std::string("context ") + name + " names no ring (\"" + ring + "\")"});
            } else {
                defaultContexts_[name] = ring;
            }
        }
        rebuild();
    }

    bool RingSet::load(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (!in) {
            defaults_.clear();
            defaultContexts_.clear();
            defaultProblems_ = {{"", "cannot read " + path}};
            rebuild();
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        fromText(buffer.str());
        return true;
    }

    void RingSet::rebuild() {
        rings_.clear();
        problems_ = defaultProblems_;
        problems_.insert(problems_.end(), overrideProblems_.begin(), overrideProblems_.end());
        for (const RadialRing& original : defaults_) {
            RadialRing ring = original;
            const auto changed = overrides_.find(ring.id);
            if (changed != overrides_.end()) {
                const Override& override = changed->second;
                ring.title = override.title.value_or(ring.title);
                ring.caption = override.caption.value_or(ring.caption);
                ring.hubCommand = override.hub.value_or(ring.hubCommand);
                for (const auto& [index, slot] : override.slots) {
                    if (index >= int(ring.slots.size())) {
                        ring.slots.resize(std::size_t(index) + 1);
                    }
                    ring.slots[std::size_t(index)] = slot;
                }
                while (ring.slots.size() > original.slots.size() && ring.slots.back().isGap()) {
                    ring.slots.pop_back();
                }
                // A key the user gave a slot wins over a default slot that took the same key in a newer version.
                std::set<std::string> userKeys;
                for (const auto& [index, slot] : override.slots) {
                    if (!slot.key.empty()) {
                        userKeys.insert(slot.key);
                    }
                }
                for (std::size_t i = 0; i < ring.slots.size(); ++i) {
                    RadialSlot& slot = ring.slots[i];
                    if (override.slots.count(int(i)) == 0 && !slot.key.empty() && userKeys.count(slot.key) != 0) {
                        problems_.push_back({ring.id, "slot " + slot.label + ": key " + slot.key + " is taken by a slot you changed; it has no key now", true});
                        slot.key.clear();
                    }
                }
            }
            rings_.push_back(ring);
        }
        for (const RadialRing& ring : userRings_) {
            if (findDefault(ring.id) != nullptr) {
                problems_.push_back({ring.id, "your own ring has the id of a shipped one; the shipped one is used", true});
                continue;
            }
            rings_.push_back(ring);
        }
        contexts_ = defaultContexts_;
        for (const auto& [context, ring] : contextOverrides_) {
            if (find(ring) != nullptr) {
                contexts_[context] = ring;
            }
        }
    }

    const RadialRing* RingSet::find(const std::string& id) const {
        const auto found = std::find_if(rings_.begin(), rings_.end(), [&id](const RadialRing& ring) { return ring.id == id; });
        return found == rings_.end() ? nullptr : &*found;
    }

    const RadialRing* RingSet::findDefault(const std::string& id) const {
        const auto found = std::find_if(defaults_.begin(), defaults_.end(), [&id](const RadialRing& ring) { return ring.id == id; });
        return found == defaults_.end() ? nullptr : &*found;
    }

    std::string RingSet::setSlot(const std::string& ringId, int index, const RadialSlot& given) {
        const RadialRing* original = findDefault(ringId);
        const RadialRing* effective = find(ringId);
        if (effective == nullptr) {
            return "there is no ring '" + ringId + "'";
        }
        if (index < 0 || index >= maxSlots) {
            return "a slot index is 0 to " + std::to_string(maxSlots - 1);
        }
        RadialSlot slot = given.isGap() ? RadialSlot() : given;
        slot.shortcut.clear();
        if (!slot.key.empty() && !validKey(slot.key)) {
            return "a slot key is one capital letter or digit, not '" + slot.key + "'";
        }
        for (std::size_t i = 0; i < effective->slots.size(); ++i) {
            if (int(i) != index && !slot.key.empty() && effective->slots[i].key == slot.key) {
                return "key " + slot.key + " is already used by slot " + std::to_string(i) + " (" + effective->slots[i].label + ")";
            }
        }
        if (original == nullptr) {
            RadialRing& own = *std::find_if(userRings_.begin(), userRings_.end(), [&ringId](const RadialRing& ring) { return ring.id == ringId; });
            if (index >= int(own.slots.size())) {
                own.slots.resize(std::size_t(index) + 1);
            }
            own.slots[std::size_t(index)] = slot;
            while (!own.slots.empty() && own.slots.back().isGap()) {
                own.slots.pop_back();
            }
            if (own.bottomSlot >= int(own.slots.size())) {
                own.bottomSlot = -1;
            }
            rebuild();
            return std::string();
        }
        Override& override = overrides_[ringId];
        const bool asDefault = index < int(original->slots.size()) ? sameSlot(original->slots[std::size_t(index)], slot) : slot.isGap();
        if (asDefault) {
            override.slots.erase(index);
        } else {
            override.slots[index] = slot;
        }
        if (override.empty()) {
            overrides_.erase(ringId);
        }
        rebuild();
        return std::string();
    }

    std::string RingSet::setRing(const std::string& ringId, const std::optional<std::string>& title, const std::optional<std::string>& caption,
                                 const std::optional<std::string>& hub) {
        const RadialRing* original = findDefault(ringId);
        if (original == nullptr) {
            const auto own = std::find_if(userRings_.begin(), userRings_.end(), [&ringId](const RadialRing& ring) { return ring.id == ringId; });
            if (own == userRings_.end()) {
                return "there is no ring '" + ringId + "'";
            }
            own->title = title.value_or(own->title);
            own->caption = caption.value_or(own->caption);
            own->hubCommand = hub.value_or(own->hubCommand);
            rebuild();
            return std::string();
        }
        Override& override = overrides_[ringId];
        const auto apply =[](std::optional<std::string>& field, const std::optional<std::string>& value, const std::string& fallback) {
            if (value) {
                field = *value == fallback ? std::nullopt : value;
            }
        };
        apply(override.title, title, original->title);
        apply(override.caption, caption, original->caption);
        apply(override.hub, hub, original->hubCommand);
        if (override.empty()) {
            overrides_.erase(ringId);
        }
        rebuild();
        return std::string();
    }

    std::string RingSet::setContext(const std::string& context, const std::string& ring) {
        if (!knownContext(context)) {
            return "'" + context + "' is not a context openRing knows";
        }
        if (find(ring) == nullptr) {
            return "there is no ring '" + ring + "'";
        }
        const auto original = defaultContexts_.find(context);
        if (original != defaultContexts_.end() && original->second == ring) {
            contextOverrides_.erase(context);
        } else {
            contextOverrides_[context] = ring;
        }
        rebuild();
        return std::string();
    }

    void RingSet::reset(const std::string& ring) {
        overrides_.erase(ring);
        rebuild();
    }

    void RingSet::resetContext(const std::string& context) {
        contextOverrides_.erase(context);
        rebuild();
    }

    void RingSet::resetAll() {
        overrides_.clear();
        contextOverrides_.clear();
        userRings_.clear();
        overrideProblems_.clear();
        rebuild();
    }

    bool RingSet::isOverridden(const std::string& ring) const {
        return overrides_.count(ring) != 0;
    }

    bool RingSet::isUserRing(const std::string& id) const {
        return findDefault(id) == nullptr &&
               std::any_of(userRings_.begin(), userRings_.end(), [&id](const RadialRing& ring) { return ring.id == id; });
    }

    std::string RingSet::addRing(const RadialRing& given) {
        if (!isRingCommand(given.id) || given.id.size() <= 5) {
            return "a ring's id starts with 'ring.' ('ring.mine')";
        }
        if (find(given.id) != nullptr || findDefault(given.id) != nullptr ||
            std::any_of(userRings_.begin(), userRings_.end(), [&given](const RadialRing& ring) { return ring.id == given.id; })) {
            return "there is a ring '" + given.id + "' already";
        }
        if (int(given.slots.size()) > maxSlots) {
            return "a ring has at most " + std::to_string(maxSlots) + " slots";
        }
        RadialRing ring = given;
        std::set<std::string> keys;
        for (RadialSlot& slot : ring.slots) {
            if (slot.isGap()) {
                slot = RadialSlot();
                continue;
            }
            slot.shortcut.clear();
            if (!slot.key.empty() && !validKey(slot.key)) {
                return "a slot key is one capital letter or digit, not '" + slot.key + "'";
            }
            if (!slot.key.empty() && !keys.insert(slot.key).second) {
                return "key " + slot.key + " is used twice";
            }
        }
        while (!ring.slots.empty() && ring.slots.back().isGap()) {
            ring.slots.pop_back();
        }
        if (ring.bottomSlot >= int(ring.slots.size())) {
            ring.bottomSlot = -1;
        }
        userRings_.push_back(ring);
        rebuild();
        return std::string();
    }

    std::string RingSet::removeRing(const std::string& id) {
        if (!isUserRing(id)) {
            return findDefault(id) != nullptr ? "'" + id + "' is a shipped ring: reset it instead" : "there is no ring of yours called '" + id + "'";
        }
        userRings_.erase(std::remove_if(userRings_.begin(), userRings_.end(), [&id](const RadialRing& ring) { return ring.id == id; }), userRings_.end());
        for (auto it = contextOverrides_.begin(); it != contextOverrides_.end();) {
            it = it->second == id ? contextOverrides_.erase(it) : std::next(it);
        }
        for (RadialRing& ring : userRings_) {
            for (RadialSlot& slot : ring.slots) {
                if (slot.command == id) {
                    slot = RadialSlot();
                }
            }
            while (!ring.slots.empty() && ring.slots.back().isGap()) {
                ring.slots.pop_back();
            }
        }
        rebuild();
        for (const RadialRing& ring : defaults_) {   // a shipped ring can only name it through an override: setSlot drops what equals the default
            const RadialRing* effective = find(ring.id);
            for (std::size_t i = 0; effective != nullptr && i < effective->slots.size(); ++i) {
                if (effective->slots[i].command == id) {
                    setSlot(ring.id, int(i), RadialSlot());
                    effective = find(ring.id);
                }
            }
        }
        return std::string();
    }

    std::map<std::string, std::vector<std::string>> RingSet::uses() const {
        std::map<std::string, std::vector<std::string>> found;
        for (const RadialRing& ring : rings_) {
            if (!ring.hubCommand.empty()) {
                found[ring.hubCommand].push_back(ring.id + " hub");
            }
            for (std::size_t i = 0; i < ring.slots.size(); ++i) {
                const RadialSlot& slot = ring.slots[i];
                if (!slot.isGap()) {
                    found[slot.command].push_back(ring.id + " slot " + std::to_string(i));
                }
                if (!slot.optionsCommand.empty()) {
                    found[slot.optionsCommand].push_back(ring.id + " slot " + std::to_string(i) + " options");
                }
            }
        }
        return found;
    }

    RingSet::Coverage RingSet::coverage(const CommandRegistry& registry, const std::function<bool(const std::string&)>& hasKey) const {
        const std::map<std::string, std::vector<std::string>> used = uses();
        Coverage result;
        for (const CommandRegistry::Entry& entry : registry.all()) {
            const auto found = used.find(entry.id);
            if (found == used.end()) {
                if (!entry.planned && !isRingCommand(entry.id) && !(hasKey && hasKey(entry.id))) {
                    result.unreached.push_back(entry.id);
                }
                continue;
            }
            if (found->second.size() > 1) {
                result.several[entry.id] = found->second;
            }
            if (entry.planned) {
                result.plannedInRings.push_back(entry.id);
            }
        }
        return result;
    }

    std::string RingSet::overridesToText() const {
        json5::document out;
        json5::builder b(out);
        b.push_object();
        b["version"] = json5::value(1);
        b.push_object();
        for (const auto& [context, ring] : contextOverrides_) {
            b[context] = b.new_string(ring);
        }
        b["contexts"] = b.pop();
        b.push_array();
        for (const auto& [id, override] : overrides_) {
            b.push_object();
            b["id"] = b.new_string(id);
            if (override.title) {
                b["title"] = b.new_string(*override.title);
            }
            if (override.caption) {
                b["caption"] = b.new_string(*override.caption);
            }
            if (override.hub) {
                b["hub"] = b.new_string(*override.hub);
            }
            b.push_array();
            for (const auto& [index, slot] : override.slots) {
                b.push_object();
                b["index"] = json5::value(index);
                if (!slot.isGap()) {
                    b["label"] = b.new_string(slot.label);
                    if (!slot.key.empty()) {
                        b["key"] = b.new_string(slot.key);
                    }
                    b["command"] = b.new_string(slot.command);
                    if (!slot.optionsCommand.empty()) {
                        b["options"] = b.new_string(slot.optionsCommand);
                    }
                }
                b += b.pop();
            }
            b["slots"] = b.pop();
            b += b.pop();
        }
        b["rings"] = b.pop();
        if (!userRings_.empty()) {
            b.push_array();
            for (const RadialRing& ring : userRings_) {
                writeRing(b, ring);
            }
            b["userRings"] = b.pop();
        }
        b.pop();
        return jitnodes::tidyJson5(out);
    }

    std::string RingSet::toText() const {
        json5::document out;
        json5::builder b(out);
        b.push_object();
        b["version"] = json5::value(1);
        b.push_object();
        for (const auto& [context, ring] : contexts_) {
            if (findDefault(ring) != nullptr) {
                b[context] = b.new_string(ring);
            }
        }
        b["contexts"] = b.pop();
        b.push_array();
        for (const RadialRing& ring : rings_) {
            if (findDefault(ring.id) != nullptr) {
                writeRing(b, ring);
            }
        }
        b["rings"] = b.pop();
        b.pop();
        return jitnodes::tidyJson5(out);
    }

    void RingSet::overridesFromText(const std::string& source) {
        overrides_.clear();
        contextOverrides_.clear();
        userRings_.clear();
        overrideProblems_.clear();
        std::vector<Problem>& problems = overrideProblems_;
        json5::document parsed;
        const json5::value root = json5::from_string(source, parsed) ? json5::value() : json5::value(parsed);
        const json5::object_view object(root);
        if (!object.is_valid()) {
            problems.push_back({"", "your ring file is not a valid json5 object; it is ignored"});
            rebuild();
            return;
        }
        const json5::object_view contexts(object["contexts"]);
        for (const auto& [name, value] : contexts) {
            if (!knownContext(name) || !value.is_string()) {
                problems.push_back({"", std::string("your ring file: context ") + name + " is not one openRing knows"});
            } else {
                contextOverrides_[name] = value.get_c_str();
            }
        }
        const json5::array_view rings(object["rings"]);
        for (std::size_t r = 0; r < rings.size(); ++r) {
            const json5::object_view entry(rings[r]);
            const std::string id = text(entry["id"]);
            if (!entry.is_valid() || !isRingCommand(id)) {
                problems.push_back({"", "your ring file: ring " + std::to_string(r + 1) + " has no ring.* id"});
                continue;
            }
            Override override;
            override.title = optionalText(entry, "title");
            override.caption = optionalText(entry, "caption");
            override.hub = optionalText(entry, "hub");
            const json5::array_view slots(entry["slots"]);
            for (std::size_t s = 0; s < slots.size(); ++s) {
                const json5::object_view fields(slots[s]);
                const bool hasIndex = fields.is_valid() && fields.find("index") != fields.end() && fields["index"].is_number();
                const int index = hasIndex ? fields["index"].get<int>(-1) : -1;
                if (index < 0 || index >= maxSlots) {
                    problems.push_back({id, "your ring file: slot entry " + std::to_string(s + 1) + " has no index from 0 to " + std::to_string(maxSlots - 1)});
                    continue;
                }
                RadialSlot slot = readSlot(fields);
                if (!slot.key.empty() && !validKey(slot.key)) {
                    problems.push_back({id, "your ring file: slot " + slot.label + ": key \"" + slot.key + "\" is not one capital letter or digit"});
                    slot.key.clear();
                }
                override.slots[index] = slot;
            }
            if (!override.empty()) {
                overrides_[id] = override;
            }
        }
        const json5::array_view own(object["userRings"]);
        for (std::size_t r = 0; r < own.size(); ++r) {
            RadialRing ring;
            std::vector<Problem> found;
            const bool read = readRing(own[r], r, ring, found);
            for (Problem& problem : found) {
                problem.message = "your ring file: " + problem.message;
                problems.push_back(problem);
            }
            if (!read) {
                continue;
            }
            if (std::any_of(userRings_.begin(), userRings_.end(), [&ring](const RadialRing& other) { return other.id == ring.id; })) {
                problems.push_back({ring.id, "your ring file: is defined twice; the first is kept"});
                continue;
            }
            userRings_.push_back(ring);
        }
        rebuild();
    }

    void RingSet::loadOverrides(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (path.empty() || !in) {
            overrides_.clear();
            contextOverrides_.clear();
            userRings_.clear();
            overrideProblems_.clear();
            rebuild();
            return;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        overridesFromText(buffer.str());
    }

    bool RingSet::saveOverrides(const std::string& path) const {
        if (path.empty()) {
            return false;
        }
        const std::filesystem::path file = std::filesystem::u8path(path);
        std::error_code problem;
        if (!hasOverrides()) {
            std::filesystem::remove(file, problem);
            return true;
        }
        std::filesystem::create_directories(file.parent_path(), problem);
        const std::filesystem::path temp = file.u8string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out << overridesToText();
            if (!out) {
                return false;
            }
        }
        std::filesystem::rename(temp, file, problem);
        return !problem;
    }

    std::string RingSet::importOverrides(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (path.empty() || !in) {
            return "cannot read " + path;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        json5::document parsed;
        if (json5::from_string(buffer.str(), parsed) || !json5::object_view(json5::value(parsed)).is_valid()) {
            return path + " is not a ring file (not a json5 object)";
        }
        overridesFromText(buffer.str());
        return std::string();
    }

    std::string RingSet::exportOverrides(const std::string& path) const {
        if (path.empty()) {
            return "no file named";
        }
        std::ofstream out(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
        out << overridesToText();
        return out ? std::string() : "cannot write " + path;
    }

    namespace {

        std::string slotText(const RadialSlot& slot) {
            if (slot.isGap()) {
                return "a gap";
            }
            return (slot.label.empty() ? slot.command : slot.label) + " (" + slot.command + (slot.key.empty() ? "" : ", key " + slot.key) + ")";
        }

        std::string join(const std::vector<std::string>& parts, const char* separator) {
            std::string out;
            for (const std::string& part : parts) {
                out += (out.empty() ? "" : separator) + part;
            }
            return out;
        }

        std::string plural(std::size_t count, const char* one) {
            return std::to_string(count) + " " + one + (count == 1 ? "" : "s");
        }

    }

    std::vector<RingSet::Difference> RingSet::differences() const {
        std::vector<Difference> found;
        for (const auto& [id, override] : overrides_) {
            Difference difference;
            difference.kind = Difference::Kind::Ring;
            difference.id = id;
            const RadialRing* shipped = findDefault(id);
            std::vector<std::string> parts, details;
            if (!override.slots.empty()) {
                parts.push_back(plural(override.slots.size(), "slot"));
            }
            for (const auto& [field, value] : {std::pair<const char*, const std::optional<std::string>*>{"the title", &override.title},
                                               {"the caption", &override.caption}, {"the hub", &override.hub}}) {
                if (value->has_value()) {
                    parts.push_back(field);
                    details.push_back(std::string(field) + " \"" + **value + "\"");
                }
            }
            for (const auto& [index, slot] : override.slots) {
                const RadialSlot none{};
                const RadialSlot& was = shipped != nullptr && index < int(shipped->slots.size()) ? shipped->slots[std::size_t(index)] : none;
                details.push_back("slot " + std::to_string(index) + ": " + slotText(slot) + " instead of " + slotText(was));
            }
            const RadialRing* ring = find(id);
            const std::string title = ring != nullptr && !ring->title.empty() ? ring->title : id;
            difference.summary = title + "   " + id + "   " + (shipped == nullptr ? "no such ring" : join(parts, ", "));
            difference.detail = title + " (" + id + "): " + join(details, "; ");
            found.push_back(difference);
        }
        for (const RadialRing& ring : userRings_) {
            Difference difference;
            difference.kind = Difference::Kind::UserRing;
            difference.id = ring.id;
            const std::string title = ring.title.empty() ? ring.id : ring.title;
            difference.summary = title + "   " + ring.id + "   " + plural(ring.slots.size(), "slot");
            difference.detail = title + " (" + ring.id + "): a ring of your own with " + plural(ring.slots.size(), "slot");
            found.push_back(difference);
        }
        for (const auto& [context, ring] : contextOverrides_) {
            Difference difference;
            difference.kind = Difference::Kind::Context;
            difference.id = context;
            const auto shipped = defaultContexts_.find(context);
            const std::string was = shipped == defaultContexts_.end() ? std::string("none") : shipped->second;
            difference.summary = context + "   opens " + ring + " (shipped: " + was + ")";
            difference.detail = "The " + context + " context opens " + ring + " instead of " + was + ".";
            found.push_back(difference);
        }
        return found;
    }

    std::string RingSet::resetDifference(const Difference& difference) {
        switch (difference.kind) {
            case Difference::Kind::Ring:
                reset(difference.id);
                return std::string();
            case Difference::Kind::UserRing:
                return removeRing(difference.id);
            case Difference::Kind::Context:
                resetContext(difference.id);
                return std::string();
        }
        return std::string();
    }

    const RadialRing* RingSet::ringFor(const std::string& context) const {
        const auto found = contexts_.find(context);
        return found == contexts_.end() ? nullptr : find(found->second);
    }

    std::string RingSet::commandForKey(const std::string& id, const std::string& key) const {
        if (const RadialRing* ring = find(id); ring != nullptr && !key.empty()) {
            for (const RadialSlot& slot : ring->slots) {
                if (slot.key == key) {
                    return slot.command;
                }
            }
        }
        return std::string();
    }

    std::vector<RingSet::Problem> RingSet::check(const CommandRegistry& registry) const {
        std::vector<Problem> found;
        const auto checkCommand = [this, &registry, &found](const RadialRing& ring, const std::string& where, const std::string& command) {
            if (command.empty() || registry.has(command)) {
                return;
            }
            if (isRingCommand(command) && find(command) == nullptr) {
                found.push_back({ring.id, where + ": " + command + " names no ring"});
            } else {
                found.push_back({ring.id, where + ": unknown command " + command});
            }
        };
        for (const RadialRing& ring : rings_) {
            checkCommand(ring, "hub", ring.hubCommand);
            bool anyUsable = false;
            for (const RadialSlot& slot : ring.slots) {
                checkCommand(ring, "slot " + slot.label, slot.command);
                checkCommand(ring, "slot " + slot.label + " options", slot.optionsCommand);
                const CommandRegistry::Entry* entry = slot.isGap() ? nullptr : registry.find(slot.command);
                if (entry != nullptr && !entry->planned) {
                    anyUsable = true;
                }
            }
            if (!anyUsable && ring.dynamic.empty()) {
                found.push_back({ring.id, "no slot runs a built command", true});
            }
        }
        std::set<std::string> reached;
        std::vector<std::string> pending;
        for (const auto& [context, id] : contexts_) {
            if (reached.insert(id).second) {
                pending.push_back(id);
            }
        }
        while (!pending.empty()) {
            const RadialRing* ring = find(pending.back());
            pending.pop_back();
            std::vector<std::string> targets = {ring->hubCommand};
            for (const RadialSlot& slot : ring->slots) {
                targets.push_back(slot.command);
                targets.push_back(slot.optionsCommand);
                if (slot.command == "doc.newArtboard") {
                    targets.push_back("ring.newArtboard");   // the command opens it
                }
            }
            for (const std::string& target : targets) {
                if (find(target) != nullptr && reached.insert(target).second) {
                    pending.push_back(target);
                }
            }
        }
        for (const RadialRing& ring : rings_) {
            if (reached.count(ring.id) == 0) {
                found.push_back({ring.id, "no context and no other ring opens it"});
            }
        }
        return found;
    }

    void fillAssetSlots(RadialRing& ring, std::vector<std::string> assets, const std::vector<std::string>& recent, const std::string& moreCommand) {
        std::sort(assets.begin(), assets.end());
        std::vector<std::string> ordered;
        for (const std::string& type : recent) {
            if (std::find(assets.begin(), assets.end(), type) != assets.end() && std::find(ordered.begin(), ordered.end(), type) == ordered.end()) {
                ordered.push_back(type);
            }
        }
        for (const std::string& type : assets) {
            if (std::find(ordered.begin(), ordered.end(), type) == ordered.end()) {
                ordered.push_back(type);
            }
        }
        std::set<std::string> used;
        for (const RadialSlot& slot : ring.slots) {
            if (!slot.key.empty()) {
                used.insert(slot.key);
            }
        }
        const int room = RingSet::maxSlots - int(ring.slots.size()) - 1;
        for (int i = 0; i < room && i < int(ordered.size()); ++i) {
            RadialSlot slot;
            slot.label = ordered[std::size_t(i)];
            slot.command = "node.add." + ordered[std::size_t(i)];
            for (const char c : slot.label) {
                const std::string key(1, char(std::toupper(static_cast<unsigned char>(c))));
                if (validKey(key) && used.insert(key).second) {
                    slot.key = key;
                    break;
                }
            }
            ring.slots.push_back(slot);
        }
        if (int(ring.slots.size()) < RingSet::maxSlots) {
            RadialSlot more;
            more.label = "More...";
            more.command = moreCommand;
            ring.slots.push_back(more);
        }
    }

}
