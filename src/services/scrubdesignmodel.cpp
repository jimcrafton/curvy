#include "curvy/services/scrubdesignmodel.h"

#include "curvy/document/appearancenode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cctype>
#include <set>

namespace curvy {

    namespace {

        const std::vector<ScrubTemplate> noEntries;

        bool sameField(const ScrubTemplate& a, const ScrubTemplate& b, const std::string& field) {
            if (field == "key") {
                return a.key == b.key;
            }
            if (field == "name") {
                return a.name == b.name;
            }
            if (field == "part") {
                return a.part == b.part;
            }
            if (field == "range") {
                return a.hasRange == b.hasRange && (!a.hasRange || (a.low == b.low && a.high == b.high));
            }
            if (field == "rate") {
                return a.rate == b.rate && a.scale == b.scale;
            }
            if (field == "unit") {
                return a.unit == b.unit && a.digits == b.digits;
            }
            if (field == "snaps") {
                return a.snaps == b.snaps;
            }
            return true;
        }

        void copyField(ScrubTemplate& to, const ScrubTemplate& from, const std::string& field) {
            if (field == "key") {
                to.key = from.key;
            } else if (field == "name") {
                to.name = from.name;
            } else if (field == "part") {
                to.part = from.part;
            } else if (field == "range") {
                to.hasRange = from.hasRange;
                to.low = from.low;
                to.high = from.high;
            } else if (field == "rate") {
                to.rate = from.rate;
                to.scale = from.scale;
            } else if (field == "unit") {
                to.unit = from.unit;
                to.digits = from.digits;
            } else if (field == "snaps") {
                to.snaps = from.snaps;
            }
        }

        // An entry for an id of ScrubSet::availableIds: a parameter, or "<group>_<channel>" (the parameters come first, so a
        // parameter named like a channel is one).
        ScrubTemplate templateFor(const std::string& id, const jitnodes::NodeRegistry& nodeTypes, const std::string& type) {
            ScrubTemplate t;
            t.param = id;
            const std::vector<std::string> floats = nodeTypes.create(type)->floatNames();
            if (std::find(floats.begin(), floats.end(), id) != floats.end()) {
                return t;
            }
            const std::pair<const char*, ScrubEntry::Channel> channels[] = {
                {"_hue", ScrubEntry::Channel::Hue}, {"_saturation", ScrubEntry::Channel::Saturation}, {"_brightness", ScrubEntry::Channel::Brightness}};
            for (const auto& [suffix, channel] : channels) {
                const std::string end(suffix);
                if (id.size() > end.size() && id.compare(id.size() - end.size(), end.size(), end) == 0) {
                    t.param = id.substr(0, id.size() - end.size());
                    t.channel = channel;
                    return t;
                }
            }
            return t;
        }

    }

    std::vector<ScrubTypeGroup> scrubTypeGroups(const ScrubSet& set, bool all) {
        std::vector<ScrubTypeGroup> groups = {
            {"Looks", {"curvyFill", "curvyStroke"}},
            {"Shapes", {"rect", "ellipse", "polygon", "star", "circle", "line", "curvyText", "generate", "lattice", "lsystem", "scatter", "voronoi"}},
            {"Transforms and deformers",
             {"transform", "shapeTransform", "mirror", "twist", "warp", "wave", "noise", "offset", "smooth", "peak", "polar", "bevel", "subdivide",
              "resample", "ribbon", "calligraphy"}},
            {"Other", {}}};
        const jitnodes::NodeRegistry& nodeTypes = set.nodeTypes();
        const auto shown = [&set, all](const std::string& type) {
            const std::vector<ScrubTemplate>* entries = set.entries(type);
            if (entries != nullptr && !entries->empty()) {
                return true;
            }
            return all && !set.availableIds(type).empty();
        };
        std::set<std::string> grouped;
        for (ScrubTypeGroup& group : groups) {
            for (const std::string& type : group.types) {
                grouped.insert(type);
            }
            group.types.erase(std::remove_if(group.types.begin(), group.types.end(),
                                             [&](const std::string& type) { return !nodeTypes.has(type) || !shown(type); }),
                              group.types.end());
        }
        std::vector<std::string> others = nodeTypes.typeNames();
        std::sort(others.begin(), others.end());
        for (const std::string& type : others) {
            const std::vector<ScrubTemplate>* entries = set.entries(type);
            if (grouped.count(type) == 0 && entries != nullptr && !entries->empty()) {
                groups.back().types.push_back(type);   // the three groups only (owner, 2026-12-13); a type outside them with entries stays reachable
            }
        }
        groups.erase(std::remove_if(groups.begin(), groups.end(), [](const ScrubTypeGroup& g) { return g.types.empty(); }), groups.end());
        return groups;
    }

    ScrubDesignModel::ScrubDesignModel(const jitnodes::NodeRegistry& nodeTypes) : draft_(nodeTypes) {}

