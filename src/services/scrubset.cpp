#include "curvy/services/scrubset.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/artboardnode.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/document/textnode.h"

#include <jitnodes/graph/network.h>
#include <json5/json5.hpp>
#include <json5/json5_input.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace curvy {

    namespace {

        const char* const fieldNames[] = {"key", "param", "group", "channel", "name", "range", "low", "high", "rate", "scale", "unit", "digits", "snaps", "part"};

        std::string text(const json5::value& value) {
            return value.is_string() ? std::string(value.get_c_str()) : std::string();
        }

        bool readText(const std::string& path, std::string& out) {
            std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
            if (path.empty() || !in) {
                return false;
            }
            std::ostringstream buffer;
            buffer << in.rdbuf();
            out = buffer.str();
            return true;
        }

        std::optional<ScrubEntry::Channel> channelNamed(const std::string& name) {
            if (name == "hue") {
                return ScrubEntry::Channel::Hue;
            }
            if (name == "saturation") {
                return ScrubEntry::Channel::Saturation;
            }
            if (name == "brightness") {
                return ScrubEntry::Channel::Brightness;
            }
            return std::nullopt;
        }

        const char* channelName(ScrubEntry::Channel channel) {
            switch (channel) {
                case ScrubEntry::Channel::Hue:
                    return "hue";
                case ScrubEntry::Channel::Saturation:
                    return "saturation";
                case ScrubEntry::Channel::Brightness:
                    return "brightness";
                default:
                    break;
            }
            return "";
        }

        // An id ("width", "color_hue") as a bare entry: what an override that adds an entry starts from.
        ScrubTemplate entryForId(const std::string& id) {
            ScrubTemplate t;
            const std::size_t dot = id.rfind('_');
            if (dot != std::string::npos) {
                if (const auto channel = channelNamed(id.substr(dot + 1))) {
                    t.param = id.substr(0, dot);
                    t.channel = *channel;
                    return t;
                }
            }
            t.param = id;
            return t;
        }

        // One entry of a file. `given` gets the names of the fields it holds. False (with a problem) when it cannot be used.
        bool readEntry(const json5::value& value, const std::string& type, const std::string& where, ScrubTemplate& t, std::set<std::string>& given,
                       std::vector<ScrubSet::Problem>& problems) {
            const json5::object_view f(value);
            if (!f.is_valid()) {
                problems.push_back({type, where + " is not an object"});
                return false;
            }
            const auto has = [&f](const char* name) { return f.find(name) != f.end(); };
            given.clear();
            for (const char* name : fieldNames) {
                if (has(name)) {
                    given.insert(name);
                }
            }
            const auto bad = [&](const std::string& why) {
                problems.push_back({type, where + ": " + why});
                return false;
            };
            if (has("key")) {
                const std::string key = text(f["key"]);
                if (key.empty() && f["key"].is_string()) {
                    t.key = 0;
                } else if (key.size() == 1 && std::isalnum(static_cast<unsigned char>(key[0]))) {
                    t.key = char(std::toupper(static_cast<unsigned char>(key[0])));
                } else {
                    return bad("the key \"" + key + "\" is not one letter or digit");
                }
            }
            if (has("group")) {
                t.param = text(f["group"]);
                const auto channel = channelNamed(text(f["channel"]));
                if (!channel) {
                    return bad("a colour group's channel is hue, saturation or brightness");
                }
                t.channel = *channel;
            } else if (has("param")) {
                t.param = text(f["param"]);
                if (has("channel")) {
                    return bad("a channel needs a group, not a parameter");
                }
            }
            if (has("name")) {
                t.name = text(f["name"]);
            }
            // The json5 reader reads null as the number 0, so an open end is written by giving only low or only high, not [0.5, null].
            if (has("range")) {
                const json5::array_view range(f["range"]);
                if (!range.is_valid() || range.size() != 2 || !range[0].is_number() || !range[1].is_number()) {
                    return bad("the range is not [low, high]; for an open end give only low or high");
                }
                if (has("low") || has("high")) {
                    return bad("give the range or low / high, not both");
                }
                t.hasRange = true;
                t.low = range[0].get<double>();
                t.high = range[1].get<double>();
            }
            for (const auto& [name, side] : {std::pair<const char*, std::optional<double>*>{"low", &t.low}, {"high", &t.high}}) {
                if (has(name)) {
                    if (!f[name].is_number()) {
                        return bad(std::string(name) + " is not a number");
                    }
                    t.hasRange = true;
                    *side = f[name].get<double>();
                }
            }
            for (const auto& [name, field] : {std::pair<const char*, std::optional<double>*>{"rate", &t.rate}, {"scale", &t.scale}}) {
                if (has(name)) {
                    if (!f[name].is_number()) {
                        return bad(std::string("the ") + name + " is not a number");
                    }
                    *field = f[name].get<double>();
                }
            }
            if (has("unit")) {
                t.unit = text(f["unit"]);
            }
            if (has("digits")) {
                if (!f["digits"].is_number() || f["digits"].get<double>() < 0.0) {
                    return bad("digits is not a count");
                }
                t.digits = int(f["digits"].get<double>());
            }
            if (has("snaps")) {
                const json5::array_view snaps(f["snaps"]);
                if (!snaps.is_valid()) {
                    return bad("snaps is not a list of numbers");
                }
                std::vector<double> values;
                for (std::size_t i = 0; i < snaps.size(); ++i) {
                    if (!snaps[i].is_number()) {
                        return bad("snaps is not a list of numbers");
                    }
                    values.push_back(snaps[i].get<double>());
                }
                t.snaps = values;
            }
            if (has("part")) {
                const std::string part = text(f["part"]);
                const std::optional<ScrubParts> named = scrubPartsNamed(part);
                if (!named) {
                    return bad("the part \"" + part + "\" is not outline, fill, both, gap, glyph or text");
                }
                t.part = *named;
            }
            return true;
        }

        void apply(const ScrubTemplate& from, const std::set<std::string>& given, ScrubTemplate& to) {
            const auto gave = [&given](const char* name) { return given.count(name) != 0; };
            if (gave("key")) {
                to.key = from.key;
            }
            if (gave("name")) {
                to.name = from.name;
            }
            if (gave("range")) {
                to.hasRange = from.hasRange;
                to.low = from.low;
                to.high = from.high;
            }
            if (gave("low")) {
                to.hasRange = true;
                to.low = from.low;
            }
            if (gave("high")) {
                to.hasRange = true;
                to.high = from.high;
            }
            if (gave("rate")) {
                to.rate = from.rate;
            }
            if (gave("scale")) {
                to.scale = from.scale;
            }
            if (gave("unit")) {
                to.unit = from.unit;
            }
            if (gave("digits")) {
                to.digits = from.digits;
            }
            if (gave("snaps")) {
                to.snaps = from.snaps;
            }
            if (gave("part")) {
                to.part = from.part;
            }
        }

        std::string quoted(const std::string& value) {
            std::string out = "\"";
            for (const char c : value) {
                if (c == '"' || c == '\\') {
                    out += '\\';
                }
                out += c;
            }
            return out + "\"";
        }

        std::string numberText(double value) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.15g", value);
            return buffer;
        }

        // What a type is in a shape's chain: one chain holds one stroke, one fill and one generator.
        enum class ChainRole { Stroke, Fill, Generator };
        ChainRole chainRoleOf(const std::string& type) {
            return type == strokeNodeType ? ChainRole::Stroke : type == fillNodeType ? ChainRole::Fill : ChainRole::Generator;
        }

        // Whether nodes of both types can be in one shape's chain; an artboard or a camera is in none.
        bool shareChain(const std::string& a, const std::string& b) {
            const auto apart = [](const std::string& type) { return type == artboardNodeType || type == cameraNodeType; };
            return !apart(a) && !apart(b) && chainRoleOf(a) != chainRoleOf(b);
        }

        // The keys the entries of a node of `type` put on `part`.
        std::string keysOn(const std::string& type, const std::vector<ScrubTemplate>& entries, ShapePart part) {
            std::string keys;
            for (const ScrubTemplate& t : entries) {
                if (t.key != 0 && scrubShowsOn(t.part == ScrubParts::Default ? defaultScrubParts(type) : t.part, part)) {
                    keys += t.key;
                }
            }
            return keys;
        }

        struct NamedPart {
            ShapePart part;
            const char* name;
        };
        // The parts a chain with nodes of both types has: a text's letters and gaps, or any other shape's outline and fill.
        std::vector<NamedPart> partsOf(const std::string& a, const std::string& b) {
            if (a == textNodeType || b == textNodeType) {
                return {{ShapePart::Gap, "gap"}, {ShapePart::Glyph, "glyph"}};
            }
            return {{ShapePart::Outline, "outline"}, {ShapePart::Fill, "fill"}};
        }

        bool sameTemplate(const ScrubTemplate& a, const ScrubTemplate& b) {
            return a.key == b.key && a.param == b.param && a.channel == b.channel && a.name == b.name && a.hasRange == b.hasRange && a.low == b.low &&
                   a.high == b.high && a.rate == b.rate && a.scale == b.scale && a.unit == b.unit && a.digits == b.digits && a.snaps == b.snaps &&
                   a.part == b.part;
        }

        // The fields `to` changes on `from` as an override by id can say them (key, and the fields `to` sets that differ); false when `to`
        // leaves out a field `from` sets, which only a whole list can say.
        bool changedFields(const ScrubTemplate& from, const ScrubTemplate& to, std::set<std::string>& given) {
            const auto field = [&given](const char* name, bool fromSet, bool toSet, bool differs) {
                if (fromSet && !toSet) {
                    return false;
                }
                if (toSet && differs) {
                    given.insert(name);
                }
                return true;
            };
            if (from.key != to.key) {
                given.insert("key");
            }
            const bool low = from.hasRange && from.low.has_value();
            const bool high = from.hasRange && from.high.has_value();
            const bool toLow = to.hasRange && to.low.has_value();
            const bool toHigh = to.hasRange && to.high.has_value();
            return field("name", from.name.has_value(), to.name.has_value(), to.name != from.name) &&
                   field("low", low, toLow, !low || to.low != from.low) && field("high", high, toHigh, !high || to.high != from.high) &&
                   field("rate", from.rate.has_value(), to.rate.has_value(), to.rate != from.rate) &&
                   field("scale", from.scale.has_value(), to.scale.has_value(), to.scale != from.scale) &&
                   field("unit", from.unit.has_value(), to.unit.has_value(), to.unit != from.unit) &&
                   field("digits", from.digits.has_value(), to.digits.has_value(), to.digits != from.digits) &&
                   field("snaps", from.snaps.has_value(), to.snaps.has_value(), to.snaps != from.snaps) &&
                   field("part", from.part != ScrubParts::Default, to.part != ScrubParts::Default, to.part != from.part);
        }

        // Every field an entry sets, as an override that adds it gives them.
        std::set<std::string> fieldsOf(const ScrubTemplate& t) {
            std::set<std::string> given;
            changedFields(ScrubTemplate(), t, given);
            given.insert("key");
            return given;
        }

        // One way of writing the range: both ends as range, one end alone as low or high.
        void normaliseRange(const ScrubTemplate& t, std::set<std::string>& given) {
            if (given.count("range") == 0 && given.count("low") == 0 && given.count("high") == 0) {
                return;
            }
            given.erase("range");
            given.erase("low");
            given.erase("high");
            if (t.low && t.high) {
                given.insert("range");
            } else if (t.low) {
                given.insert("low");
            } else if (t.high) {
                given.insert("high");
            }
        }

        // The fields of an entry as json5: the ones in `given`, or (all) every field it sets.
        std::string entryText(const ScrubTemplate& t, const std::set<std::string>* given) {
            const auto wants = [given](const char* name, bool set) { return given == nullptr ? set : given->count(name) != 0; };
            std::vector<std::string> fields;
            if (wants("key", true)) {
                fields.push_back("key: " + quoted(t.key == 0 ? std::string() : std::string(1, t.key)));
            }
            if (given == nullptr) {
                if (t.channel == ScrubEntry::Channel::Value) {
                    fields.push_back("param: " + quoted(t.param));
                } else {
                    fields.push_back("group: " + quoted(t.param));
                    fields.push_back(std::string("channel: ") + quoted(channelName(t.channel)));
                }
            }
            if (wants("name", t.name.has_value())) {
                fields.push_back("name: " + quoted(t.name.value_or("")));
            }
            const bool bothEnds = t.hasRange && t.low && t.high;
            if (wants("range", bothEnds) && t.low && t.high) {
                fields.push_back("range: [" + numberText(*t.low) + ", " + numberText(*t.high) + "]");
            }
            if (wants("low", t.hasRange && !bothEnds && t.low) && t.low) {
                fields.push_back("low: " + numberText(*t.low));
            }
            if (wants("high", t.hasRange && !bothEnds && t.high) && t.high) {
                fields.push_back("high: " + numberText(*t.high));
            }
            if (wants("rate", t.rate.has_value())) {
                fields.push_back("rate: " + numberText(t.rate.value_or(1.0)));
            }
            if (wants("scale", t.scale.has_value())) {
                fields.push_back("scale: " + numberText(t.scale.value_or(1.0)));
            }
            if (wants("unit", t.unit.has_value())) {
                fields.push_back("unit: " + quoted(t.unit.value_or("")));
            }
            if (wants("digits", t.digits.has_value())) {
                fields.push_back("digits: " + std::to_string(t.digits.value_or(0)));
            }
            if (wants("snaps", t.snaps.has_value())) {
                std::string snaps;
                for (double snap : t.snaps.value_or(std::vector<double>())) {
                    snaps += (snaps.empty() ? "" : ", ") + numberText(snap);
                }
                fields.push_back("snaps: [" + snaps + "]");
            }
            if (wants("part", t.part != ScrubParts::Default)) {
                fields.push_back(std::string("part: ") + quoted(scrubPartsName(t.part)));
            }
            std::string out = "{ ";
            for (std::size_t i = 0; i < fields.size(); ++i) {
                out += (i == 0 ? "" : ", ") + fields[i];
            }
            return out + " }";
        }

        // Parses `source` into its types object; false (with a problem) when it is not a version 1 scrub file.
        bool parseTypes(const std::string& source, const char* what, json5::document& parsed, json5::object_view& types, std::vector<ScrubSet::Problem>& problems) {
            if (json5::from_string(source, parsed)) {
                problems.push_back({"", std::string(what) + " is not valid json5"});
                return false;
            }
            const json5::value value = parsed;
            const json5::object_view root(value);
            if (!root.is_valid()) {
                problems.push_back({"", std::string(what) + " holds no object"});
                return false;
            }
            if (root.find("version") == root.end() || !root["version"].is_number() || root["version"].get<double>() != 1.0) {
                problems.push_back({"", std::string(what) + " is not version 1"});
                return false;
            }
            types = json5::object_view(root["types"]);
            return true;
        }

    }

    ScrubSet::ScrubSet(const jitnodes::NodeRegistry& nodeTypes) : nodeTypes_(&nodeTypes) {}

    void ScrubSet::fromText(const std::string& source) {
        defaults_.clear();
        defaultOrder_.clear();
        defaultProblems_.clear();
        json5::document parsed;
        json5::object_view types;
        if (parseTypes(source, "the scrub file", parsed, types, defaultProblems_)) {
            for (const auto& [name, value] : types) {
                const std::string type = name;
                const json5::array_view list(value);
                if (!list.is_valid()) {
                    defaultProblems_.push_back({type, "is not a list of entries"});
                    continue;
                }
                std::vector<ScrubTemplate>& entries = defaults_[type];
                defaultOrder_.push_back(type);
                for (std::size_t i = 0; i < list.size(); ++i) {
                    ScrubTemplate t;
                    std::set<std::string> given;
                    if (!readEntry(list[i], type, "entry " + std::to_string(i + 1), t, given, defaultProblems_)) {
                        continue;
                    }
                    entries.push_back(t);
                }
            }
        }
        rebuild();
    }

    bool ScrubSet::load(const std::string& path) {
        std::string source;
        if (!readText(path, source)) {
            defaults_.clear();
            defaultOrder_.clear();
            defaultProblems_ = {{"", "cannot read " + path}};
            rebuild();
            return false;
        }
        fromText(source);
        return true;
    }

    void ScrubSet::overridesFromText(const std::string& source) {
        overrides_.clear();
        overrideProblems_.clear();
        json5::document parsed;
        json5::object_view types;
        if (parseTypes(source, "the user's scrub file", parsed, types, overrideProblems_)) {
            for (const auto& [name, value] : types) {
                const std::string type = name;
                TypeOverride& override = overrides_[type];
                const json5::array_view list(value);
                if (list.is_valid()) {
                    override.list = std::vector<ScrubTemplate>();
                    for (std::size_t i = 0; i < list.size(); ++i) {
                        ScrubTemplate t;
                        std::set<std::string> given;
                        if (readEntry(list[i], type, "entry " + std::to_string(i + 1), t, given, overrideProblems_)) {
                            override.list->push_back(t);
                        }
                    }
                    continue;
                }
                const json5::object_view entries(value);
                if (!entries.is_valid()) {
                    overrideProblems_.push_back({type, "is neither a list of entries nor entries by id"});
                    overrides_.erase(type);
                    continue;
                }
                for (const auto& [id, fields] : entries) {
                    EntryOverride entry;
                    entry.fields = entryForId(id);
                    // null removes it; the json5 reader reads null as the number 0, and false says the same
                    if (fields.is_null() || (fields.is_number() && fields.get<double>() == 0.0) || (fields.is_boolean() && !fields.get_bool())) {
                        entry.removed = true;
                    } else if (!readEntry(fields, type, std::string("entry ") + id, entry.fields, entry.given, overrideProblems_)) {
                        continue;
                    }
                    override.entries.emplace_back(id, entry);
                }
            }
        }
        rebuild();
    }

    std::string ScrubSet::overridesToText() const {
        std::string out = "{\n  version: 1,\n  types: {\n";
        for (const auto& [type, override] : overrides_) {
            out += "    " + quoted(type) + ": ";
            if (override.list) {
                out += "[\n";
                for (const ScrubTemplate& t : *override.list) {
                    out += "      " + entryText(t, nullptr) + ",\n";
                }
                out += "    ],\n";
                continue;
            }
            out += "{\n";
            for (const auto& [id, entry] : override.entries) {
                out += "      " + quoted(id) + ": " + (entry.removed ? std::string("null") : entryText(entry.fields, &entry.given)) + ",\n";
            }
            out += "    },\n";
        }
        return out + "  },\n}\n";
    }

    void ScrubSet::loadOverrides(const std::string& path) {
        std::string source;
        if (!readText(path, source)) {
            overrides_.clear();
            overrideProblems_.clear();
            rebuild();
            return;
        }
        overridesFromText(source);
    }

    bool ScrubSet::saveOverrides(const std::string& path) const {
        if (path.empty()) {
            return false;
        }
        const std::filesystem::path file = std::filesystem::u8path(path);
        std::error_code problem;
        if (!hasOverrides()) {
            std::filesystem::remove(file, problem);
            return true;
        }
        std::filesystem::create_directories(file.parent_path(), problem);
        const std::filesystem::path temp = file.u8string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out << overridesToText();
            if (!out) {
                return false;
            }
        }
        std::filesystem::rename(temp, file, problem);
        return !problem;
    }

    const std::vector<ScrubTemplate>* ScrubSet::entries(const std::string& type) const {
        const auto it = types_->find(type);
        return it == types_->end() ? nullptr : &it->second;
    }

    const std::vector<ScrubTemplate>* ScrubSet::defaultEntries(const std::string& type) const {
        const auto it = defaults_.find(type);
        return it == defaults_.end() ? nullptr : &it->second;
    }

    std::vector<std::string> ScrubSet::errorsOf(const std::string& type) const {
        std::vector<std::string> errors;
        for (const Problem& problem : problems_) {
            if (!problem.warning && problem.type == type) {
                errors.push_back(problem.message);
            }
        }
        return errors;
    }

    std::string ScrubSet::setEntry(const std::string& type, const std::string& id, const ScrubTemplate& fields, const std::set<std::string>& given) {
        if (!nodeTypes_->has(type)) {
            return "there is no node type '" + type + "'";
        }
        if (id.empty()) {
            return "an entry needs a parameter or a group and channel";
        }
        if (given.count("key") != 0 && fields.key != 0 && !(std::isupper(static_cast<unsigned char>(fields.key)) || std::isdigit(static_cast<unsigned char>(fields.key)))) {
            return std::string("the key '") + fields.key + "' is not a capital letter or digit";
        }
        const std::vector<std::string> before = errorsOf(type);
        const std::map<std::string, TypeOverride> kept = overrides_;
        TypeOverride& override = overrides_[type];
        const auto sameId = [&id](const ScrubTemplate& t) { return t.id() == id; };
        if (override.list) {
            const auto it = std::find_if(override.list->begin(), override.list->end(), sameId);
            if (it != override.list->end()) {
                apply(fields, given, *it);
            } else {
                ScrubTemplate added = entryForId(id);
                apply(fields, given, added);
                override.list->push_back(added);
            }
        } else {
            auto it = std::find_if(override.entries.begin(), override.entries.end(), [&id](const auto& entry) { return entry.first == id; });
            if (it == override.entries.end()) {
                EntryOverride added;
                added.fields = entryForId(id);
                override.entries.emplace_back(id, added);
                it = std::prev(override.entries.end());
            }
            EntryOverride& entry = it->second;
            if (entry.removed) {
                entry = EntryOverride();
                entry.fields = entryForId(id);
            }
            apply(fields, given, entry.fields);
            entry.given.insert(given.begin(), given.end());
            // One way of writing the range: both ends as range, one end alone as low or high.
            if (entry.given.count("range") != 0 || entry.given.count("low") != 0 || entry.given.count("high") != 0) {
                entry.given.erase("range");
                entry.given.erase("low");
                entry.given.erase("high");
                if (entry.fields.low && entry.fields.high) {
                    entry.given.insert("range");
                } else if (entry.fields.low) {
                    entry.given.insert("low");
                } else if (entry.fields.high) {
                    entry.given.insert("high");
                }
            }
        }
        rebuild();
        std::vector<std::string> added = errorsOf(type);
        for (const std::string& error : before) {
            const auto it = std::find(added.begin(), added.end(), error);
            if (it != added.end()) {
                added.erase(it);
            }
        }
        if (!added.empty()) {
            overrides_ = kept;
            rebuild();
            return added.front();
        }
        return std::string();
    }

    std::string ScrubSet::removeEntry(const std::string& type, const std::string& id) {
        const std::vector<ScrubTemplate>* current = entries(type);
        if (current == nullptr || std::none_of(current->begin(), current->end(), [&id](const ScrubTemplate& t) { return t.id() == id; })) {
            return "the type '" + type + "' has no scrub entry '" + id + "'";
        }
        TypeOverride& override = overrides_[type];
        if (override.list) {
            override.list->erase(std::remove_if(override.list->begin(), override.list->end(), [&id](const ScrubTemplate& t) { return t.id() == id; }),
                                 override.list->end());
        } else {
            override.entries.erase(std::remove_if(override.entries.begin(), override.entries.end(), [&id](const auto& entry) { return entry.first == id; }),
                                   override.entries.end());
            const std::vector<ScrubTemplate>* shipped = defaultEntries(type);
            if (shipped != nullptr && std::any_of(shipped->begin(), shipped->end(), [&id](const ScrubTemplate& t) { return t.id() == id; })) {
                EntryOverride removed;
                removed.removed = true;
                removed.fields = entryForId(id);
                override.entries.emplace_back(id, removed);
            }
            if (override.entries.empty()) {
                overrides_.erase(type);
            }
        }
        rebuild();
        return std::string();
    }

    void ScrubSet::resetEntry(const std::string& type, const std::string& id) {
        const auto found = overrides_.find(type);
        if (found == overrides_.end()) {
            return;
        }
        TypeOverride& override = found->second;
        const auto sameId = [&id](const ScrubTemplate& t) { return t.id() == id; };
        if (override.list) {
            const std::vector<ScrubTemplate>* shipped = defaultEntries(type);
            const auto from = shipped == nullptr ? std::vector<ScrubTemplate>::const_iterator() : std::find_if(shipped->begin(), shipped->end(), sameId);
            const auto it = std::find_if(override.list->begin(), override.list->end(), sameId);
            if (shipped != nullptr && from != shipped->end()) {
                if (it != override.list->end()) {
                    *it = *from;
                } else {
                    override.list->push_back(*from);
                }
            } else if (it != override.list->end()) {
                override.list->erase(it);
            }
        } else {
            override.entries.erase(std::remove_if(override.entries.begin(), override.entries.end(), [&id](const auto& entry) { return entry.first == id; }),
                                   override.entries.end());
            if (override.entries.empty()) {
                overrides_.erase(found);
            }
        }
        rebuild();
    }

    void ScrubSet::resetType(const std::string& type) {
        if (overrides_.erase(type) != 0) {
            rebuild();
        }
    }

    void ScrubSet::resetAll() {
        overrides_.clear();
        overrideProblems_.clear();
        rebuild();
    }

    bool ScrubSet::isOverridden(const std::string& type) const {
        return overrides_.count(type) != 0;
    }

    bool ScrubSet::isOverridden(const std::string& type, const std::string& id) const {
        const auto found = overrides_.find(type);
        if (found == overrides_.end()) {
            return false;
        }
        if (found->second.list) {
            return true;
        }
        return std::any_of(found->second.entries.begin(), found->second.entries.end(), [&id](const auto& entry) { return entry.first == id; });
    }

    std::string ScrubSet::setTypeEntries(const std::string& type, const std::vector<ScrubTemplate>& entries) {
        if (!nodeTypes_->has(type)) {
            return "there is no node type '" + type + "'";
        }
        const std::vector<ScrubTemplate> none;
        const std::vector<ScrubTemplate>& shipped = defaultEntries(type) != nullptr ? *defaultEntries(type) : none;
        const auto idIn = [](const std::vector<ScrubTemplate>& list, const std::string& id) {
            return std::find_if(list.begin(), list.end(), [&id](const ScrubTemplate& t) { return t.id() == id; });
        };

        std::optional<TypeOverride> override;
        const bool asShipped = entries.size() == shipped.size() &&
                               std::equal(entries.begin(), entries.end(), shipped.begin(), [](const ScrubTemplate& a, const ScrubTemplate& b) { return sameTemplate(a, b); });
        if (!asShipped) {
            TypeOverride byId;
            bool expressible = true;
            std::size_t nextShipped = 0;   // the shipped entries keep their order: each kept one comes after the one before it
            bool added = false;
            for (const ScrubTemplate& t : entries) {
                const auto from = idIn(shipped, t.id());
                if (from == shipped.end()) {
                    added = true;
                    EntryOverride entry;
                    entry.fields = t;
                    entry.given = fieldsOf(t);
                    normaliseRange(t, entry.given);
                    byId.entries.emplace_back(t.id(), entry);
                    continue;
                }
                const std::size_t at = std::size_t(from - shipped.begin());
                if (added || at < nextShipped) {
                    expressible = false;
                    break;
                }
                nextShipped = at + 1;
                EntryOverride entry;
                entry.fields = t;
                if (!changedFields(*from, t, entry.given)) {
                    expressible = false;
                    break;
                }
                normaliseRange(t, entry.given);
                if (!entry.given.empty()) {
                    byId.entries.emplace_back(t.id(), entry);
                }
            }
            if (expressible) {
                for (const ScrubTemplate& s : shipped) {
                    if (idIn(entries, s.id()) == entries.end()) {
                        EntryOverride removed;
                        removed.removed = true;
                        removed.fields = s;
                        byId.entries.emplace_back(s.id(), removed);
                    }
                }
                // Changes come in the entries' order, then removals; rebuild applies added ones after the shipped ones, in this order.
                override = byId;
            } else {
                TypeOverride list;
                list.list = entries;
                override = list;
            }
        }

        const std::vector<std::string> before = errorsOf(type);
        const std::map<std::string, TypeOverride> kept = overrides_;
        if (override) {
            overrides_[type] = *override;
        } else {
            overrides_.erase(type);
        }
        rebuild();
        std::vector<std::string> made = errorsOf(type);
        for (const std::string& error : before) {
            const auto it = std::find(made.begin(), made.end(), error);
            if (it != made.end()) {
                made.erase(it);
            }
        }
        if (!made.empty()) {
            overrides_ = kept;
            rebuild();
            return made.front();
        }
        return std::string();
    }

    std::vector<std::string> ScrubSet::availableIds(const std::string& type) const {
        std::vector<std::string> ids;
        if (!nodeTypes_->has(type)) {
            return ids;
        }
        const std::unique_ptr<jitnodes::Node> node = nodeTypes_->create(type);
        std::vector<std::string> groups;
        std::set<std::string> channels;
        for (const std::string& name : node->floatNames()) {
            if (!node->hasParamTag(name, "kind:color")) {
                continue;
            }
            const std::optional<std::string> group = node->paramTagValue(name, "group");
            swatchlinks::Channels found;
            if (group && swatchlinks::channels(*node, *group, found)) {
                channels.insert(found.r);
                channels.insert(found.g);
                channels.insert(found.b);
                if (std::find(groups.begin(), groups.end(), *group) == groups.end()) {
                    groups.push_back(*group);
                }
            }
        }
        for (const std::string& name : node->floatNames()) {
            if (channels.count(name) == 0) {
                ids.push_back(name);
            }
        }
        for (const std::string& name : scrubStringParams(*node)) {
            ids.push_back(name);
        }
        for (const std::string& group : groups) {
            for (const char* channel : {"hue", "saturation", "brightness"}) {
                ids.push_back(group + "_" + channel);
            }
        }
        if (const std::vector<ScrubTemplate>* used = entries(type)) {
            ids.erase(std::remove_if(ids.begin(), ids.end(), [used](const std::string& id) {
                return std::any_of(used->begin(), used->end(), [&id](const ScrubTemplate& t) { return t.id() == id; });
            }), ids.end());
        }
        return ids;
    }

    std::string ScrubSet::toText() const {
        std::vector<std::string> order = defaultOrder_;
        for (const auto& [type, entries] : *types_) {
            if (std::find(order.begin(), order.end(), type) == order.end()) {
                order.push_back(type);
            }
        }
        std::string out = "// What the scrub HUD offers on each node type (docs/scrub-designer-plan.md 4.2, read by ScrubSet). A person's changes go in scrubs.json5\n"
                          "// next to settings.json5, not here. Values are stored values (opacity 0..1, shown as %); a field left out falls back as the scrub tags do.\n"
                          "// The list's order is the chip's.\n"
                          "{\n  version: 1,\n  types: {\n";
        for (const std::string& type : order) {
            const auto found = types_->find(type);
            if (found == types_->end() || found->second.empty()) {
                continue;
            }
            out += "    " + type + ": [\n";
            for (const ScrubTemplate& t : found->second) {
                out += "      " + entryText(t, nullptr) + ",\n";
            }
            out += "    ],\n";
        }
        return out + "  },\n}\n";
    }

    namespace {

        std::string keyText(char key) {
            return key == 0 ? std::string("no key") : std::string(1, key);
        }

        std::string countText(std::size_t count, const char* what) {
            return std::to_string(count) + (count == 1 ? " entry " : " entries ") + what;
        }

    }

    std::vector<ScrubSet::Difference> ScrubSet::differences() const {
        std::vector<Difference> found;
        static const std::vector<ScrubTemplate> none;
        for (const auto& [type, override] : overrides_) {
            const std::vector<ScrubTemplate>* shippedList = defaultEntries(type);
            const std::vector<ScrubTemplate>* usedList = entries(type);
            const std::vector<ScrubTemplate>& shipped = shippedList != nullptr ? *shippedList : none;
            const std::vector<ScrubTemplate>& used = usedList != nullptr ? *usedList : none;
            const auto findId = [](const std::vector<ScrubTemplate>& list, const std::string& id) {
                return std::find_if(list.begin(), list.end(), [&id](const ScrubTemplate& t) { return t.id() == id; });
            };
            std::vector<std::string> parts;
            std::size_t changed = 0, added = 0, removed = 0;
            std::vector<std::string> shippedOrder, usedOrder;
            for (const ScrubTemplate& was : shipped) {
                const auto now = findId(used, was.id());
                if (now == used.end()) {
                    ++removed;
                    parts.push_back(was.id() + " removed");
                    continue;
                }
                shippedOrder.push_back(was.id());
                if (sameTemplate(was, *now)) {
                    continue;
                }
                ++changed;
                if (now->key != was.key) {
                    ScrubTemplate keyOnly = *now;
                    keyOnly.key = was.key;
                    parts.push_back(was.id() + " key " + keyText(was.key) + " becomes " + keyText(now->key) + (sameTemplate(was, keyOnly) ? "" : ", and more"));
                } else {
                    parts.push_back(was.id() + " changed");
                }
            }
            for (const ScrubTemplate& now : used) {
                if (findId(shipped, now.id()) == shipped.end()) {
                    ++added;
                    parts.push_back("added " + now.id() + " (" + keyText(now.key) + ")");
                } else {
                    usedOrder.push_back(now.id());
                }
            }
            const bool reordered = shippedOrder != usedOrder;
            if (reordered) {
                parts.push_back("order changed");
            }
            std::vector<std::string> counts;
            if (changed > 0) {
                counts.push_back(countText(changed, "changed"));
            }
            if (added > 0) {
                counts.push_back(countText(added, "added"));
            }
            if (removed > 0) {
                counts.push_back(countText(removed, "removed"));
            }
            if (reordered) {
                counts.push_back("reordered");
            }
            Difference difference;
            difference.type = type;
            for (const std::string& count : counts) {
                difference.summary += (difference.summary.empty() ? "" : ", ") + count;
            }
            if (difference.summary.empty()) {
                difference.summary = "as shipped";
            }
            difference.detail = type + ": ";
            for (std::size_t i = 0; i < parts.size(); ++i) {
                difference.detail += (i == 0 ? "" : "; ") + parts[i];
            }
            if (parts.empty()) {
                difference.detail += "the change gives what was shipped";
            }
            found.push_back(difference);
        }
        return found;
    }

    std::string ScrubSet::importOverrides(const std::string& path) {
        std::string source;
        if (path.empty() || !readText(path, source)) {
            return "cannot read " + path;
        }
        json5::document parsed;
        if (json5::from_string(source, parsed) || !json5::object_view(json5::value(parsed)).is_valid()) {
            return path + " is not a scrub file (not a json5 object)";
        }
        overridesFromText(source);
        return std::string();
    }

    std::string ScrubSet::exportOverrides(const std::string& path) const {
        if (path.empty()) {
            return "no file named";
        }
        std::ofstream out(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
        out << overridesToText();
        return out ? std::string() : "cannot write " + path;
    }

    void ScrubSet::rebuild() {
        ScrubTypes effective = defaults_;
        std::vector<std::string> order = defaultOrder_;
        for (const auto& [type, override] : overrides_) {
            if (std::find(order.begin(), order.end(), type) == order.end()) {
                order.push_back(type);
            }
            std::vector<ScrubTemplate>& list = effective[type];
            if (override.list) {
                list = *override.list;
            }
            for (const auto& [id, entry] : override.entries) {
                const auto it = std::find_if(list.begin(), list.end(), [&id = id](const ScrubTemplate& t) { return t.id() == id; });
                if (entry.removed) {
                    if (it != list.end()) {
                        list.erase(it);
                    }
                } else if (it != list.end()) {
                    apply(entry.fields, entry.given, *it);
                } else {
                    list.push_back(entry.fields);
                }
            }
        }
        problems_ = defaultProblems_;
        problems_.insert(problems_.end(), overrideProblems_.begin(), overrideProblems_.end());
        for (const std::string& type : order) {
            check(type, effective[type], problems_);
        }
        checkChains(effective, problems_);
        types_ = std::make_shared<const ScrubTypes>(std::move(effective));
    }

    void ScrubSet::check(const std::string& type, std::vector<ScrubTemplate>& entries, std::vector<Problem>& problems) const {
        const std::unique_ptr<jitnodes::Node> node = nodeTypes_->has(type) ? nodeTypes_->create(type) : nullptr;
        if (node == nullptr) {
            problems.push_back({type, "is not a node type"});
            entries.clear();
            return;
        }
        std::vector<std::string> values = node->floatNames();
        const std::vector<std::string> strings = scrubStringParams(*node);
        values.insert(values.end(), strings.begin(), strings.end());
        const auto partsShown = [&type](const ScrubTemplate& t) { return t.part == ScrubParts::Default ? defaultScrubParts(type) : t.part; };
        std::vector<ScrubTemplate> kept;
        for (ScrubTemplate t : entries) {
            const std::string id = t.id();
            const auto drop = [&](const std::string& why) { problems.push_back({type, id + ": " + why}); };
            if (t.param.empty()) {
                drop("names no parameter or group");
                continue;
            }
            if (t.channel == ScrubEntry::Channel::Value) {
                if (std::find(values.begin(), values.end(), t.param) == values.end()) {
                    drop("the type has no parameter " + t.param);
                    continue;
                }
            } else {
                swatchlinks::Channels channels;
                if (!swatchlinks::channels(*node, t.param, channels)) {
                    drop(t.param + " is not a kind:color group, so it has no " + channelName(t.channel));
                    continue;
                }
            }
            if (t.hasRange && t.low && t.high && *t.low > *t.high) {
                drop("the range's low " + numberText(*t.low) + " is above its high " + numberText(*t.high));
                continue;
            }
            if (t.rate && *t.rate <= 0.0) {
                drop("a rate of " + numberText(*t.rate) + " moves nothing; it must be above 0");
                continue;
            }
            if (t.snaps && t.hasRange) {
                std::vector<double> inside;
                for (double snap : *t.snaps) {
                    if ((t.low && snap < *t.low) || (t.high && snap > *t.high)) {
                        problems.push_back({type, id + ": the snap " + numberText(snap) + " is outside the range; left out"});
                    } else {
                        inside.push_back(snap);
                    }
                }
                t.snaps = inside;
            }
            if (t.key != 0) {
                // One key may be a gap's and a letter's.
                const auto twin = std::find_if(kept.begin(), kept.end(), [&](const ScrubTemplate& k) {
                    return k.key == t.key && (type != textNodeType || scrubPartsMeet(partsShown(k), partsShown(t)));
                });
                if (twin != kept.end()) {
                    drop(std::string("the key ") + t.key + " is " + twin->id() + "'s already; this entry is left out");
                    continue;
                }
            }
            kept.push_back(t);
        }
        entries = kept;
    }

    std::vector<std::string> ScrubSet::chainTypesUsing(const std::string& type, char key) const {
        std::vector<std::string> users;
        const auto own = types_->find(type);
        if (key == 0) {
            return users;
        }
        std::vector<ScrubTemplate> mine = own != types_->end() ? own->second : std::vector<ScrubTemplate>();
        const auto withKey = std::find_if(mine.begin(), mine.end(), [key](const ScrubTemplate& t) { return t.key == key; });
        if (withKey == mine.end()) {
            ScrubTemplate probe;
            probe.key = key;
            mine.push_back(probe);   // a key not given yet: where an entry of the type would show it
        }
        for (const auto& [other, entries] : *types_) {
            if (!shareChain(other, type)) {
                continue;
            }
            for (const auto& [part, name] : partsOf(type, other)) {
                if (keysOn(type, mine, part).find(key) != std::string::npos && keysOn(other, entries, part).find(key) != std::string::npos) {
                    users.push_back(other);
                    break;
                }
            }
        }
        return users;
    }

    void ScrubSet::checkChains(const ScrubTypes& types, std::vector<Problem>& problems) const {
        for (auto a = types.begin(); a != types.end(); ++a) {
            for (auto b = std::next(a); b != types.end(); ++b) {
                if (!shareChain(a->first, b->first)) {
                    continue;
                }
                for (const auto& [part, name] : partsOf(a->first, b->first)) {
                    const std::string first = keysOn(a->first, a->second, part);
                    const std::string second = keysOn(b->first, b->second, part);
                    for (const char key : first) {
                        if (second.find(key) != std::string::npos) {
                            problems.push_back({b->first, std::string("gives ") + key + " to the " + name + " as " + a->first +
                                                              " does: in one chain the one later hides the other", true});
                        }
                    }
                }
            }
        }
    }

}
