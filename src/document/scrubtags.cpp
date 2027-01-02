#include "curvy/document/scrubtags.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/graphdocument.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/document/textnode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace curvy {

    namespace {

        const char* const scrubPrefix = "scrub:";

        std::optional<double> number(const std::string& text) {
            if (text.empty()) {
                return std::nullopt;
            }
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            if (end == text.c_str() || *end != '\0' || !std::isfinite(value)) {
                return std::nullopt;
            }
            return value;
        }

        std::vector<std::string> commaParts(const std::string& text) {
            std::vector<std::string> parts;
            std::istringstream in(text);
            for (std::string part; std::getline(in, part, ',');) {
                parts.push_back(part);
            }
            if (!text.empty() && text.back() == ',') {
                parts.push_back(std::string());
            }
            return parts;
        }

        std::string capitalised(std::string name) {
            if (!name.empty()) {
                name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
            }
            return name;
        }

        // "scrub:w" -> 'W'; 0 for anything but one letter or digit.
        char keyOf(const std::string& tag) {
            if (tag.rfind(scrubPrefix, 0) != 0 || tag.size() != std::string(scrubPrefix).size() + 1) {
                return 0;
            }
            const unsigned char c = static_cast<unsigned char>(tag.back());
            return std::isalnum(c) ? char(std::toupper(c)) : 0;
        }

        // A colour group's hue, saturation or brightness; what a template gives (in shown units: degrees, percent) replaces the defaults.
        ScrubEntry colorEntry(const jitnodes::Node& node, const NodeRef& ref, const ScrubTemplate& t) {
            ScrubEntry entry;
            entry.key = t.key;
            entry.node = ref;
            entry.param = t.param;
            entry.channel = t.channel;
            entry.part = t.part;
            entry.minimum = 0.0;
            swatchlinks::Channels channels;
            if (swatchlinks::channels(node, t.param, channels)) {
                entry.expression = !node.expression(channels.r).empty() || !node.expression(channels.g).empty() || !node.expression(channels.b).empty();
            }
            if (t.channel == ScrubEntry::Channel::Hue) {
                entry.label = "Hue";
                entry.maximum = 360.0;
                entry.rate = 1.0;
                entry.unit = "\xC2\xB0";
                entry.snaps = {0, 60, 120, 180, 240, 300, 360};
            } else {
                const bool saturation = t.channel == ScrubEntry::Channel::Saturation;
                entry.label = saturation ? "Saturation" : "Brightness";
                entry.maximum = 100.0;
                entry.rate = 0.3;
                entry.unit = "%";
                entry.snaps = saturation ? std::vector<double>{0, 25, 50, 75, 100} : std::vector<double>{25, 50, 75, 90};
            }
            if (t.name) {
                entry.label = *t.name;
            }
            if (t.hasRange) {
                entry.minimum = t.low;
                entry.maximum = t.high;
            }
            entry.rate = t.rate.value_or(entry.rate);
            entry.unit = t.unit.value_or(entry.unit);
            entry.digits = t.digits.value_or(entry.digits);
            if (t.snaps) {
                entry.snaps = *t.snaps;
            }
            return entry;
        }

        // What a parameter's own scrub tags say, as a template. A key on the r, g or b channel of a kind:color group is the group's hue (H),
        // saturation (S) or brightness (B); any other key there gives no entry (nullopt).
        std::optional<ScrubTemplate> tagTemplate(const jitnodes::Node& node, const std::string& name, char key) {
            ScrubTemplate t;
            t.key = key;
            t.param = name;
            const std::string channel = node.paramTagValue(name, "channel").value_or("");
            if (node.paramTagValue(name, "kind").value_or("") == "color" && (channel == "r" || channel == "g" || channel == "b")) {
                const std::string group = node.paramTagValue(name, "group").value_or("");
                if ((key != 'H' && key != 'S' && key != 'B') || group.empty()) {
                    return std::nullopt;
                }
                t.param = group;
                t.channel = key == 'H' ? ScrubEntry::Channel::Hue : key == 'S' ? ScrubEntry::Channel::Saturation : ScrubEntry::Channel::Brightness;
                return t;
            }
            t.name = node.paramTagValue(name, "scrubName");
            if (const auto range = node.paramTagValue(name, "scrubRange")) {
                const std::vector<std::string> sides = commaParts(*range);
                if (sides.size() == 2) {
                    t.hasRange = true;
                    t.low = number(sides[0]);
                    t.high = number(sides[1]);
                }
            }
            t.rate = number(node.paramTagValue(name, "scrubRate").value_or(""));
            if (const auto snaps = node.paramTagValue(name, "snaps")) {
                std::vector<double> values;
                for (const std::string& part : commaParts(*snaps)) {
                    if (const auto snap = number(part)) {
                        values.push_back(*snap);
                    }
                }
                t.snaps = values;
            }
            return t;
        }

        ScrubEntry valueEntry(const jitnodes::Node& node, const NodeRef& ref, const ScrubTemplate& t) {
            const std::string& name = t.param;
            ScrubEntry entry;
            entry.key = t.key;
            entry.node = ref;
            entry.param = name;
            entry.part = t.part;
            entry.label = t.name.value_or(capitalised(name));
            entry.expression = !node.expression(name).empty();

            std::optional<double> low;
            std::optional<double> high;
            if (t.hasRange) {
                low = t.low;
                high = t.high;
            } else {
                low = number(node.paramTagValue(name, "min").value_or(""));
                high = number(node.paramTagValue(name, "max").value_or(""));
                float limit = 0.0f;
                if (!low && node.floatMinimum(name, limit)) {
                    low = double(limit);
                }
                if (!high && node.floatMaximum(name, limit)) {
                    high = double(limit);
                }
            }
            double rate = t.rate.value_or(number(node.paramTagValue(name, "unit").value_or("")).value_or(1.0));
            const std::string quantity = node.paramTagValue(name, "quantity").value_or("");
            if (low == 0.0 && high == 1.0) {
                entry.scale = 100.0;
                entry.unit = "%";
                entry.digits = 0;
            } else if (quantity == "length") {
                entry.unit = " pt";
                entry.digits = 1;
            } else if (quantity == "angle") {
                entry.unit = "\xC2\xB0";
                entry.digits = 0;
            } else {
                entry.digits = rate >= 1.0 ? 0 : 2;
            }
            entry.scale = t.scale.value_or(entry.scale);
            entry.unit = t.unit.value_or(entry.unit);
            entry.digits = t.digits.value_or(entry.digits);
            if (low) {
                entry.minimum = *low * entry.scale;
            }
            if (high) {
                entry.maximum = *high * entry.scale;
            }
            entry.rate = std::fabs(rate) * entry.scale;
            if (t.snaps) {
                for (double snap : *t.snaps) {
                    entry.snaps.push_back(snap * entry.scale);
                }
            }
            return entry;
        }

        // A Text node's kerning (of a gap named later) or font.
        ScrubEntry textEntry(const NodeRef& ref, const ScrubTemplate& t) {
            const bool font = t.param == "font";
            ScrubEntry entry;
            if (t.param == AppearanceNode::stopsParam) {
                entry.key = t.key;
                entry.node = ref;
                entry.param = t.param;
                entry.part = t.part;
                entry.channel = ScrubEntry::Channel::Stop;
                entry.label = t.name.value_or("Stop");
                entry.scale = 100.0;
                entry.rate = t.rate.value_or(0.003) * 100.0;
                entry.minimum = 0.0;
                entry.maximum = 100.0;
                entry.unit = t.unit.value_or("%");
                entry.digits = t.digits.value_or(0);
                for (const double snap : t.snaps.value_or(std::vector<double>())) {
                    entry.snaps.push_back(snap * 100.0);
                }
                return entry;
            }
            entry.key = t.key;
            entry.node = ref;
            entry.param = t.param;
            entry.part = t.part;
            entry.channel = font ? ScrubEntry::Channel::Font : ScrubEntry::Channel::Kerning;
            entry.label = t.name.value_or(font ? "Font" : "Kerning");
            entry.rate = t.rate.value_or(1.0);
            if (font) {
                entry.choices = textfonts::families();
                entry.minimum = 0.0;
                entry.maximum = entry.choices.empty() ? 0.0 : double(entry.choices.size() - 1);
                return entry;
            }
            if (t.hasRange) {
                entry.minimum = t.low;
                entry.maximum = t.high;
            }
            entry.unit = t.unit.value_or("");
            entry.digits = t.digits.value_or(0);
            entry.snaps = t.snaps.value_or(std::vector<double>());
            return entry;
        }

        bool isStringParam(const jitnodes::Node& node, const std::string& name) {
            const std::vector<std::string> names = scrubStringParams(node);
            return std::find(names.begin(), names.end(), name) != names.end();
        }

        ScrubEntry entryFrom(const jitnodes::Node& node, const NodeRef& ref, const ScrubTemplate& t) {
            if (t.channel != ScrubEntry::Channel::Value) {
                return colorEntry(node, ref, t);
            }
            return isStringParam(node, t.param) ? textEntry(ref, t) : valueEntry(node, ref, t);
        }

        // Whether the node has what the template names: a float parameter, a text's kerning or font, or a kind:color group with r, g and b.
        bool fits(const jitnodes::Node& node, const ScrubTemplate& t) {
            if (t.channel == ScrubEntry::Channel::Value) {
                const std::vector<std::string> names = node.floatNames();
                return std::find(names.begin(), names.end(), t.param) != names.end() || isStringParam(node, t.param);
            }
            swatchlinks::Channels channels;
            return swatchlinks::channels(node, t.param, channels);
        }

        std::string lowerCase(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        const std::pair<ScrubParts, const char*> kPartNames[] = {{ScrubParts::Outline, "outline"}, {ScrubParts::Fill, "fill"},
                                                                 {ScrubParts::Both, "both"},       {ScrubParts::Gap, "gap"},
                                                                 {ScrubParts::Glyph, "glyph"},     {ScrubParts::Text, "text"}};

    }

    ScrubParts defaultScrubParts(const std::string& nodeType) {
        return nodeType == strokeNodeType ? ScrubParts::Outline
               : nodeType == fillNodeType ? ScrubParts::Fill
               : nodeType == textNodeType ? ScrubParts::Text
                                          : ScrubParts::Both;
    }

    bool scrubShowsOn(ScrubParts shows, ShapePart part) {
        switch (part) {
            case ShapePart::Outline:
                return shows == ScrubParts::Outline || shows == ScrubParts::Both;
            case ShapePart::Fill:
                return shows == ScrubParts::Fill || shows == ScrubParts::Both;
            case ShapePart::Gap:
                return shows == ScrubParts::Gap || shows == ScrubParts::Text;
            case ShapePart::Glyph:
                return shows == ScrubParts::Glyph || shows == ScrubParts::Text || shows == ScrubParts::Fill || shows == ScrubParts::Both;
            case ShapePart::None:
                break;
        }
        return false;
    }

    bool scrubPartsMeet(ScrubParts a, ScrubParts b) {
        for (const ShapePart part : {ShapePart::Outline, ShapePart::Fill, ShapePart::Gap, ShapePart::Glyph}) {
            if (scrubShowsOn(a, part) && scrubShowsOn(b, part)) {
                return true;
            }
        }
        return false;
    }

    const char* scrubPartsName(ScrubParts parts) {
        for (const auto& [part, name] : kPartNames) {
            if (part == parts) {
                return name;
            }
        }
        return "";
    }

    std::optional<ScrubParts> scrubPartsNamed(const std::string& name) {
        for (const auto& [part, known] : kPartNames) {
            if (name == known) {
                return part;
            }
        }
        return std::nullopt;
    }

    std::vector<std::string> scrubStringParams(const jitnodes::Node& node) {
        if (node.typeName() == fillNodeType || node.typeName() == strokeNodeType) {
            return {AppearanceNode::stopsParam};
        }
        return node.typeName() == textNodeType ? std::vector<std::string>{"font", "kerning"} : std::vector<std::string>();
    }

    void ScrubEntry::chooseStop(const GraphDocument& document, std::size_t index) {
        const auto* look = document.hasNode(node) ? dynamic_cast<const AppearanceNode*>(&document.node(node)) : nullptr;
        const Gradient::Stops stops = look != nullptr ? look->stopsAt(document.time()) : Gradient::Stops();
        if (channel != Channel::Stop || stops.empty()) {
            return;
        }
        stop = (std::min)(index, stops.size() - 1);
        if (Gradient::Kind(int(std::lround(look->getFloat("paint")))) == Gradient::Kind::Points) {
            label = "Reach";
            minimum = Gradient::kLeastRadius * scale;
            maximum = Gradient::kMostRadius * scale;
            return;
        }
        minimum = stop > 0 ? stops[stop - 1].offset * scale : 0.0;
        maximum = stop + 1 < stops.size() ? stops[stop + 1].offset * scale : scale;
    }

    double ScrubEntry::fit(double value, bool snap) const {
        if (snap && !snaps.empty()) {
            value = *std::min_element(snaps.begin(), snaps.end(), [value](double a, double b) { return std::fabs(a - value) < std::fabs(b - value); });
        }
        if (minimum) {
            value = std::max(value, *minimum);
        }
        if (maximum) {
            value = std::min(value, *maximum);
        }
        if (channel == Channel::Kerning || channel == Channel::Font) {
            value = std::round(value);
        }
        return value;
    }

    std::string ScrubEntry::format(double value) const {
        if (channel == Channel::Font) {
            const double index = std::round(value);
            return index >= 0.0 && index < double(choices.size()) ? choices[std::size_t(index)] : std::string();
        }
        char text[64];
        std::snprintf(text, sizeof(text), "%.*f%s", digits, value, unit.c_str());
        return text;
    }

    namespace {

        std::vector<ScrubEntry> ownEntries(const jitnodes::Node& node, const NodeRef& ref) {
            std::vector<ScrubEntry> entries;
            for (const std::string& name : node.floatNames()) {
                for (const std::string& tag : node.paramTags(name)) {
                    const char key = keyOf(tag);
                    if (key == 0) {
                        continue;
                    }
                    if (const std::optional<ScrubTemplate> own = tagTemplate(node, name, key)) {
                        entries.push_back(entryFrom(node, ref, *own));
                    }
                }
            }
            return entries;
        }

    }

    std::vector<ScrubEntry> ownScrubEntries(const GraphDocument& document, const NodeRef& shape) {
        std::vector<ScrubEntry> entries;
        for (const NodeRef& ref : shapeChainOf(document, shape)) {
            for (ScrubEntry& entry : ownEntries(document.node(ref), ref)) {
                entries.push_back(std::move(entry));
            }
        }
        return entries;
    }

    std::vector<ScrubEntry> scrubEntriesOf(const GraphDocument& document, const NodeRef& ref) {
        if (!document.hasNode(ref)) {
            return std::vector<ScrubEntry>();
        }
        const jitnodes::Node& node = document.node(ref);
        std::vector<ScrubEntry> entries = ownEntries(node, ref);
        const ScrubTypes* types = document.scrubTypes();
        const auto type = types != nullptr ? types->find(node.typeName()) : ScrubTypes::const_iterator();
        if (types == nullptr || type == types->end()) {
            return entries;
        }
        const std::size_t own = entries.size();
        for (const ScrubTemplate& t : type->second) {
            const auto ownEnd = entries.begin() + std::ptrdiff_t(own);
            if (t.key == 0 || !fits(node, t) || std::any_of(entries.begin(), ownEnd, [&t](const ScrubEntry& e) { return e.key == t.key; })) {
                continue;
            }
            entries.push_back(entryFrom(node, ref, t));
        }
        return entries;
    }

    ScrubEntry scrubEntryFrom(const jitnodes::Node& node, const ScrubTemplate& t) {
        return entryFrom(node, NodeRef(), t);
    }

    std::string ScrubTemplate::id() const {
        switch (channel) {
            case ScrubEntry::Channel::Value:
            case ScrubEntry::Channel::Kerning:
            case ScrubEntry::Channel::Font:
            case ScrubEntry::Channel::Stop:
                return param;
            case ScrubEntry::Channel::Hue:
                return param + "_hue";
            case ScrubEntry::Channel::Saturation:
                return param + "_saturation";
            case ScrubEntry::Channel::Brightness:
                return param + "_brightness";
        }
        return param;
    }

    std::string ownScrubKeys(const jitnodes::Node& node, const std::string& name) {
        std::string keys;
        swatchlinks::Channels channels;
        if (!node.hasFloat(name) && swatchlinks::channels(node, name, channels)) {
            for (const char want : {'H', 'S', 'B'}) {
                for (const std::string& param : {channels.r, channels.g, channels.b}) {
                    const std::vector<std::string>& tags = node.paramTags(param);
                    if (keys.find(want) == std::string::npos &&
                        std::any_of(tags.begin(), tags.end(), [want](const std::string& tag) { return keyOf(tag) == want; })) {
                        keys += want;
                    }
                }
            }
            return keys;
        }
        if (!node.hasFloat(name)) {
            return keys;
        }
        for (const std::string& tag : node.paramTags(name)) {
            if (const char key = keyOf(tag)) {
                return std::string(1, key);
            }
        }
        return keys;
    }

    std::string setOwnScrubKeys(GraphDocument& document, const NodeRef& ref, const std::string& name, const std::string& typed) {
        if (!document.hasNode(ref)) {
            return "no such node";
        }
        const jitnodes::Node& node = document.node(ref);
        std::string keys;
        for (const char c : typed) {
            if (c != ' ') {
                keys += char(std::toupper(static_cast<unsigned char>(c)));
            }
        }
        swatchlinks::Channels channels;
        const bool group = !node.hasFloat(name) && swatchlinks::channels(node, name, channels);
        if (!group && !node.hasFloat(name)) {
            return "the node has no number parameter or colour '" + name + "'";
        }
        std::vector<std::string> owners = group ? std::vector<std::string>{channels.r, channels.g, channels.b} : std::vector<std::string>{name};
        if (group) {
            std::string ordered;
            for (const char c : keys) {
                if (c != 'H' && c != 'S' && c != 'B') {
                    return "a colour takes H (hue), S (saturation) or B (brightness), not '" + std::string(1, c) + "'";
                }
                if (ordered.find(c) == std::string::npos) {
                    ordered += c;
                }
            }
            keys.clear();
            for (const char want : {'H', 'S', 'B'}) {
                if (ordered.find(want) != std::string::npos) {
                    keys += want;
                }
            }
        } else if (keys.size() > 1 || (keys.size() == 1 && !std::isalnum(static_cast<unsigned char>(keys[0])))) {
            return "a key is one letter or digit";
        }
        std::map<std::string, std::vector<std::string>> paramTags;
        for (const std::string& param : node.floatNames()) {
            const bool mine = std::find(owners.begin(), owners.end(), param) != owners.end();
            std::vector<std::string> tags;
            for (const std::string& tag : node.userParamTags(param)) {
                const char key = keyOf(tag);
                if (key != 0 && !mine && keys.find(key) != std::string::npos) {
                    return "the node's " + param + " already has the key " + std::string(1, key);
                }
                if (key == 0 || !mine) {
                    tags.push_back(tag);
                }
            }
            if (param == owners.front()) {
                for (const char key : keys) {
                    tags.push_back(scrubPrefix + std::string(1, key));
                }
            }
            paramTags[param] = tags;
        }
        try {
            document.setGraphTags(ref, node.tags(), paramTags);
        } catch (const std::exception& error) {
            return error.what();
        }
        return std::string();
    }

    namespace {

        // A text's weight or width goes as far as its font does, or nowhere.
        void keepToAxis(const jitnodes::Node& text, ScrubEntry& entry) {
            const bool weight = entry.param == "weight";
            const TextStyle style = textStyleOf(text);
            for (const TextAxis& axis : textfonts::axes(style)) {
                if (axis.tag == (weight ? "wght" : "wdth")) {
                    entry.minimum = axis.lowest * entry.scale;
                    entry.maximum = axis.highest * entry.scale;
                    return;
                }
            }
            const std::string font = textfonts::available(style.font) ? style.font : textfonts::substitute();
            entry.refusal = font + (weight ? " has no weight to set: use Bold, or a variable font" : " has no width to set: use a variable font that has one");
        }

        // Bold is a weight of its own: what is scrubbed is the weight that shows.
        bool isTextWeight(const jitnodes::Node& node, const ScrubEntry& entry) {
            return entry.channel == ScrubEntry::Channel::Value && entry.param == "weight" && node.typeName() == textNodeType;
        }

        // Of a fill or stroke: the colour's numbers only for one colour, the gradient's for a gradient, those that count.
        bool countsNow(const jitnodes::Node& node, const ScrubEntry& entry) {
            const auto* look = dynamic_cast<const AppearanceNode*>(&node);
            if (look == nullptr) {
                return true;
            }
            const bool gradient = look->hasGradient();
            if (entry.isColor()) {
                return !gradient;
            }
            const Gradient::Kind kind = Gradient::Kind(int(std::lround(look->getFloat("paint"))));
            if (entry.channel == ScrubEntry::Channel::Stop) {
                return gradient && kind != Gradient::Kind::Function;
            }
            const bool along = look->hasFloat("alongStroke") && look->getFloat("alongStroke") >= 0.5f;
            if (entry.param == "angle") {
                return gradient && !along && kind != Gradient::Kind::Points && kind != Gradient::Kind::Function &&
                       Gradient::Axis(int(std::lround(look->getFloat("axis")))) == Gradient::Axis::Angle;
            }
            if (entry.param == "aspect") {
                return gradient && !along && kind == Gradient::Kind::Radial;
            }
            return true;
        }

    }

    std::vector<ScrubEntry> scrubEntries(const GraphDocument& document, const NodeRef& node, ShapePart part) {
        std::vector<ScrubEntry> entries;
        if (part == ShapePart::None) {
            return entries;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, node);
        const auto visible = [&](const char* type) {
            return std::any_of(chain.begin(), chain.end(), [&](const NodeRef& ref) {
                const jitnodes::Node& look = document.node(ref);
                return look.typeName() == type && look.getFloat("visible") != 0.0f;
            });
        };
        const bool strokeOnly = part == ShapePart::Glyph && !visible(fillNodeType) && visible(strokeNodeType);
        for (const NodeRef& ref : chain) {
            const jitnodes::Node& chained = document.node(ref);
            for (ScrubEntry& entry : scrubEntriesOf(document, ref)) {
                ScrubParts shows = entry.part == ScrubParts::Default ? defaultScrubParts(chained.typeName()) : entry.part;
                if (strokeOnly && (shows == ScrubParts::Outline || shows == ScrubParts::Fill)) {
                    shows = shows == ScrubParts::Outline ? ScrubParts::Fill : ScrubParts::Outline;
                }
                if (!scrubShowsOn(shows, part) || !countsNow(chained, entry)) {
                    continue;
                }
                if (chained.typeName() == textNodeType && entry.param == "leading" && textLayoutOf(chained).lines.size() < 2) {
                    entry.refusal = "Leading needs two lines";
                }
                if (chained.typeName() == textNodeType && (entry.param == "weight" || entry.param == "fontWidth")) {
                    keepToAxis(chained, entry);
                }
                entries.erase(std::remove_if(entries.begin(), entries.end(), [&entry](const ScrubEntry& e) { return e.key == entry.key; }), entries.end());
                entries.push_back(std::move(entry));
            }
        }
        return entries;
    }

    namespace {

        constexpr const char* const transformType = "transform";

        bool isTransformEntry(const ScrubEntry& entry) {
            return entry.channel == ScrubEntry::Channel::Value && jitnodes::isTransformParam(entry.param);
        }

        // Adds `entry` unless an entry already there has its key.
        void addNew(std::vector<ScrubEntry>& entries, ScrubEntry entry) {
            if (std::none_of(entries.begin(), entries.end(), [&entry](const ScrubEntry& e) { return e.key == entry.key; })) {
                entries.push_back(std::move(entry));
            }
        }

    }

    std::vector<ScrubEntry> scrubEntries(const GraphDocument& document, const NodeRef& node, ShapePart part, TransformMode mode) {
        std::vector<ScrubEntry> entries = scrubEntries(document, node, part);
        std::vector<ScrubEntry> local;
        for (auto it = entries.begin(); it != entries.end();) {
            if (isTransformEntry(*it) && document.hasNode(it->node) && document.node(it->node).typeName() == transformType) {
                it->transform = ScrubEntry::Transform::Local;
                if (mode == TransformMode::Object) {
                    local.push_back(*it);
                    it = entries.erase(it);
                    continue;
                }
            }
            ++it;
        }
        if (mode == TransformMode::Local || part == ShapePart::None || part == ShapePart::Gap) {
            return entries;
        }
        const NodeRef object = transformObjectOf(document, node, TransformMode::Object);
        if (!object.valid() || !document.hasNode(object)) {
            return entries;
        }
        const jitnodes::Node& objectNode = document.node(object);
        std::vector<ScrubEntry> moved;
        for (ScrubEntry& entry : scrubEntriesOf(document, object)) {
            if (isTransformEntry(entry)) {
                addNew(moved, std::move(entry));
            }
        }
        for (ScrubEntry entry : local) {
            entry.node = object;
            entry.expression = !objectNode.expression(entry.param).empty();
            addNew(moved, std::move(entry));
        }
        const ScrubTypes* types = document.scrubTypes();
        const auto type = types != nullptr ? types->find(transformType) : ScrubTypes::const_iterator();
        if (types != nullptr && type != types->end()) {
            for (const ScrubTemplate& t : type->second) {
                if (t.key == 0 || t.channel != ScrubEntry::Channel::Value || !jitnodes::isTransformParam(t.param) || !objectNode.hasFloat(t.param)) {
                    continue;
                }
                ScrubEntry entry = scrubEntryFrom(objectNode, t);
                entry.node = object;
                addNew(moved, std::move(entry));
            }
        }
        for (ScrubEntry& entry : moved) {
            entry.transform = ScrubEntry::Transform::Object;
            entries.erase(std::remove_if(entries.begin(), entries.end(), [&entry](const ScrubEntry& e) { return e.key == entry.key; }), entries.end());
            entries.push_back(std::move(entry));
        }
        return entries;
    }

    newui::Color scrubColor(GraphDocument& document, const ScrubEntry& entry) {
        swatchlinks::Channels channels;
        if (!document.hasNode(entry.node) || !swatchlinks::channels(document.node(entry.node), entry.param, channels)) {
            return newui::Color();
        }
        jitnodes::Network& network = document.networkOf(entry.node.scope);
        const auto read = [&](const std::string& name) { return network.paramValue(entry.node.id, name); };
        return newui::Color(read(channels.r), read(channels.g), read(channels.b), channels.a.empty() ? 1.0f : read(channels.a));
    }

    double scrubValue(GraphDocument& document, const ScrubEntry& entry) {
        if (!document.hasNode(entry.node)) {
            return 0.0;
        }
        switch (entry.channel) {
            case ScrubEntry::Channel::Value: {
                double value = double(document.networkOf(entry.node.scope).paramValue(entry.node.id, entry.param));
                if (isTextWeight(document.node(entry.node), entry)) {
                    TextStyle style = textStyleOf(document.node(entry.node));
                    style.weight = value;
                    value = weightOf(style);
                }
                value *= entry.scale;
                const bool axis = document.node(entry.node).typeName() == textNodeType && (entry.param == "weight" || entry.param == "fontWidth");
                return axis ? entry.fit(value, false) : value;   // a font draws no weight outside its range
            }
            case ScrubEntry::Channel::Hue:
                return double(scrubColor(document, entry).toHSV().h);
            case ScrubEntry::Channel::Saturation:
                return double(scrubColor(document, entry).toHSV().s) * 100.0;
            case ScrubEntry::Channel::Brightness:
                return double(scrubColor(document, entry).toHSV().v) * 100.0;
            case ScrubEntry::Channel::Stop: {
                const auto* look = dynamic_cast<const AppearanceNode*>(&document.node(entry.node));
                const Gradient::Stops stops = look != nullptr ? look->stopsAt(document.time()) : Gradient::Stops();
                if (entry.stop >= stops.size()) {
                    return 0.0;
                }
                const bool points = look->gradientAt(document.time()).kind == Gradient::Kind::Points;
                return (points ? Gradient::pointOf(stops[entry.stop]).radius : stops[entry.stop].offset) * entry.scale;
            }
            case ScrubEntry::Channel::Kerning:
                return entry.character ? kerningAt(kerningFromText(document.node(entry.node).getString(entry.param)), *entry.character) : 0.0;
            case ScrubEntry::Channel::Font: {
                const std::string name = lowerCase(document.node(entry.node).getString(entry.param));
                const auto at = std::find_if(entry.choices.begin(), entry.choices.end(), [&name](const std::string& each) { return lowerCase(each) == name; });
                return at == entry.choices.end() ? 0.0 : double(at - entry.choices.begin());
            }
        }
        return 0.0;
    }

    void writeScrubValue(GraphDocument& document, const ScrubEntry& entry, double value, const newui::HSVColor& start) {
        if (!document.hasNode(entry.node)) {
            return;
        }
        if (entry.channel == ScrubEntry::Channel::Kerning || entry.channel == ScrubEntry::Channel::Font) {
            jitnodes::Node& text = document.node(entry.node);
            std::string words = entry.format(value);
            if (entry.channel == ScrubEntry::Channel::Kerning) {
                words = text.getString(entry.param);
                if (entry.character) {
                    words = kerningToText(kerningWith(kerningFromText(words), *entry.character, value));
                }
            }
            if (words != text.getString(entry.param) && (!words.empty() || entry.channel == ScrubEntry::Channel::Kerning)) {
                text.setString(entry.param, words);
                document.networkOf(entry.node.scope).markDirty(entry.node.id);
            }
            return;
        }
        if (entry.channel == ScrubEntry::Channel::Stop) {
            const auto* look = dynamic_cast<const AppearanceNode*>(&document.node(entry.node));
            Gradient::Stops stops = look != nullptr ? look->stopsAt(document.time()) : Gradient::Stops();
            if (entry.stop < stops.size()) {
                GradientStop& changed = stops[entry.stop];
                if (look->gradientAt(document.time()).kind == Gradient::Kind::Points) {
                    changed = Gradient::pointOf(changed);
                    changed.radius = std::clamp(value / entry.scale, Gradient::kLeastRadius, Gradient::kMostRadius);
                } else {
                    changed.offset = std::clamp(value / entry.scale, 0.0, 1.0);
                }
                document.setGradientStopsLive(entry.node, stops);
            }
            return;
        }
        if (!entry.isColor()) {
            document.writeGraphFloat(entry.node, entry.param, float(value / entry.scale));
            if (isTextWeight(document.node(entry.node), entry) && document.node(entry.node).getFloat("bold") >= 0.5f) {
                document.writeGraphFloat(entry.node, "bold", 0.0f);
            }
            return;
        }
        swatchlinks::Channels channels;
        if (!swatchlinks::channels(document.node(entry.node), entry.param, channels)) {
            return;
        }
        newui::HSVColor hsv = start;
        if (entry.channel == ScrubEntry::Channel::Hue) {
            hsv.h = float(std::fmod(value, 360.0));
        } else if (entry.channel == ScrubEntry::Channel::Saturation) {
            hsv.s = float(value / 100.0);
        } else {
            hsv.v = float(value / 100.0);
        }
        const newui::Color color = newui::Color::fromHSV(hsv);
        for (const auto& [param, channel] : {std::make_pair(&channels.r, color.r), std::make_pair(&channels.g, color.g), std::make_pair(&channels.b, color.b)}) {
            const std::string why = document.refuseGraphFloat(entry.node, *param, channel);
            if (!why.empty()) {
                document.refuseLayerWrite(why);
            }
        }
        document.writeGraphFloat(entry.node, channels.r, color.r);
        document.writeGraphFloat(entry.node, channels.g, color.g);
        document.writeGraphFloat(entry.node, channels.b, color.b);
        swatchlinks::untie(document.node(entry.node), entry.param);
    }

}
