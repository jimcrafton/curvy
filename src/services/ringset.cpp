#include "curvy/services/ringset.h"

#include <json5/json5.hpp>
#include <json5/json5_input.hpp>

#include <algorithm>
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

    }

    const std::vector<std::string>& RingSet::contexts() {
        static const std::vector<std::string> names = {"timeline", "node", "noDocument", "tracing", "overShape", "page", "workspace"};
        return names;
    }

    void RingSet::fromText(const std::string& source) {
        rings_.clear();
        contexts_.clear();
        problems_.clear();
        json5::document parsed;
        if (json5::from_string(source, parsed)) {
            problems_.push_back({"", "the ring file is not valid json5"});
            return;
        }
        const json5::value root = parsed;
        const json5::object_view object(root);
        if (!object.is_valid()) {
            problems_.push_back({"", "the ring file holds no object"});
            return;
        }
        const json5::array_view rings(object["rings"]);
        for (std::size_t r = 0; r < rings.size(); ++r) {
            const json5::object_view entry(rings[r]);
            const std::string id = text(entry["id"]);
            if (!entry.is_valid() || !isRingCommand(id) || id.size() <= 5) {
                problems_.push_back({"", "ring " + std::to_string(r + 1) + " has no ring.* id"});
                continue;
            }
            if (find(id) != nullptr) {
                problems_.push_back({id, "is defined twice; the first is kept"});
                continue;
            }
            RadialRing ring;
            ring.id = id;
            ring.title = text(entry["title"]);
            ring.caption = text(entry["caption"]);
            ring.hubCommand = text(entry["hub"]);
            ring.openAtParent = text(entry["openAt"]) == "parent";
            if (entry.find("bottomSlot") != entry.end() && entry["bottomSlot"].is_number()) {
                ring.bottomSlot = entry["bottomSlot"].get<int>(-1);
            }
            const json5::array_view slots(entry["slots"]);
            std::set<std::string> keys;
            for (std::size_t s = 0; s < slots.size(); ++s) {
                if (int(ring.slots.size()) == maxSlots) {
                    problems_.push_back({id, "has more than " + std::to_string(maxSlots) + " slots; the rest are left out"});
                    break;
                }
                RadialSlot slot;
                const json5::object_view fields(slots[s]);
                if (fields.is_valid()) {
                    slot.label = text(fields["label"]);
                    slot.key = text(fields["key"]);
                    slot.command = text(fields["command"]);
                    slot.optionsCommand = text(fields["options"]);
                    if (slot.command.empty()) {
                        problems_.push_back({id, "slot " + std::to_string(s + 1) + " has no command; it is left empty"});
                        slot = RadialSlot();
                    }
                } else if (!slots[s].is_null() && !slots[s].is_number()) {   // the json5 reader reads null as the number 0
                    problems_.push_back({id, "slot " + std::to_string(s + 1) + " is neither a slot nor null; it is left empty"});
                }
                if (!slot.key.empty() && !validKey(slot.key)) {
                    problems_.push_back({id, "slot " + slot.label + ": key \"" + slot.key + "\" is not one capital letter or digit"});
                    slot.key.clear();
                } else if (!slot.key.empty() && !keys.insert(slot.key).second) {
                    problems_.push_back({id, "slot " + slot.label + ": key " + slot.key + " is already used in this ring"});
                    slot.key.clear();
                }
                ring.slots.push_back(slot);
            }
            if (ring.bottomSlot >= int(ring.slots.size())) {
                problems_.push_back({id, "bottomSlot is past the last slot"});
                ring.bottomSlot = -1;
            }
            rings_.push_back(ring);
        }
        const json5::object_view contexts(object["contexts"]);
        for (const auto& [name, value] : contexts) {
            const std::string ring = text(value);
            if (std::find(RingSet::contexts().begin(), RingSet::contexts().end(), name) == RingSet::contexts().end()) {
                problems_.push_back({"", std::string("context ") + name + " is not one openRing knows"});
            } else if (find(ring) == nullptr) {
                problems_.push_back({"", std::string("context ") + name + " names no ring (\"" + ring + "\")"});
            } else {
                contexts_[name] = ring;
            }
        }
    }

    bool RingSet::load(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (!in) {
            rings_.clear();
            contexts_.clear();
            problems_ = {{"", "cannot read " + path}};
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        fromText(buffer.str());
        return true;
    }

    const RadialRing* RingSet::find(const std::string& id) const {
        const auto found = std::find_if(rings_.begin(), rings_.end(), [&id](const RadialRing& ring) { return ring.id == id; });
        return found == rings_.end() ? nullptr : &*found;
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
            if (!anyUsable) {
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

}
