#include "curvy/services/ringdesignmodel.h"

#include <algorithm>
#include <set>
#include <utility>

namespace curvy {

    namespace {
        void outlineRing(const RingSet& rings, const RadialRing& ring, int depth, std::set<std::string>& listed, std::vector<RingOutlineRow>& rows) {
            if (listed.count(ring.id) != 0) {
                rows.push_back({std::string(), ring.id, depth, true});
                return;
            }
            listed.insert(ring.id);
            rows.push_back({std::string(), ring.id, depth, false});
            std::vector<std::string> opened;
            for (const RadialSlot& slot : ring.slots) {
                opened.push_back(slot.command);
            }
            opened.push_back(ring.hubCommand);
            for (const std::string& command : opened) {
                const RadialRing* sub = command.rfind("ring.", 0) == 0 ? rings.find(command) : nullptr;
                if (sub != nullptr && listed.count(sub->id) == 0) {
                    outlineRing(rings, *sub, depth + 1, listed, rows);
                }
            }
        }
    }

    std::vector<RingOutlineRow> ringOutline(const RingSet& rings) {
        std::vector<RingOutlineRow> rows;
        std::set<std::string> listed;
        for (const std::string& context : RingSet::contexts()) {
            const RadialRing* ring = rings.ringFor(context);
            if (ring == nullptr) {
                continue;
            }
            rows.push_back({context, std::string(), 0, false});
            outlineRing(rings, *ring, 0, listed, rows);
        }
        bool heading = false;
        for (const RadialRing& ring : rings.rings()) {
            if (listed.count(ring.id) != 0) {
                continue;
            }
            if (!heading) {
                rows.push_back({"nothing opens these", std::string(), 0, false});
                heading = true;
            }
            outlineRing(rings, ring, 0, listed, rows);
        }
        return rows;
    }

    void RingDesignModel::assign(const RingDesignModel& other) {
        draft_ = other.draft_;
        saved_ = other.saved_;
        ring_ = other.ring_;
        slot_ = other.slot_;
        shownCount_ = other.shownCount_;
        undo_ = other.undo_;
        redo_ = other.redo_;
        changed();
    }

    void RingDesignModel::changed() {
        onChanged(*this);
    }

    void RingDesignModel::start(const RingSet& rings) {
        draft_ = rings;
        saved_ = draft_.overridesToText();
        undo_.clear();
        redo_.clear();
        shownCount_ = 0;
        if (draft_.find(ring_) == nullptr) {
            ring_ = draft_.rings().empty() ? std::string() : draft_.rings().front().id;
            slot_ = hub;
        }
        changed();
    }

    void RingDesignModel::selectRing(const std::string& id) {
        if (id == ring_ || draft_.find(id) == nullptr) {
            return;
        }
        ring_ = id;
        slot_ = hub;
        shownCount_ = 0;
        changed();
    }

    void RingDesignModel::selectSlot(int index) {
        const RadialRing* picked = ring();
        if (picked == nullptr || index == slot_ || index < nothing || index >= RingSet::maxSlots) {
            return;
        }
        slot_ = index;
        changed();
    }

    const RadialSlot* RingDesignModel::slot() const {
        const RadialRing* picked = ring();
        return picked != nullptr && slot_ >= 0 && slot_ < int(picked->slots.size()) ? &picked->slots[std::size_t(slot_)] : nullptr;
    }

    template <typename Edit> std::string RingDesignModel::edit(Edit&& change) {
        RingSet before = draft_;
        const std::string ring = ring_;
        const int slot = slot_;
        const std::string error = change();
        if (!error.empty()) {
            draft_ = std::move(before);
            ring_ = ring;
            slot_ = slot;
            return error;
        }
        undo_.push_back({std::move(before), ring, slot});
        redo_.clear();
        if (ring_ != ring) {
            shownCount_ = 0;
        }
        changed();
        return std::string();
    }

    std::string RingDesignModel::setSlot(int index, const RadialSlot& slot) {
        return edit([this, index, &slot] { return draft_.setSlot(ring_, index, slot); });
    }

    std::string RingDesignModel::putCommand(int index, const std::string& command, const std::string& label) {
        const RadialRing* picked = ring();
        if (picked == nullptr) {
            return "pick a ring first";
        }
        RadialSlot slot;
        if (index >= 0 && index < int(picked->slots.size())) {
            slot.key = picked->slots[std::size_t(index)].key;
        }
        slot.label = label;
        slot.command = command;
        return edit([this, index, &slot] {
            const std::string error = draft_.setSlot(ring_, index, slot);
            if (error.empty()) {
                slot_ = index;
            }
            return error;
        });
    }

    std::string RingDesignModel::moveSlot(int from, int to) {
        const RadialRing* picked = ring();
        if (picked == nullptr) {
            return "pick a ring first";
        }
        const int count = int(shownRing().slots.size());
        if (from < 0 || from >= count || to < 0 || to >= RingSet::maxSlots) {
            return "there is no slot " + std::to_string(from < 0 || from >= count ? from : to);
        }
        if (from == to) {
            return std::string();
        }
        const RadialRing shown = shownRing();
        const RadialSlot moved = shown.slots[std::size_t(from)];
        const RadialSlot other = to < count ? shown.slots[std::size_t(to)] : RadialSlot();
        return edit([this, from, to, &moved, &other] {
            std::string error = draft_.setSlot(ring_, from, RadialSlot());
            if (error.empty()) {
                error = draft_.setSlot(ring_, to, moved);
            }
            if (error.empty()) {
                error = draft_.setSlot(ring_, from, other);
            }
            if (error.empty()) {
                slot_ = to;
            }
            return error;
        });
    }

