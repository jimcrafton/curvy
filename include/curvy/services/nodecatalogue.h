#pragma once

#include <string>
#include <vector>

namespace curvy {

    // @reflect ignore=true
    struct NodeCatalogueEntry {
        std::string type;
        std::string label;   // what rings and the browser show; the type name when the file gives none
        std::string key;     // the slot key in the category's ring
    };

    // @reflect ignore=true
    struct NodeCategory {
        std::string id;
        std::string label;
        std::string key;
        std::string color;   // "#rrggbb"
        std::string icon;    // the icon its nodes without one of their own show: Resources/icons/nodes/<icon>.svg
        bool assets = false;   // holds the installed assets (filled from the asset library, not from the file)
        std::vector<NodeCatalogueEntry> nodes;
    };

    // Which node types the Add node rings and the node browser offer, in categories (docs/add-nodes-plan.md, GD-14): the defaults read from
    // Resources/nodes.json5 and the user's nodes.json5 beside the settings on top (a category there replaces the default with the same id or
    // is added after them; a `hidden` list there replaces the default's). Plain values, so the Python module can read it.
    // @reflect ignore=true
    class NodeCatalogue {
    public:
        struct Problem {
            std::string where;   // the category's id, or "" for the file
            std::string message;
            bool warning = false;
        };

        static constexpr int maxPerCategory = 12;

        // Replaces the defaults with what `text` holds; the overrides stay and are applied again. What it cannot use is skipped and listed in
        // problems(): a category with no id, a repeated category id or key, a node with no type, a repeated type or key in a category, a
        // category past maxPerCategory nodes (the rest are dropped).
        void fromText(const std::string& text);
        // False when the file cannot be read; the defaults are left empty and problems() says so.
        bool load(const std::string& path);
        // The user's file, in the same shape. A missing file means no overrides.
        void overridesFromText(const std::string& text);
        void loadOverrides(const std::string& path);

        // The effective categories, in order.
        const std::vector<NodeCategory>& categories() const { return categories_; }
        const std::vector<std::string>& hidden() const { return hidden_; }
        bool isHidden(const std::string& type) const;
        const NodeCategory* findCategory(const std::string& id) const;
        // The category that lists `type` (nullptr: none, the browser's "Other"). An asset is in the assets category when `isAsset`.
        const NodeCategory* categoryOf(const std::string& type, bool isAsset = false) const;
        const NodeCatalogueEntry* entryOf(const std::string& type) const;
        // The entry's label, else the type name.
        std::string labelOf(const std::string& type) const;

        // What reading the files found.
        const std::vector<Problem>& problems() const { return problems_; }
        // What the catalogue asks of the registered node types (`registered`, assets included; `assets` the asset type names): a listed or
        // hidden type nobody registered is an error; a registered type in no category and not hidden is a warning ("Other").
        std::vector<Problem> check(const std::vector<std::string>& registered, const std::vector<std::string>& assets) const;
        // The registered types that are neither in a category nor hidden nor assets, sorted: the browser's "Other".
        std::vector<std::string> uncatalogued(const std::vector<std::string>& registered, const std::vector<std::string>& assets) const;

    private:
        struct Parsed {
            std::vector<NodeCategory> categories;
            std::vector<std::string> hidden;
            bool hasHidden = false;
            std::vector<Problem> problems;
        };
        static Parsed parse(const std::string& text, const std::string& what);
        void rebuild();

        Parsed defaults_;
        Parsed overrides_;
        std::vector<NodeCategory> categories_;
        std::vector<std::string> hidden_;
        std::vector<Problem> problems_;
    };

}
