#pragma once

#include "curvy/services/commandregistry.h"

#include <map>
#include <string>
#include <vector>

namespace curvy {

    // @reflect ignore=true
    struct RadialSlot {
        std::string label;
        std::string key;              // shown on the slot and picked with the same key while the ring is open
        std::string command;          // empty: an empty position, drawn as nothing, so removing a slot moves no other slot
        std::string optionsCommand;   // when set the slot carries an option box at its outer end; tapping the box (or Shift + the key) runs this instead
        std::string shortcut;         // the command's key from the key map ("Ctrl+Z"), shown under the slot while the pointer is on it; filled in by showRing
        bool isGap() const { return command.empty(); }
    };

    // @reflect ignore=true
    struct RadialRing {
        std::string id;        // also the command that opens it ("ring.create")
        std::string title;     // the hub's name; a "{token}" in it is filled in by whoever opens the ring
        std::string caption;   // under the hub's "...": what tapping the hub opens
        std::string hubCommand;
        std::vector<RadialSlot> slots;
        int bottomSlot = -1;          // turns the ring so this slot sits at the bottom; -1 leaves slot 0 at the top
        bool openAtParent = false;    // opens where the ring that opened it opened (the timeline's sub-rings), not at the pointer
        // The ring's turn as a fraction of a full circle, for radiallayout.
        double phase() const { return bottomSlot >= 0 && !slots.empty() ? 0.5 - double(bottomSlot) / double(slots.size()) : 0.0; }
    };

    // Every ring menu as data (docs/ring-menu-designer-plan.md), read from Resources/rings.json5: the rings, their slots, and which ring each
    // context of RingsController::openRing opens. Plain values, so the Python module and a designer can read and edit it.
    // @reflect ignore=true
    class RingSet {
    public:
        struct Problem {
            std::string ring;   // the ring's id, or "" for the file or the contexts
            std::string message;
            bool warning = false;
        };

        static constexpr int maxSlots = 12;

        // The context names openRing knows, in the order it checks them.
        static const std::vector<std::string>& contexts();

        // Replaces the set with what `text` holds. What it cannot use is skipped or cleared (a repeated or malformed key, slots past maxSlots,
        // an unknown context, a ring with no id) and listed in problems(); the rest of the ring stays.
        void fromText(const std::string& text);
        // False when the file cannot be read; the set is left empty and problems() says so.
        bool load(const std::string& path);

        const std::vector<RadialRing>& rings() const { return rings_; }
        const RadialRing* find(const std::string& id) const;
        // The ring a context opens; nullptr when the context names none.
        const RadialRing* ringFor(const std::string& context) const;
        // The command of the slot of ring `id` picked with `key`; "" for none.
        std::string commandForKey(const std::string& id, const std::string& key) const;

        // What reading the text found.
        const std::vector<Problem>& problems() const { return problems_; }
        // What the rings ask of the commands: an unknown command in a slot, option box or hub (a ring.* one naming no ring says so), a
        // ring that no context and no other ring reaches, and (a warning) a ring whose every slot is unknown or planned.
        std::vector<Problem> check(const CommandRegistry& registry) const;

    private:
        std::vector<RadialRing> rings_;
        std::map<std::string, std::string> contexts_;   // context name -> ring id
        std::vector<Problem> problems_;
    };

}
