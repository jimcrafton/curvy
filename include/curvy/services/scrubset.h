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

        // A type's entries as shipped (the defaults, checked); nullptr when the file has none for it.
        const std::vector<ScrubTemplate>* defaultEntries(const std::string& type) const;

        // Editing the overrides (the user's scrubs.json5). `id` is ScrubTemplate::id: the parameter, or "<group>_<channel>".
        // setEntry changes the fields named in `given` (key, name, low, high, rate, scale, unit, digits, snaps, part) and adds the entry when
        // the type has none with that id; the other fields stay as the defaults say, so a later change to the defaults shows through. It
        // returns why it refused, and changes nothing then: an unknown type, a bad id, a key that is not a capital letter or digit, or an edit
        // that would make the type's entries an error (a key another entry has, low above high, a rate of zero or less, ...).
        std::string setEntry(const std::string& type, const std::string& id, const ScrubTemplate& fields, const std::set<std::string>& given);
        // Takes an entry away from its type; why not, when the type has no entry with that id.
        std::string removeEntry(const std::string& type, const std::string& id);
        // Puts one entry back as shipped (one the defaults lack goes away).
        void resetEntry(const std::string& type, const std::string& id);
        void resetType(const std::string& type);
        void resetAll();
        bool isOverridden(const std::string& type) const;
        bool isOverridden(const std::string& type, const std::string& id) const;
        // Makes `entries` the type's entries (the designer's edit: any order, entries added or removed, fields set or left out). Stored as
        // the smallest override: none when they are the shipped ones; changes by id when the shipped entries keep their order, added ones come
        // last and no field the shipped entry sets is left out; else the whole list. Refuses, changing nothing, as setEntry does.
        std::string setTypeEntries(const std::string& type, const std::vector<ScrubTemplate>& entries);
        // The ids an entry of the type could still name: its float parameters (a kind:color group's r, g and b not on their own) and each
        // kind:color group's hue, saturation and brightness, without those the type's entries use. Empty for an unknown type.
        std::vector<std::string> availableIds(const std::string& type) const;
        // The types of another kind in a shape's chain (a stroke, a fill, a generator) that put `key` on a part an entry of `type` with that
        // key would show on: in one chain the one later hides the other.
        std::vector<std::string> chainTypesUsing(const std::string& type, char key) const;
        const jitnodes::NodeRegistry& nodeTypes() const { return *nodeTypes_; }
        // The entries in use, every type's, as a shipped file (Resources/scrubs.json5's shape; what Save as default writes).
        std::string toText() const;

        // What reading the files and checking the entries found (docs/scrub-designer-plan.md 4.3). Errors: the entry (or type) is not used.
        // Warnings: a key two types of one typical chain (a stroke, a fill and a generator) give to one part, so the one later in the chain hides
        // the other.
        const std::vector<Problem>& problems() const { return problems_; }
        // What reading the user's file (or an imported one) skipped: entries that are not objects, bad fields, a type that is neither a list
        // nor entries by id.
        const std::vector<Problem>& overrideProblems() const { return overrideProblems_; }

        // One node type the overrides change (the Settings page's list): the type, a short summary ("1 entry changed, 1 added") and the detail
        // ("curvyStroke: width key W becomes K; added miter (M)").
        struct Difference {
            std::string type;
            std::string summary;
            std::string detail;
        };
        std::vector<Difference> differences() const;
        // A scrub file in and out (the overrides only, the user's scrubs.json5 shape). Each returns why it failed, or "". An import replaces
        // the overrides; what it skipped is in overrideProblems().
        std::string importOverrides(const std::string& path);
        std::string exportOverrides(const std::string& path) const;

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
        std::vector<std::string> errorsOf(const std::string& type) const;
        void check(const std::string& type, std::vector<ScrubTemplate>& entries, std::vector<Problem>& problems) const;
        void checkChains(const ScrubTypes& types, std::vector<Problem>& problems) const;

        const jitnodes::NodeRegistry* nodeTypes_ = nullptr;   // a pointer, so a set can be assigned (the designer's draft)
        ScrubTypes defaults_;
        std::vector<std::string> defaultOrder_;   // the types in the file's order, for problems in a stable order
        std::map<std::string, TypeOverride> overrides_;
        std::vector<Problem> defaultProblems_;
        std::vector<Problem> overrideProblems_;
        std::shared_ptr<const ScrubTypes> types_ = std::make_shared<const ScrubTypes>();
        std::vector<Problem> problems_;
    };

}
