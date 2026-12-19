#include "curvy/services/nodesearch.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cctype>
#include <set>

namespace curvy {

    namespace {

        std::string lower(const std::string& text) {
            std::string out = text;
            for (char& c : out) {
                c = char(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }

        std::string trimmed(const std::string& text) {
            const std::size_t first = text.find_first_not_of(" \t");
            if (first == std::string::npos) {
                return std::string();
            }
            const std::size_t last = text.find_last_not_of(" \t");
            return text.substr(first, last - first + 1);
        }

        NodeBrowserEntry entryFor(const std::string& type, const std::string& label, const NodeCategory* category, bool asset) {
            const jitnodes::NodeTypeInfo info = jitnodes::NodeRegistry::instance().info(type);
            NodeBrowserEntry entry;
            entry.type = type;
            entry.label = label.empty() ? type : label;
            entry.category = category != nullptr ? category->id : std::string(otherCategoryId);
            entry.categoryLabel = category != nullptr ? category->label : std::string("Other");
            entry.color = category != nullptr ? category->color : std::string("#6a6e78");
            entry.description = info.description;
            entry.tags = info.tags;
            entry.asset = asset;
            return entry;
        }

    }

    std::vector<NodeBrowserEntry> nodeBrowserEntries(const NodeCatalogue& catalogue, const std::vector<std::string>& registered,
                                                     const std::vector<std::string>& assets) {
        const std::set<std::string> known(registered.begin(), registered.end());
        std::vector<std::string> sortedAssets = assets;
        std::sort(sortedAssets.begin(), sortedAssets.end());
        std::vector<NodeBrowserEntry> entries;
        for (const NodeCategory& category : catalogue.categories()) {
            if (category.assets) {
                for (const std::string& type : sortedAssets) {
                    if (known.count(type) != 0 && !catalogue.isHidden(type)) {
                        entries.push_back(entryFor(type, catalogue.labelOf(type), &category, true));
                    }
                }
                continue;
            }
            for (const NodeCatalogueEntry& node : category.nodes) {
                if (known.count(node.type) != 0 && !catalogue.isHidden(node.type)) {
                    entries.push_back(entryFor(node.type, node.label, &category, false));
                }
            }
        }
        for (const std::string& type : catalogue.uncatalogued(registered, assets)) {
            entries.push_back(entryFor(type, catalogue.labelOf(type), nullptr, false));
        }
        return entries;
    }

    std::vector<NodeBrowserEntry> nodeBrowserEntries(const NodeCatalogue& catalogue) {
        const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
        return nodeBrowserEntries(catalogue, registry.typeNames(), registry.assetNames());
    }

    std::vector<NodeBrowserMatch> searchNodes(const std::vector<NodeBrowserEntry>& entries, const std::string& text, const std::string& category) {
        const std::string needle = lower(trimmed(text));
        std::vector<NodeBrowserMatch> matches;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const NodeBrowserEntry& entry = entries[i];
            if (!category.empty() && entry.category != category) {
                continue;
            }
            NodeBrowserMatch match;
            match.entry = i;
            if (needle.empty()) {
                matches.push_back(match);
                continue;
            }
            const std::string label = lower(entry.label);
            const std::string type = lower(entry.type);
            match.labelAt = label.find(needle);
            match.descriptionAt = lower(entry.description).find(needle);
            if (match.labelAt == 0 || type.rfind(needle, 0) == 0) {
                match.rank = 0;
            } else if (match.labelAt != std::string::npos || type.find(needle) != std::string::npos) {
                match.rank = 1;
            } else {
                bool found = match.descriptionAt != std::string::npos || lower(entry.categoryLabel).find(needle) != std::string::npos;
                for (const std::string& tag : entry.tags) {
                    found = found || lower(tag).find(needle) != std::string::npos;
                }
                if (!found) {
                    continue;
                }
                match.rank = 2;
            }
            matches.push_back(match);
        }
        if (needle.empty()) {
            return matches;   // every entry, in the catalogue's order
        }
        std::stable_sort(matches.begin(), matches.end(), [&entries](const NodeBrowserMatch& a, const NodeBrowserMatch& b) {
            if (a.rank != b.rank) {
                return a.rank < b.rank;
            }
            if (a.rank == 0) {
                return entries[a.entry].label.size() < entries[b.entry].label.size();   // "Scatter" before "Scatter along stroke"
            }
            return false;
        });
        return matches;
    }

    std::vector<NodeBrowserMatch> searchFavourites(const std::vector<NodeBrowserEntry>& entries, const std::string& text,
                                                   const std::vector<std::string>& favourites) {
        const auto starredAt = [&favourites](const std::string& type) {
            return std::size_t(std::find(favourites.begin(), favourites.end(), type) - favourites.begin());
        };
        std::vector<NodeBrowserMatch> matches = searchNodes(entries, text, std::string());
        matches.erase(std::remove_if(matches.begin(), matches.end(),
                                     [&](const NodeBrowserMatch& m) { return starredAt(entries[m.entry].type) == favourites.size(); }),
                      matches.end());
        if (trimmed(text).empty()) {
            std::stable_sort(matches.begin(), matches.end(), [&](const NodeBrowserMatch& a, const NodeBrowserMatch& b) {
                return starredAt(entries[a.entry].type) < starredAt(entries[b.entry].type);
            });
        }
        return matches;
    }

    std::size_t countInCategory(const std::vector<NodeBrowserEntry>& entries, const std::string& category) {
        if (category.empty()) {
            return entries.size();
        }
        return std::size_t(std::count_if(entries.begin(), entries.end(), [&category](const NodeBrowserEntry& entry) { return entry.category == category; }));
    }

}
