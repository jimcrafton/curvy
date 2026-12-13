#pragma once

#include "curvy/services/scrubset.h"

#include <newui/models.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace jitnodes {
    class NodeRegistry;
}

namespace curvy {

    // A heading of the scrub designer's type list and the node types under it.
    struct ScrubTypeGroup {
        std::string title;
        std::vector<std::string> types;
    };

    // The node types by group (docs/scrub-designer-plan.md, stage 3): Looks (fill and stroke), Shapes, Transforms and deformers. The types the
    // set has entries for (an entry without a key counts); with `all`, every type of the three groups with something to scrub. A type outside
    // the groups is listed under Other only when it has entries.
    std::vector<ScrubTypeGroup> scrubTypeGroups(const ScrubSet& set, bool all);

    // What the scrub designer edits: a draft of the scrub set (a ScrubSet copy), the type and entry picked in it, and the draft's own undo
    // history. Nothing reaches the live set until the owner takes draft() (Save). Every change fires onChanged. Each edit returns "" when done,
    // else why not (and changes nothing). Not copyable (copying would copy the subscribers); assign() copies the state.
    // @reflect ignore=true
    class ScrubDesignModel : public newui::Model {
    public:
        // The fields resetField puts back; "rate" is the rate and the scale, "unit" the unit and the digits.
        static constexpr const char* fields[] = {"key", "name", "part", "range", "rate", "unit", "snaps"};

        explicit ScrubDesignModel(const jitnodes::NodeRegistry& nodeTypes);
        ScrubDesignModel(const ScrubDesignModel&) = delete;
        ScrubDesignModel& operator=(const ScrubDesignModel&) = delete;

        void assign(const ScrubDesignModel& other);

        // Starts over from `scrubs` (the live set): no history, nothing unsaved. The type picked stays when the set still knows it.
        void start(const ScrubSet& scrubs);
        const ScrubSet& draft() const { return draft_; }
        // The draft went live: nothing is unsaved now.
        void markSaved();
        bool unsaved() const { return draft_.overridesToText() != saved_; }

        const std::string& type() const { return type_; }
        void pickType(const std::string& type);
        // The entry picked in the type's list, or -1.
        int picked() const { return picked_; }
        void pick(int index);
        // The picked type's entries in chip order.
        const std::vector<ScrubTemplate>& entries() const;
        const ScrubTemplate* entry() const;
        // The picked entry as shipped; nullopt for one the user added.
        std::optional<ScrubTemplate> shippedEntry() const;
        // Whether the picked entry's field (one of `fields`) differs from the shipped one's.
        bool isChanged(const std::string& field) const;

        // Edits of the picked type.
        // Changes the picked entry.
        std::string change(const std::function<void(ScrubTemplate&)>& edit);
        // Adds an entry for `id` (ScrubSet::availableIds) at the end, with a key the type does not use yet, and picks it.
        std::string addEntry(const std::string& id);
        std::string removeEntry();
        // Moves an entry to index `to` (its index once moved); the moved entry is picked.
        std::string moveEntry(int from, int to);
        // Takes the picked entry's key away, or gives it back (its shipped key, else a free one).
        std::string toggleKey();
        // Puts a field of the picked entry back as shipped (left out, for an entry the user added).
        std::string resetField(const std::string& field);
        std::string resetEntry();
        std::string resetType();

        bool canUndo() const { return !undo_.empty(); }
        bool canRedo() const { return !redo_.empty(); }
        void undo();
        void redo();

    private:
        struct Step {
            ScrubSet scrubs;
            std::string type;
            int picked = -1;
        };

        // Runs `change` on the picked type's entries and stores them (one undo step) when the draft takes them; `picked` is picked then.
        std::string editEntries(const std::function<std::string(std::vector<ScrubTemplate>&)>& change, const std::function<int(int)>& picked);
        // A capital letter or digit the type's entries do not use: the first letter of `name` when free.
        char freeKey(const std::string& name) const;
        void changed();

        ScrubSet draft_;
        std::string saved_;
        std::string type_;
        int picked_ = -1;
        std::vector<Step> undo_;
        std::vector<Step> redo_;
    };

}