    void ScrubDesignModel::assign(const ScrubDesignModel& other) {
        draft_ = other.draft_;
        saved_ = other.saved_;
        type_ = other.type_;
        picked_ = other.picked_;
        undo_ = other.undo_;
        redo_ = other.redo_;
        changed();
    }

    void ScrubDesignModel::changed() {
        onChanged(*this);
    }

    void ScrubDesignModel::start(const ScrubSet& scrubs) {
        draft_ = scrubs;
        saved_ = draft_.overridesToText();
        undo_.clear();
        redo_.clear();
        if (type_.empty() || !draft_.nodeTypes().has(type_)) {
            type_ = draft_.entries(strokeNodeType) != nullptr ? std::string(strokeNodeType) : std::string();
            picked_ = entries().empty() ? -1 : 0;
        }
        if (picked_ >= int(entries().size())) {
            picked_ = entries().empty() ? -1 : 0;
        }
        changed();
    }

    void ScrubDesignModel::markSaved() {
        saved_ = draft_.overridesToText();
        changed();
    }

    void ScrubDesignModel::pickType(const std::string& type) {
        if (type == type_ || !draft_.nodeTypes().has(type)) {
            return;
        }
        type_ = type;
        picked_ = entries().empty() ? -1 : 0;
        changed();
    }

    void ScrubDesignModel::pick(int index) {
        const int clamped = index >= 0 && index < int(entries().size()) ? index : -1;
        if (clamped == picked_) {
            return;
        }
        picked_ = clamped;
        changed();
    }

    const std::vector<ScrubTemplate>& ScrubDesignModel::entries() const {
        const std::vector<ScrubTemplate>* list = draft_.entries(type_);
        return list != nullptr ? *list : noEntries;
    }

    const ScrubTemplate* ScrubDesignModel::entry() const {
        return picked_ >= 0 && picked_ < int(entries().size()) ? &entries()[std::size_t(picked_)] : nullptr;
    }

    std::optional<ScrubTemplate> ScrubDesignModel::shippedEntry() const {
        const ScrubTemplate* picked = entry();
        const std::vector<ScrubTemplate>* shipped = draft_.defaultEntries(type_);
        if (picked == nullptr || shipped == nullptr) {
            return std::nullopt;
        }
        const std::string id = picked->id();
        const auto found = std::find_if(shipped->begin(), shipped->end(), [&id](const ScrubTemplate& t) { return t.id() == id; });
        if (found == shipped->end()) {
            return std::nullopt;
        }
        return *found;
    }

    bool ScrubDesignModel::isChanged(const std::string& field) const {
        const ScrubTemplate* picked = entry();
        if (picked == nullptr) {
            return false;
        }
        const std::optional<ScrubTemplate> shipped = shippedEntry();
        ScrubTemplate base;
        if (shipped) {
            base = *shipped;
        } else {
            base.key = picked->key;   // an added entry's key is its own, not a change of one
        }
        return !sameField(*picked, base, field);
    }

    std::string ScrubDesignModel::editEntries(const std::function<std::string(std::vector<ScrubTemplate>&)>& change,
                                              const std::function<int(int)>& picked) {
        if (type_.empty()) {
            return "pick a node type first";
        }
        std::vector<ScrubTemplate> list = entries();
        const std::string why = change(list);
        if (!why.empty()) {
            return why;
        }
        ScrubSet before = draft_;
        const std::string error = draft_.setTypeEntries(type_, list);
        if (!error.empty()) {
            return error;
        }
        undo_.push_back({std::move(before), type_, picked_});
        redo_.clear();
        const int next = picked(picked_);
        picked_ = next >= 0 && next < int(entries().size()) ? next : (entries().empty() ? -1 : int(entries().size()) - 1);
        changed();
        return std::string();
    }

    std::string ScrubDesignModel::change(const std::function<void(ScrubTemplate&)>& edit) {
        const int at = picked_;
        return editEntries(
            [at, &edit](std::vector<ScrubTemplate>& list) {
                if (at < 0 || at >= int(list.size())) {
                    return std::string("pick an entry first");
                }
                edit(list[std::size_t(at)]);
                return std::string();
            },
            [](int picked) { return picked; });
    }

    char ScrubDesignModel::freeKey(const std::string& name) const {
        std::set<char> used;
        for (const ScrubTemplate& t : entries()) {
            used.insert(t.key);
        }
        for (const char c : name) {
            const char key = char(std::toupper(static_cast<unsigned char>(c)));
            if (std::isalpha(static_cast<unsigned char>(key)) && used.count(key) == 0) {
                return key;
            }
        }
        for (char key = 'A'; key <= 'Z'; ++key) {
            if (used.count(key) == 0) {
                return key;
            }
        }
        for (char key = '0'; key <= '9'; ++key) {
            if (used.count(key) == 0) {
                return key;
            }
        }
        return 0;
    }

