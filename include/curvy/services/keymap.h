#pragma once

#include "curvy/services/commandregistry.h"

#include <newui/action.h>
#include <newui/actioncontext.h>

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // Which keys run which commands: the registry's default bindings plus the user's overrides. Only the overrides are saved (keymap.json5 next to
    // settings.json5), so a default changed in a new version reaches everyone who did not touch that command. Plain values, so the Python module and
    // the Keyboard settings page use it the same way (docs/actions-plan.md).
    // An override replaces the defaults of one command in one context: Redo's default has two keys, setting one key in "global" leaves one key.
    // @reflect ignore=true
    class KeyMap {
    public:
        // A key combination (a key and its modifiers, pressed together), or a key sequence: two key combinations pressed one after the
        // other ("Ctrl+K, Ctrl+C"). secondKey is 0 for a key combination.
        struct Key {
            std::uint32_t key = 0;
            std::uint32_t mask = 0;
            std::uint32_t secondKey = 0;
            std::uint32_t secondMask = 0;
            bool isSequence() const { return secondKey != 0; }
            bool operator==(const Key& other) const {
                return key == other.key && mask == other.mask && secondKey == other.secondKey && secondMask == other.secondMask;
            }
        };

        struct Binding {
            std::string command;
            std::string context;
            Key key;
        };

        struct Conflict {
            Binding first;
            Binding second;
            // The contexts differ, so the deeper one simply wins where both are active (Ctrl+Z in textInput over global): not a mistake by
            // itself, though the page can mention it. Same context is a real clash: the first registered command wins.
            bool shadows = false;
        };

        // "Ctrl+Shift+Z", "Tab", "F5", "[": modifiers in any order and case, then one key. A key sequence is two of those after each other,
        // "Ctrl+K, Ctrl+C". False for anything else, including keys that cannot be assigned (see isReserved), a modifier with no key and more
        // than two key combinations.
        static bool parseKey(const std::string& text, Key& out);
        // The canonical spelling parseKey accepts: Ctrl, Alt, Shift in that order, then the key; a key sequence's two keys joined by ", ".
        // Empty for a key with no name.
        static std::string formatKey(const Key& key);
        // Esc and Space belong to the rings and the pan, and a modifier alone is not a shortcut. Either key of a key sequence counts.
        static bool isReserved(const Key& key);

        // Two keys of the same kind that are equal, or a key combination and a key sequence that starts with it.
        static bool clashes(const Key& a, const Key& b);

        // Whether a key may be bound in a context. In "global" and "textInput" a key needs Ctrl or Alt (or is an F key): a bare letter, digit,
        // arrow or Delete would fire while the user types in a field. Only the first key of a key sequence is checked: the second one is read
        // after the first, so a bare letter is fine there.
        static bool allowedIn(const std::string& context, const Key& key);

        // The contexts a key can belong to, outermost first.
        static const std::vector<std::string>& contexts();

        static std::string defaultPath();

        // Takes the defaults from the registry (a command's Entry::bindings); overrides for commands it does not have wait aside (see addDefaults).
        void setDefaults(const CommandRegistry& registry);

        // Adds (or refreshes) one command that was registered after setDefaults, a script's; an override the key file held for it takes effect.
        void addDefaults(const CommandRegistry::Entry& entry);

        // Forgets a command that was removed from the registry. What the user set for it waits aside, like an override for a command that is not
        // registered yet, so registering it again brings their keys back.
        void removeDefaults(const std::string& command);

        // The effective bindings: the defaults of every (command, context) the user did not override, then the overrides.
        std::vector<Binding> bindings() const;
        std::vector<Binding> bindingsFor(const std::string& command) const;
        std::vector<Key> keysFor(const std::string& command, const std::string& context) const;

        // Replaces the keys of one command in one context. An empty list unbinds it there. False (and nothing changes) when a key is reserved
        // or unnamed, is not allowedIn the context, or the command is not known.
        bool setKeys(const std::string& command, const std::string& context, const std::vector<Key>& keys);
        // Back to the defaults: one command, or everything.
        void reset(const std::string& command);
        void resetAll();
        bool isOverridden(const std::string& command) const;

        // Pairs of bindings with the same key whose contexts can be active at the same time (one is the other or its ancestor). A key
        // combination that is also the first key of a key sequence counts too: the key combination wins, so the sequence could never start.
        std::vector<Conflict> conflicts(const newui::ActionContextTree& tree) const;

        // Gives an Action the effective bindings of its command; the Action's hotkey is left alone.
        void applyTo(newui::Action& action, const std::string& command) const;

        // The overrides as json5: { bindings: [ { command: "edit.redo", context: "global", keys: ["Ctrl+Y"] } ] }. fromText skips what it cannot use (unknown commands, unparsable or
        // reserved keys, wrong types) so a hand-edited or newer file still loads; it replaces the current overrides.
        std::string toText() const;
        void fromText(const std::string& text);
        void load(const std::string& path);
        bool save(const std::string& path) const;

    private:
        using Slot = std::pair<std::string, std::string>;   // command, context
        std::map<Slot, std::vector<Key>> defaults_;
        std::map<Slot, std::vector<Key>> overrides_;
        std::map<Slot, std::vector<Key>> pending_;   // overrides of commands the registry does not have yet; kept so saving does not lose them
        std::vector<std::string> order_;   // commands in registry order, for stable output
    };

}
