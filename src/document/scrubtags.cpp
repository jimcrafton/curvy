#include "curvy/document/scrubtags.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/graphdocument.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/swatchpalettes.h"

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

        ScrubEntry colorEntry(const jitnodes::Node& node, const NodeRef& ref, const std::string& group, char key) {
            ScrubEntry entry;
            entry.key = key;
            entry.node = ref;
            entry.param = group;
            entry.minimum = 0.0;
            swatchlinks::Channels channels;
            if (swatchlinks::channels(node, group, channels)) {
                entry.expression = !node.expression(channels.r).empty() || !node.expression(channels.g).empty() || !node.expression(channels.b).empty();
            }
            if (key == 'H') {
                entry.channel = ScrubEntry::Channel::Hue;
                entry.label = "Hue";
                entry.maximum = 360.0;
                entry.rate = 1.0;
                entry.unit = "\xC2\xB0";
                entry.snaps = {0, 60, 120, 180, 240, 300, 360};
            } else {
                entry.channel = key == 'S' ? ScrubEntry::Channel::Saturation : ScrubEntry::Channel::Brightness;
                entry.label = key == 'S' ? "Saturation" : "Brightness";
                entry.maximum = 100.0;
                entry.rate = 0.3;
                entry.unit = "%";
                entry.snaps = key == 'S' ? std::vector<double>{0, 25, 50, 75, 100} : std::vector<double>{25, 50, 75, 90};
            }
            return entry;
        }

        ScrubEntry valueEntry(const jitnodes::Node& node, const NodeRef& ref, const std::string& name, char key) {
            ScrubEntry entry;
            entry.key = key;
            entry.node = ref;
            entry.param = name;
            entry.label = node.paramTagValue(name, "scrubName").value_or(capitalised(name));
            entry.expression = !node.expression(name).empty();

            std::optional<double> low;
            std::optional<double> high;
            if (const auto range = node.paramTagValue(name, "scrubRange")) {
                const std::vector<std::string> sides = commaParts(*range);
                if (sides.size() == 2) {
                    low = number(sides[0]);
                    high = number(sides[1]);
                }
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
            double rate = number(node.paramTagValue(name, "scrubRate").value_or("")).value_or(number(node.paramTagValue(name, "unit").value_or("")).value_or(1.0));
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
            if (low) {
                entry.minimum = *low * entry.scale;
            }
            if (high) {
                entry.maximum = *high * entry.scale;
            }
            entry.rate = std::fabs(rate) * entry.scale;
            if (const auto snaps = node.paramTagValue(name, "snaps")) {
                for (const std::string& part : commaParts(*snaps)) {
                    if (const auto snap = number(part)) {
                        entry.snaps.push_back(*snap * entry.scale);
                    }
                }
            }
            return entry;
        }

        bool isLook(const jitnodes::Node& node, ShapePart part) {
            return node.typeName() == (part == ShapePart::Fill ? fillNodeType : strokeNodeType);
        }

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
        return value;
    }

    std::string ScrubEntry::format(double value) const {
        char text[64];
        std::snprintf(text, sizeof(text), "%.*f%s", digits, value, unit.c_str());
        return text;
    }

    std::vector<ScrubEntry> scrubEntriesOf(const GraphDocument& document, const NodeRef& ref) {
        std::vector<ScrubEntry> entries;
        if (!document.hasNode(ref)) {
            return entries;
        }
        const jitnodes::Node& node = document.node(ref);
        for (const std::string& name : node.floatNames()) {
            const bool colorChannel = node.paramTagValue(name, "kind").value_or("") == "color";
            const std::string channel = node.paramTagValue(name, "channel").value_or("");
            const std::string group = node.paramTagValue(name, "group").value_or("");
            for (const std::string& tag : node.paramTags(name)) {
                const char key = keyOf(tag);
                if (key == 0) {
                    continue;
                }
                if (colorChannel && (channel == "r" || channel == "g" || channel == "b")) {
                    if ((key == 'H' || key == 'S' || key == 'B') && !group.empty()) {
                        entries.push_back(colorEntry(node, ref, group, key));
                    }
                    continue;
                }
                entries.push_back(valueEntry(node, ref, name, key));
            }
        }
        return entries;
    }

    std::vector<ScrubEntry> scrubEntries(const GraphDocument& document, const NodeRef& node, ShapePart part) {
        std::vector<ScrubEntry> entries;
        if (part == ShapePart::None) {
            return entries;
        }
        const ShapePart other = part == ShapePart::Fill ? ShapePart::Outline : ShapePart::Fill;
        for (const NodeRef& ref : shapeChainOf(document, node)) {
            if (isLook(document.node(ref), other)) {
                continue;
            }
            for (ScrubEntry& entry : scrubEntriesOf(document, ref)) {
                entries.erase(std::remove_if(entries.begin(), entries.end(), [&entry](const ScrubEntry& e) { return e.key == entry.key; }), entries.end());
                entries.push_back(std::move(entry));
            }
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
            case ScrubEntry::Channel::Value:
                return double(document.networkOf(entry.node.scope).paramValue(entry.node.id, entry.param)) * entry.scale;
            case ScrubEntry::Channel::Hue:
                return double(scrubColor(document, entry).toHSV().h);
            case ScrubEntry::Channel::Saturation:
                return double(scrubColor(document, entry).toHSV().s) * 100.0;
            case ScrubEntry::Channel::Brightness:
                return double(scrubColor(document, entry).toHSV().v) * 100.0;
        }
        return 0.0;
    }

    void writeScrubValue(GraphDocument& document, const ScrubEntry& entry, double value, const newui::HSVColor& start) {
        if (!document.hasNode(entry.node)) {
            return;
        }
        if (!entry.isColor()) {
            document.writeGraphFloat(entry.node, entry.param, float(value / entry.scale));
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
        document.writeGraphFloat(entry.node, channels.r, color.r);
        document.writeGraphFloat(entry.node, channels.g, color.g);
        document.writeGraphFloat(entry.node, channels.b, color.b);
        swatchlinks::untie(document.node(entry.node), entry.param);
    }

}