    std::string ScrubDesignModel::addEntry(const std::string& id) {
        const std::vector<std::string> available = draft_.availableIds(type_);
        if (std::find(available.begin(), available.end(), id) == available.end()) {
            return "'" + id + "' is not something " + type_ + " can still scrub";
        }
        ScrubTemplate t = templateFor(id, draft_.nodeTypes(), type_);
        const std::string name = t.channel == ScrubEntry::Channel::Value ? t.param
                                 : t.channel == ScrubEntry::Channel::Hue ? "hue"
                                 : t.channel == ScrubEntry::Channel::Saturation ? "saturation"
                                                                                : "brightness";
        t.key = freeKey(name);
        return editEntries(
            [&t](std::vector<ScrubTemplate>& list) {
                list.push_back(t);
                return std::string();
            },
            [this](int) { return int(entries().size()) - 1; });
    }

    std::string ScrubDesignModel::removeEntry() {
        const int at = picked_;
        return editEntries(
            [at](std::vector<ScrubTemplate>& list) {
                if (at < 0 || at >= int(list.size())) {
                    return std::string("pick an entry first");
                }
                list.erase(list.begin() + at);
                return std::string();
            },
            [](int picked) { return picked; });
    }

    std::string ScrubDesignModel::moveEntry(int from, int to) {
        return editEntries(
            [from, to](std::vector<ScrubTemplate>& list) {
                if (from < 0 || from >= int(list.size()) || to < 0 || to >= int(list.size())) {
                    return std::string("there is no entry there");
                }
                if (from == to) {
                    return std::string("the entry is there already");
                }
                ScrubTemplate moved = list[std::size_t(from)];
                list.erase(list.begin() + from);
                list.insert(list.begin() + to, moved);
                return std::string();
            },
            [to](int) { return to; });
    }

    std::string ScrubDesignModel::toggleKey() {
        const ScrubTemplate* picked = entry();
        if (picked == nullptr) {
            return "pick an entry first";
        }
        char key = 0;
        if (picked->key == 0) {
            const std::optional<ScrubTemplate> shipped = shippedEntry();
            const char wanted = shipped ? shipped->key : 0;
            const bool taken = std::any_of(entries().begin(), entries().end(), [wanted](const ScrubTemplate& t) { return t.key == wanted; });
            key = wanted != 0 && !taken ? wanted : freeKey(picked->name.value_or(picked->param));
        }
        return change([key](ScrubTemplate& t) { t.key = key; });
    }

    std::string ScrubDesignModel::resetField(const std::string& field) {
        if (std::find(std::begin(fields), std::end(fields), field) == std::end(fields)) {
            return "there is no field '" + field + "'";
        }
        if (entry() == nullptr) {
            return "pick an entry first";
        }
        if (!isChanged(field)) {
            return "it is as shipped already";
        }
        const std::optional<ScrubTemplate> shipped = shippedEntry();
        ScrubTemplate from;
        if (shipped) {
            from = *shipped;
        } else {
            from.key = entry()->key;
        }
        return change([&from, &field](ScrubTemplate& t) { copyField(t, from, field); });
    }

    std::string ScrubDesignModel::resetEntry() {
        const ScrubTemplate* picked = entry();
        if (picked == nullptr) {
            return "pick an entry first";
        }
        const std::optional<ScrubTemplate> shipped = shippedEntry();
        if (!shipped) {
            return "it is one you added: remove it instead";
        }
        const ScrubTemplate back = *shipped;
        return change([&back](ScrubTemplate& t) { t = back; });
    }

    std::string ScrubDesignModel::resetType() {
        if (type_.empty()) {
            return "pick a node type first";
        }
        const std::vector<ScrubTemplate>* shipped = draft_.defaultEntries(type_);
        const std::vector<ScrubTemplate> back = shipped != nullptr ? *shipped : noEntries;
        if (!draft_.isOverridden(type_)) {
            return "it is as shipped already";
        }
        return editEntries(
            [&back](std::vector<ScrubTemplate>& list) {
                list = back;
                return std::string();
            },
            [](int picked) { return picked; });
    }

    void ScrubDesignModel::undo() {
        if (undo_.empty()) {
            return;
        }
        redo_.push_back({draft_, type_, picked_});
        Step step = std::move(undo_.back());
        undo_.pop_back();
        draft_ = std::move(step.scrubs);
        type_ = step.type;
        picked_ = step.picked;
        changed();
    }

    void ScrubDesignModel::redo() {
        if (redo_.empty()) {
            return;
        }
        undo_.push_back({draft_, type_, picked_});
        Step step = std::move(redo_.back());
        redo_.pop_back();
        draft_ = std::move(step.scrubs);
        type_ = step.type;
        picked_ = step.picked;
        changed();
    }

}