    std::string RingDesignModel::addSlot() {
        const RadialRing* picked = ring();
        if (picked == nullptr) {
            return "pick a ring first";
        }
        const int count = int(shownRing().slots.size());
        if (count >= RingSet::maxSlots) {
            return "a ring has at most " + std::to_string(RingSet::maxSlots) + " slots";
        }
        // The draft drops a gap past the last slot, so the new one is only shown until a command is put in it.
        shownCount_ = count + 1;
        slot_ = count;
        changed();
        return std::string();
    }

    RadialRing RingDesignModel::shownRing() const {
        const RadialRing* picked = ring();
        if (picked == nullptr) {
            return RadialRing();
        }
        RadialRing shown = *picked;
        if (int(shown.slots.size()) < shownCount_) {
            shown.slots.resize(std::size_t(shownCount_));
        }
        return shown;
    }

    std::string RingDesignModel::setHub(const std::optional<std::string>& title, const std::optional<std::string>& caption,
                                        const std::optional<std::string>& command) {
        return edit([this, &title, &caption, &command] { return draft_.setRing(ring_, title, caption, command); });
    }

    std::string RingDesignModel::resetRing() {
        if (ring() == nullptr) {
            return "pick a ring first";
        }
        if (!draft_.isOverridden(ring_)) {
            return std::string();
        }
        return edit([this] {
            draft_.reset(ring_);
            return std::string();
        });
    }

    std::string RingDesignModel::freeId(const std::string& base) const {
        const std::string stem = base.rfind("ring.", 0) == 0 ? base : "ring." + base;
        if (draft_.find(stem) == nullptr && draft_.findDefault(stem) == nullptr) {
            return stem;
        }
        for (int n = 2;; ++n) {
            const std::string id = stem + std::to_string(n);
            if (draft_.find(id) == nullptr && draft_.findDefault(id) == nullptr) {
                return id;
            }
        }
    }

    std::string RingDesignModel::newRing(const std::string& id, const std::string& title) {
        RadialRing ring;
        ring.id = id;
        ring.title = title;
        return edit([this, &ring] {
            const std::string error = draft_.addRing(ring);
            if (error.empty()) {
                ring_ = ring.id;
                slot_ = hub;
            }
            return error;
        });
    }

    std::string RingDesignModel::duplicateRing(const std::string& id) {
        const RadialRing* picked = ring();
        if (picked == nullptr) {
            return "pick a ring first";
        }
        RadialRing copy = *picked;
        copy.id = id;
        copy.openAtParent = false;
        copy.bottomSlot = -1;
        return edit([this, &copy] {
            const std::string error = draft_.addRing(copy);
            if (error.empty()) {
                ring_ = copy.id;
                slot_ = hub;
            }
            return error;
        });
    }

    std::string RingDesignModel::deleteRing() {
        if (!draft_.isUserRing(ring_)) {
            return ring() == nullptr ? "pick a ring first" : "only a ring of your own can be deleted; reset a shipped one instead";
        }
        return edit([this] {
            const std::string error = draft_.removeRing(ring_);
            if (error.empty()) {
                ring_ = draft_.rings().empty() ? std::string() : draft_.rings().front().id;
                slot_ = hub;
            }
            return error;
        });
    }

    std::string RingDesignModel::setContext(const std::string& context, const std::string& ring) {
        return edit([this, &context, &ring] { return draft_.setContext(context, ring); });
    }

    std::string RingDesignModel::resetContext(const std::string& context) {
        const std::vector<std::string>& known = RingSet::contexts();
        if (std::find(known.begin(), known.end(), context) == known.end()) {
            return "'" + context + "' is not a context openRing knows";
        }
        const RingSet before = draft_;
        draft_.resetContext(context);
        if (draft_.contextRings() == before.contextRings()) {
            return std::string();
        }
        draft_ = before;
        return edit([this, &context] {
            draft_.resetContext(context);
            return std::string();
        });
    }

    void RingDesignModel::undo() {
        if (undo_.empty()) {
            return;
        }
        redo_.push_back({draft_, ring_, slot_});
        Step step = std::move(undo_.back());
        undo_.pop_back();
        draft_ = std::move(step.rings);
        ring_ = step.ring;
        slot_ = step.slot;
        shownCount_ = 0;
        changed();
    }

    void RingDesignModel::redo() {
        if (redo_.empty()) {
            return;
        }
        undo_.push_back({draft_, ring_, slot_});
        Step step = std::move(redo_.back());
        redo_.pop_back();
        draft_ = std::move(step.rings);
        ring_ = step.ring;
        slot_ = step.slot;
        shownCount_ = 0;
        changed();
    }

}
