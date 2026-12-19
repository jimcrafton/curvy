#pragma once

#include "curvy/services/nodecatalogue.h"

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // One type the node browser offers (GD-16): what it shows and what a search looks at. Plain values, for the browser, tests and Python.
    // @reflect ignore=true
    struct NodeBrowserEntry {
        std::string type;
        std::string label;           // the catalogue's label, else the type name
        std::string category;        // the category's id; otherCategoryId for a type in none
        std::string categoryLabel;
        std::string color;           // the category's "#rrggbb"
        std::string description;
        std::vector<std::string> tags;
        bool asset = false;
    };

    // The browser's category for registered types the catalogue neither lists nor hides.
    inline constexpr const char* otherCategoryId = "other";

    // Where a search found its text in an entry.
    // @reflect ignore=true
    struct NodeBrowserMatch {
        static constexpr std::size_t none = std::string::npos;
        std::size_t entry = 0;           // index into the entries searched
        int rank = 0;                    // 0: the label (or type) starts with the text, 1: it contains it, 2: the description, category or a tag does
        std::size_t labelAt = none;      // where the text starts in the label, for lighting it
        std::size_t descriptionAt = none;
    };

    // Every type the browser offers, in the catalogue's order: each category's nodes, the assets (sorted) in the assets category, then the
    // uncatalogued types (sorted) under otherCategoryId. Hidden types and types nobody registered are left out. `registered` holds every
    // registered type, assets included; descriptions and tags come from the jitnodes registry.
    std::vector<NodeBrowserEntry> nodeBrowserEntries(const NodeCatalogue& catalogue, const std::vector<std::string>& registered,
                                                     const std::vector<std::string>& assets);
    // The same for what the jitnodes registry holds now.
    std::vector<NodeBrowserEntry> nodeBrowserEntries(const NodeCatalogue& catalogue);

    // The entries in `category` (empty: all) that `text` matches, ignoring case: labels that start with it (shorter labels first), then labels
    // that contain it, then the rest that match in the description, category or tags; other ties keep the entries' order. Empty text matches
    // every entry in the category.
    std::vector<NodeBrowserMatch> searchNodes(const std::vector<NodeBrowserEntry>& entries, const std::string& text, const std::string& category);
    // GD-17: the browser's Favourites row, which lists the starred types; no entry has it as its category.
    inline constexpr const char* favouritesCategoryId = "favourites";
    // The entries among `favourites` (types) that `text` matches: with no text in the order they were starred, else as searchNodes orders them.
    std::vector<NodeBrowserMatch> searchFavourites(const std::vector<NodeBrowserEntry>& entries, const std::string& text,
                                                   const std::vector<std::string>& favourites);
    // How many entries are in `category` (empty: all).
    std::size_t countInCategory(const std::vector<NodeBrowserEntry>& entries, const std::string& category);

}
