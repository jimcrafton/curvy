#pragma once

#include "curvy/document/scrubtags.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace jitnodes {
    class NodeRegistry;
}

namespace curvy {

    // What the scrub HUD offers per node type, as data (docs/scrub-designer-plan.md): the defaults read from Resources/scrubs.json5 and the
    // user's overrides on top (scrubs.json5 next to settings.json5; only the overrides are saved). types() is what a document is given
    // (GraphDocument::setScrubTypes); scrubEntriesOf reads a node's own scrub tags first, then these. Plain values, so the Python module and a
    // designer can read and edit it.
    //
    // The files: { version: 1, types: { <node type>: [ entry, ... ] } }, an entry { key: "W", param: "width", name: "Width", range: [0.5, 40],
    // rate: 0.08, scale: 1, unit: " pt", digits: 1, snaps: [1, 2], part: "outline" } or, for a colour group's channel, { key: "H",
    // group: "color", channel: "hue" }. Values are stored values; a field left out falls back as the scrub tags do. The array's order is the
    // chip's. In the overrides a type is either a whole list (it replaces the type's) or an object of entries by id (ScrubTemplate::id: the
    // parameter, or "color_hue"): an entry's fields replace the default's, null removes it, key "" keeps it without a key, an id the defaults
    // lack adds it.
    // @reflect ignore=true
    class ScrubSet {
    public:
        struct Problem {
            std::string type;   // the node type, or "" for the file
            std::string message;
            bool warning = false;
        };

        // `nodeTypes` makes a node of a type to check entries against (its parameters and colour groups).
        explicit ScrubSet(const jitnodes::NodeRegistry& nodeTypes);

        // Replaces the defaults with what `text` holds; the overrides stay and are applied again. What it cannot use is skipped and listed in
        // problems(); the rest of the type stays.
        void fromText(const std::string& text);
        // False when the file cannot be read: no defaults then, and problems() says so.
        bool load(const std::string& path);

        // Replaces the overrides with what `text` holds (the file's shape above).
        void overridesFromText(const std::string& text);
        std::string overridesToText() const;
        // A missing file means no overrides.
        void loadOverrides(const std::string& path);
        // Writes the overrides; with none, removes the file.
        bool saveOverrides(const std::string& path) const;
        bool hasOverrides() const { return !overrides_.empty(); }

        // The effective entries, every node type's, in chip order. An entry without a key (0) is kept but offered by no chip.
        const ScrubTypes& types() const { return *types_; }
        // The same, shared, for GraphDocument::setScrubTypes: a new object after every change, so a document never sees one change under it.
        std::shared_ptr<const ScrubTypes> shared() const { return types_; }
        // A type's entries; nullptr when the set has none for it.
        const std::vector<ScrubTemplate>* entries(const std::string& type) const;

        // What reading the files and checking the entries found (docs/scrub-designer-plan.md 4.3). Errors: the entry (or type) is not used.
        // Warnings: a key two types of one typical chain (a stroke, a fill and a generator) give to one part, so the one later in the chain hides
        // the other.
        const std::vector<Problem>& problems() const { return problems_; }

    private:
        // What an override says of one entry: the fields it gives (by their file names) over the default's.
        struct EntryOverride {
            bool removed = false;
            ScrubTemplate fields;
            std::set<std::string> given;
        };
        struct TypeOverride {
            std::optional<std::vector<ScrubTemplate>> list;
            std::vector<std::pair<std::string, EntryOverride>> entries;   // by id, in the file's order
        };

        void rebuild();
        void check(const std::string& type, std::vector<ScrubTemplate>& entries, std::vector<Problem>& problems) const;
        void checkChains(const ScrubTypes& types, std::vector<Problem>& problems) const;

        const jitnodes::NodeRegistry& nodeTypes_;
        ScrubTypes defaults_;
        std::vector<std::string> defaultOrder_;   // the types in the file's order, for problems in a stable order
        std::map<std::string, TypeOverride> overrides_;
        std::vector<Problem> defaultProblems_;
        std::vector<Problem> overrideProblems_;
        std::shared_ptr<const ScrubTypes> types_ = std::make_shared<const ScrubTypes>();
        std::vector<Problem> problems_;
    };

}
