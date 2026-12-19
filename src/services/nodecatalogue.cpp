#include "curvy/services/nodecatalogue.h"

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

        bool readFile(const std::string& path, std::string& out) {
            std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
            if (!in) {
                return false;
            }
            std::ostringstream buffer;
            buffer << in.rdbuf();
            out = buffer.str();
            return true;
        }

        bool contains(const std::vector<std::string>& list, const std::string& value) {
            return std::find(list.begin(), list.end(), value) != list.end();
        }

    }

    NodeCatalogue::Parsed NodeCatalogue::parse(const std::string& source, const std::string& what) {
        Parsed parsed;
        json5::document document;
        if (json5::from_string(source, document)) {
            parsed.problems.push_back({"", what + " is not valid json5"});
            return parsed;
        }
        const json5::value root = document;
        const json5::object_view object(root);
        if (!object.is_valid()) {
            parsed.problems.push_back({"", what + " holds no object"});
            return parsed;
        }
        std::set<std::string> categoryKeys;
        const json5::array_view categories(object["categories"]);
        for (std::size_t c = 0; c < categories.size(); ++c) {
            const json5::object_view entry(categories[c]);
            NodeCategory category;
            category.id = text(entry["id"]);
            if (category.id.empty()) {
                parsed.problems.push_back({"", "category " + std::to_string(c) + " has no id"});
                continue;
            }
            const auto same = [&category](const NodeCategory& other) { return other.id == category.id; };
            if (std::any_of(parsed.categories.begin(), parsed.categories.end(), same)) {
                parsed.problems.push_back({category.id, "is defined twice; the first is kept"});
                continue;
            }
            category.label = text(entry["label"]);
            if (category.label.empty()) {
                category.label = category.id;
            }
            category.key = text(entry["key"]);
            if (!category.key.empty() && (!validKey(category.key) || !categoryKeys.insert(category.key).second)) {
                parsed.problems.push_back({category.id, "key \"" + category.key + "\" is not a letter or digit, or is taken; left without a key"});
                category.key.clear();
            }
            category.color = text(entry["color"]);
            category.icon = text(entry["icon"]);
            const json5::value assets = entry["assets"];
            category.assets = assets.is_boolean() && assets.get_bool();
            std::set<std::string> keys;
            const json5::array_view nodes(entry["nodes"]);
            for (std::size_t n = 0; n < nodes.size(); ++n) {
                const json5::object_view node(nodes[n]);
                NodeCatalogueEntry item;
                item.type = text(node["type"]);
                if (item.type.empty()) {
                    parsed.problems.push_back({category.id, "node " + std::to_string(n) + " has no type"});
                    continue;
                }
                const auto sameType = [&item](const NodeCatalogueEntry& other) { return other.type == item.type; };
                if (std::any_of(category.nodes.begin(), category.nodes.end(), sameType)) {
                    parsed.problems.push_back({category.id, item.type + " is listed twice; the first is kept"});
                    continue;
                }
                if (int(category.nodes.size()) >= maxPerCategory) {
                    parsed.problems.push_back({category.id, "has more than " + std::to_string(maxPerCategory) + " nodes; " + item.type + " is left out"});
                    continue;
                }
                item.label = text(node["label"]);
                if (item.label.empty()) {
                    item.label = item.type;
                }
                item.key = text(node["key"]);
                if (!item.key.empty() && (!validKey(item.key) || !keys.insert(item.key).second)) {
                    parsed.problems.push_back({category.id, item.type + ": key \"" + item.key + "\" is not a letter or digit, or is taken; left without a key"});
                    item.key.clear();
                }
                category.nodes.push_back(item);
            }
            parsed.categories.push_back(category);
        }
        const json5::value hidden = object["hidden"];
        if (hidden.is_array()) {
            parsed.hasHidden = true;
            const json5::array_view list(hidden);
            for (std::size_t i = 0; i < list.size(); ++i) {
                const std::string type = text(list[i]);
                if (!type.empty() && !contains(parsed.hidden, type)) {
                    parsed.hidden.push_back(type);
                }
            }
        }
        return parsed;
    }

    void NodeCatalogue::fromText(const std::string& source) {
        defaults_ = parse(source, "the node catalogue");
        rebuild();
    }

    bool NodeCatalogue::load(const std::string& path) {
        std::string source;
        if (!readFile(path, source)) {
            defaults_ = Parsed();
            defaults_.problems.push_back({"", "cannot read " + path});
            rebuild();
            return false;
        }
        fromText(source);
        return true;
    }

    void NodeCatalogue::overridesFromText(const std::string& source) {
        overrides_ = parse(source, "the user's node catalogue");
        rebuild();
    }

    void NodeCatalogue::loadOverrides(const std::string& path) {
        std::string source;
        if (!readFile(path, source)) {
            overrides_ = Parsed();
            rebuild();
            return;
        }
        overridesFromText(source);
    }

    void NodeCatalogue::rebuild() {
        categories_ = defaults_.categories;
        for (const NodeCategory& category : overrides_.categories) {
            const auto same = [&category](const NodeCategory& other) { return other.id == category.id; };
            const auto at = std::find_if(categories_.begin(), categories_.end(), same);
            if (at != categories_.end()) {
                *at = category;
            } else {
                categories_.push_back(category);
            }
        }
        hidden_ = overrides_.hasHidden ? overrides_.hidden : defaults_.hidden;
        problems_ = defaults_.problems;
        problems_.insert(problems_.end(), overrides_.problems.begin(), overrides_.problems.end());
        std::set<std::string> keys;
        for (NodeCategory& category : categories_) {
            if (!category.key.empty() && !keys.insert(category.key).second) {
                problems_.push_back({category.id, "key \"" + category.key + "\" is taken by another category; left without a key"});
                category.key.clear();
            }
        }
    }

    bool NodeCatalogue::isHidden(const std::string& type) const {
        return contains(hidden_, type);
    }

    const NodeCategory* NodeCatalogue::findCategory(const std::string& id) const {
        for (const NodeCategory& category : categories_) {
            if (category.id == id) {
                return &category;
            }
        }
        return nullptr;
    }

    const NodeCategory* NodeCatalogue::categoryOf(const std::string& type, bool isAsset) const {
        for (const NodeCategory& category : categories_) {
            if (isAsset && category.assets) {
                return &category;
            }
            for (const NodeCatalogueEntry& entry : category.nodes) {
                if (entry.type == type) {
                    return &category;
                }
            }
        }
        return nullptr;
    }

    const NodeCatalogueEntry* NodeCatalogue::entryOf(const std::string& type) const {
        for (const NodeCategory& category : categories_) {
            for (const NodeCatalogueEntry& entry : category.nodes) {
                if (entry.type == type) {
                    return &entry;
                }
            }
        }
        return nullptr;
    }

    std::string NodeCatalogue::labelOf(const std::string& type) const {
        const NodeCatalogueEntry* entry = entryOf(type);
        return entry != nullptr ? entry->label : type;
    }

    std::vector<NodeCatalogue::Problem> NodeCatalogue::check(const std::vector<std::string>& registered, const std::vector<std::string>& assets) const {
        std::vector<Problem> found;
        for (const NodeCategory& category : categories_) {
            for (const NodeCatalogueEntry& entry : category.nodes) {
                if (!contains(registered, entry.type)) {
                    found.push_back({category.id, entry.type + " is not a registered node type"});
                }
            }
        }
        for (const std::string& type : hidden_) {
            if (!contains(registered, type)) {
                found.push_back({"", "hidden type " + type + " is not a registered node type"});
            }
        }
        for (const std::string& type : uncatalogued(registered, assets)) {
            found.push_back({"", type + " is in no category: the browser lists it under Other", true});
        }
        return found;
    }

    std::vector<std::string> NodeCatalogue::uncatalogued(const std::vector<std::string>& registered, const std::vector<std::string>& assets) const {
        std::vector<std::string> result;
        for (const std::string& type : registered) {
            if (!isHidden(type) && !contains(assets, type) && entryOf(type) == nullptr) {
                result.push_back(type);
            }
        }
        std::sort(result.begin(), result.end());
        return result;
    }

}
