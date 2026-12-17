#pragma once

#include "curvy/services/commandregistry.h"

#include <functional>
#include <map>
#include <optional>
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
        bool checked = false;         // the command is a switch that is on; filled in by showRing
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
        // Slots made by the editor each time the ring opens, after the file's: "assets" (GD-15) lists the recent installed assets. "" for none.
        std::string dynamic;
        // The ring's turn as a fraction of a full circle, for radiallayout.
        double phase() const { return bottomSlot >= 0 && !slots.empty() ? 0.5 - double(bottomSlot) / double(slots.size()) : 0.0; }
    };

    // Every ring menu as data (docs/ring-menu-designer-plan.md): the defaults read from Resources/rings.json5 (the rings, their slots, and
    // which ring each context of RingsController::openRing opens) and the user's overrides on top. Only the overrides are saved (rings.json5
    // next to settings.json5), so a default changed in a new version reaches every slot the user did not touch. Plain values, so the Python
    // module and a designer can read and edit it.
    // @reflect ignore=true
    class RingSet {
    public:
        struct Problem {
            std::string ring;   // the ring's id, or "" for the file or the contexts
            std::string message;
            bool warning = false;
        };

        // What the user changed in one ring: its title, caption or hub, and single slots by position (a slot with no command is a gap).
        struct Override {
            std::optional<std::string> title;
            std::optional<std::string> caption;
            std::optional<std::string> hub;
            std::map<int, RadialSlot> slots;
            bool empty() const { return !title && !caption && !hub && slots.empty(); }
        };

        static constexpr int maxSlots = 12;

        // The context names openRing knows, in the order it checks them.
        static const std::vector<std::string>& contexts();

        // Replaces the defaults with what `text` holds; the overrides stay and are applied again. What it cannot use is skipped or cleared (a
        // repeated or malformed key, slots past maxSlots, an unknown context, a ring with no id) and listed in problems(); the rest of the ring stays.
        void fromText(const std::string& text);
        // False when the file cannot be read; the defaults are left empty and problems() says so.
        bool load(const std::string& path);

        // The effective rings: the defaults with the overrides applied.
        const std::vector<RadialRing>& rings() const { return rings_; }
        const RadialRing* find(const std::string& id) const;
        // The ring as the defaults file has it; nullptr when there is none.
        const RadialRing* findDefault(const std::string& id) const;
        // The ring a context opens; nullptr when the context names none.
        const RadialRing* ringFor(const std::string& context) const;
        // Context name -> the ring it opens, overrides applied.
        const std::map<std::string, std::string>& contextRings() const { return contexts_; }
        // The command of the slot of ring `id` picked with `key`; "" for none.
        std::string commandForKey(const std::string& id, const std::string& key) const;

        // Each returns "" when done, else why not, and changes nothing then. Setting what the default already holds drops the override.
        // A slot at `index` past the ring's last adds slots (gaps fill in between); a slot with no command makes a gap.
        std::string setSlot(const std::string& ring, int index, const RadialSlot& slot);
        // Fields left nullopt are left as they are.
        std::string setRing(const std::string& ring, const std::optional<std::string>& title, const std::optional<std::string>& caption,
                            const std::optional<std::string>& hub);
        std::string setContext(const std::string& context, const std::string& ring);
        // Back to the defaults: one ring, one context, or everything (everything also removes the user's own rings).
        void reset(const std::string& ring);
        void resetContext(const std::string& context);
        void resetAll();
        bool isOverridden(const std::string& ring) const;
        bool hasOverrides() const { return !overrides_.empty() || !contextOverrides_.empty() || !userRings_.empty(); }

        // The rings in use as a shipped ring file (what fromText reads), the user's own rings left out: Save as default in a developer build.
        std::string toText() const;

        // The user's own rings: kept whole in the override file (`userRings`), edited with setSlot and setRing like any other. addRing refuses
        // an id that is not ring.* or is taken, more than maxSlots slots, and a bad or repeated key. removeRing takes only a user ring: slots
        // that opened it become gaps and a context that opened it goes back to its default.
        std::string addRing(const RadialRing& ring);
        std::string removeRing(const std::string& id);
        bool isUserRing(const std::string& id) const;

        // Command -> where the rings use it ("ring.create slot 3", "ring.create slot 3 options", "ring.view hub").
        std::map<std::string, std::vector<std::string>> uses() const;
        struct Coverage {
            std::vector<std::string> unreached;                           // built commands no ring and no key reach (ring.* ones left out)
            std::map<std::string, std::vector<std::string>> several;      // commands more than one place uses
            std::vector<std::string> plannedInRings;                      // planned commands a ring shows
        };
        // `hasKey` says whether the key map gives a command a key.
        Coverage coverage(const CommandRegistry& registry, const std::function<bool(const std::string&)>& hasKey) const;

        // The overrides as json5: { version: 1, contexts: { page: "ring.document" }, rings: [ { id: "ring.create", title: "Make",
        // slots: [ { index: 2, label: "Arc", key: "A", command: "tool.arc" }, { index: 5 } ] } ], userRings: [ whole rings, as the shipped file
        // has them ] }. overridesFromText replaces the overrides
        // and skips what it cannot use (listed in problems()); an override for a ring or context the defaults lack is kept, so saving keeps it.
        std::string overridesToText() const;
        void overridesFromText(const std::string& text);
        // A missing file means no overrides.
        void loadOverrides(const std::string& path);
        bool saveOverrides(const std::string& path) const;
        // A ring file moved by hand (Settings > Rings, rings.import / rings.export): the overrides and the user's rings, in the override file's
        // shape. Import replaces the overrides with the file's; it returns "" when done, else why not (the file cannot be read or is not a json5
        // object), and changes nothing then; what it skipped is in problems(). Export writes the file even with no overrides.
        std::string importOverrides(const std::string& path);
        std::string exportOverrides(const std::string& path) const;

        // One thing that differs from the shipped rings: a ring with overrides, a ring of the user's own, a context that opens another ring.
        struct Difference {
            enum class Kind { Ring, UserRing, Context };
            Kind kind = Kind::Ring;
            std::string id;        // the ring's id, or the context's name
            std::string summary;   // one line: what and how much ("2 slots, the title")
            std::string detail;    // what changed, slot by slot
        };
        // In the order: rings changed, the user's rings, contexts; each by id.
        std::vector<Difference> differences() const;
        // Undoes one difference: a ring is reset, a user ring removed, a context reset. "" when done, else why not.
        std::string resetDifference(const Difference& difference);

        // What reading the files and applying the overrides found.
        const std::vector<Problem>& problems() const { return problems_; }
        // What the rings ask of the commands: an unknown command in a slot, option box or hub (a ring.* one naming no ring says so), a
        // ring that no context and no other ring reaches, and (a warning) a ring whose every slot is unknown or planned.
        std::vector<Problem> check(const CommandRegistry& registry) const;

    private:
        void rebuild();

        std::vector<RadialRing> defaults_;
        std::map<std::string, std::string> defaultContexts_;
        std::map<std::string, Override> overrides_;              // ring id -> what the user changed
        std::map<std::string, std::string> contextOverrides_;    // context name -> ring id
        std::vector<RadialRing> userRings_;
        std::vector<Problem> defaultProblems_;
        std::vector<Problem> overrideProblems_;

        std::vector<RadialRing> rings_;
        std::map<std::string, std::string> contexts_;   // context name -> ring id
        std::vector<Problem> problems_;
    };

    // The slots of a `dynamic: "assets"` ring (GD-15), after the ring's own: the assets in `recent` order first (the newest first), then the
    // rest by name, up to eleven in all, each "node.add.<name>" keyed by the first letter or digit of its name no other slot uses; then
    // "More..." (`moreCommand`). Room is what maxSlots leaves after the ring's own slots.
    void fillAssetSlots(RadialRing& ring, std::vector<std::string> assets, const std::vector<std::string>& recent, const std::string& moreCommand);

}
