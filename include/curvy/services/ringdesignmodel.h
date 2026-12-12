#pragma once

#include "curvy/services/ringset.h"

#include <newui/models.h>

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // One row of the designer's ring list: a heading (a context, or "nothing opens these"), or a ring at a depth below the ring whose slot or
    // hub opens it. A ring already listed under an earlier context is listed again with `again` set, and its sub-rings are not.
    struct RingOutlineRow {
        std::string heading;   // set for a heading row
        std::string ring;      // set for a ring row
        int depth = 0;
        bool again = false;
    };

    // The rings by the context that opens them, in RingSet::contexts() order, each followed depth-first by the rings its slots and hub open,
    // then the rings nothing opens under "nothing opens these".
    std::vector<RingOutlineRow> ringOutline(const RingSet& rings);

    // What the ring designer edits: a draft of the ring menus (a RingSet copy), the ring and slot picked in it, and the draft's own undo
    // history. Nothing reaches the live rings until the owner takes draft() (Save). Every change fires onChanged. Each edit returns "" when
    // done, else why not (and changes nothing). Not copyable (copying would copy the subscribers); assign() copies the state.
    // @reflect ignore=true
    class RingDesignModel : public newui::Model {
    public:
        static constexpr int hub = -1;      // selectedSlot() for the hub
        static constexpr int nothing = -2;  // no slot and no hub

        RingDesignModel() = default;
        RingDesignModel(const RingDesignModel&) = delete;
        RingDesignModel& operator=(const RingDesignModel&) = delete;

        void assign(const RingDesignModel& other);

        // Starts over from `rings` (the live set): no history, nothing unsaved. The ring picked stays when the set still has it.
        void start(const RingSet& rings);
        const RingSet& draft() const { return draft_; }
        // The draft went live: nothing is unsaved now.
        void markSaved() { saved_ = draft_.overridesToText(); changed(); }
        bool unsaved() const { return draft_.overridesToText() != saved_; }

        const std::string& selectedRing() const { return ring_; }
        const RadialRing* ring() const { return draft_.find(ring_); }
        void selectRing(const std::string& id);
        int selectedSlot() const { return slot_; }
        void selectSlot(int index);
        // The slot picked, or nullptr (the hub, nothing, or past the ring's slots).
        const RadialSlot* slot() const;

        // Edits of the ring picked.
        std::string setSlot(int index, const RadialSlot& slot);
        // Puts `command` in slot `index` with `label`, keeping the slot's key (or giving it none when it has none).
        std::string putCommand(int index, const std::string& command, const std::string& label);
        // Swaps two slots (a gap moves like a slot); a key goes with its slot.
        std::string moveSlot(int from, int to);
        // A gap after the last slot, picked. It is only shown (shownRing) until a command is put in it.
        std::string addSlot();
        // The picked ring as the designer draws it: with the gaps addSlot added.
        RadialRing shownRing() const;
        std::string setHub(const std::optional<std::string>& title, const std::optional<std::string>& caption, const std::optional<std::string>& command);
        // The picked ring as shipped (or, for one of your own, nothing changes).
        std::string resetRing();

        // Rings of your own: a new empty one, a copy of the picked one, or the picked one removed. The new one is picked.
        std::string newRing(const std::string& id, const std::string& title);
        std::string duplicateRing(const std::string& id);
        std::string deleteRing();
        // A ring id ("ring.mine2") no ring has yet, starting from `base`.
        std::string freeId(const std::string& base) const;

        std::string setContext(const std::string& context, const std::string& ring);
        // The context opens its shipped ring again.
        std::string resetContext(const std::string& context);

        bool canUndo() const { return !undo_.empty(); }
        bool canRedo() const { return !redo_.empty(); }
        void undo();
        void redo();

    private:
        struct Step {
            RingSet rings;
            std::string ring;
            int slot = nothing;
        };

        // Runs `edit` on a copy of the draft; keeps it (one undo step) when it returns "".
        template <typename Edit> std::string edit(Edit&& change);
        void changed();

        RingSet draft_;
        std::string saved_;
        std::string ring_;
        int slot_ = nothing;
        int shownCount_ = 0;   // slots shown for the picked ring, the gaps addSlot added included
        std::vector<Step> undo_;
        std::vector<Step> redo_;
    };

}
