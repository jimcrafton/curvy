#include "curvy/document/artboardnode.h"

#include "curvy/document/objectnode.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace curvy {

    using jitnodes::Network;
    using jitnodes::NodeId;

    ArtboardNode::ArtboardNode() : Node(artboardNodeType, 0) {
        const Artboard defaults;
        declareFloat("x", float(defaults.rect.x));
        declareFloat("y", float(defaults.rect.y));
        declareFloat("width", float(defaults.rect.w));
        declareFloat("height", float(defaults.rect.h));
        declareFloat("bgR", defaults.background.r);
        declareFloat("bgG", defaults.background.g);
        declareFloat("bgB", defaults.background.b);
        declareFloat("bgAlpha", defaults.background.a);
        declareFloat("bleed", float(defaults.bleed));
        for (const char* length : {"x", "y", "width", "height", "bleed"}) {
            tagParam(length, "quantity:length");
        }
        tagParam("width", "min:1");
        tagParam("height", "min:1");
        tagParam("bleed", "min:0");
        for (const char* channel : {"bgR", "bgG", "bgB", "bgAlpha"}) {
            tagParam(channel, "group:background");
            tagParam(channel, "kind:color");
            tagParam(channel, "unit:0.01");
            tagParam(channel, "min:0");
            tagParam(channel, "max:1");
        }
        tagParam("bgR", "channel:r");
        tagParam("bgG", "channel:g");
        tagParam("bgB", "channel:b");
        tagParam("bgAlpha", "channel:a");
    }

    jitnodes::GeometryHandle ArtboardNode::cook(jitnodes::CookContext&, const std::vector<jitnodes::GeometryHandle>&) {
        return std::make_shared<const jitnodes::Geometry>();
    }

    namespace {

        int orderOf(const jitnodes::Node& node) {
            int order = std::numeric_limits<int>::max();
            if (const std::optional<std::string> text = node.tagValue(artboardOrderKey)) {
                int value = 0;
                const char* end = text->data() + text->size();
                if (std::from_chars(text->data(), end, value).ptr == end && !text->empty()) {
                    order = value;
                }
            }
            return order;
        }

        // The node's tags with the one of this key replaced (dropped when `value` is empty).
        void replaceTag(jitnodes::Node& node, const std::string& key, const std::string& value) {
            std::vector<std::string> tags;
            for (const std::string& tag : node.tags()) {
                if (tag.rfind(key + ":", 0) != 0) {
                    tags.push_back(tag);
                }
            }
            if (!value.empty()) {
                tags.push_back(key + ":" + value);
            }
            node.setTags(std::move(tags));
        }

        double valueOf(const Network& root, const jitnodes::Node& node, const char* name) {
            try {
                return double(root.paramValueQuiet(node.id(), name));
            } catch (const std::exception&) {
                return double(node.baseFloat(name));
            }
        }

    }

    bool artboards::isArtboard(const Network& root, NodeId id) {
        return id != jitnodes::invalidNodeId && root.hasNode(id) && root.node(id).typeName() == artboardNodeType;
    }

    std::vector<NodeId> artboards::idsOf(const Network& root) {
        std::vector<std::pair<int, NodeId>> found;
        for (const NodeId id : root.nodeIds()) {
            const jitnodes::Node& node = root.node(id);
            if (node.typeName() == artboardNodeType) {
                found.emplace_back(orderOf(node), id);
            }
        }
        std::sort(found.begin(), found.end());
        std::vector<NodeId> ids;
        ids.reserve(found.size());
        for (const auto& entry : found) {
            ids.push_back(entry.second);
        }
        return ids;
    }

    NodeId artboards::named(const Network& root, const std::string& name) {
        const std::vector<NodeId> all = idsOf(root);
        const auto labelled = std::find_if(all.begin(), all.end(), [&](NodeId id) { return objectLabel(root.node(id)) == name; });
        if (labelled != all.end()) {
            return *labelled;
        }
        const NodeId node = root.findNode(name);
        return isArtboard(root, node) ? node : jitnodes::invalidNodeId;
    }

    Artboard artboards::read(const Network& root, NodeId id) {
        if (!isArtboard(root, id)) {
            throw std::runtime_error("no such artboard");
        }
        const jitnodes::Node& node = root.node(id);
        const auto value = [&](const char* name) { return valueOf(root, node, name); };
        Artboard artboard;
        artboard.node = id;
        artboard.rect = BLRect(value("x"), value("y"), (std::max)(value("width"), 1.0), (std::max)(value("height"), 1.0));
        artboard.background = newui::Color(float(value("bgR")), float(value("bgG")), float(value("bgB")), float(value("bgAlpha")));
        artboard.bleed = (std::max)(value("bleed"), 0.0);
        return artboard;
    }

    NodeId artboards::add(Network& root, const BLRect& rect, const newui::Color& background, const std::string& label) {
        std::vector<NodeId> order = idsOf(root);
        std::string text = label;
        for (std::size_t number = order.size() + 1; text.empty(); ++number) {
            const std::string wanted = "Artboard " + std::to_string(number);
            const bool taken = std::any_of(order.begin(), order.end(), [&](NodeId id) { return objectLabel(root.node(id)) == wanted; });
            if (!taken) {
                text = wanted;
            }
        }
        const NodeId id = root.addNode(artboardNodeType, root.uniqueName(identifierOf(text)));
        jitnodes::Node& node = root.node(id);
        node.setFloat("x", float(rect.x));
        node.setFloat("y", float(rect.y));
        node.setFloat("width", float((std::max)(rect.w, 1.0)));
        node.setFloat("height", float((std::max)(rect.h, 1.0)));
        node.setFloat("bgR", background.r);
        node.setFloat("bgG", background.g);
        node.setFloat("bgB", background.b);
        node.setFloat("bgAlpha", background.a);
        if (text != node.name()) {
            replaceTag(node, labelTagKey, text);
        }
        order.push_back(id);
        setOrder(root, order);
        return id;
    }

    void artboards::setOrder(Network& root, const std::vector<NodeId>& order) {
        for (std::size_t i = 0; i < order.size(); ++i) {
            replaceTag(root.node(order[i]), artboardOrderKey, std::to_string(i + 1));
        }
    }

    void artboards::setLabel(Network& root, NodeId id, const std::string& label) {
        jitnodes::Node& node = root.node(id);
        const std::string wanted = identifierOf(label);
        if (wanted != node.name()) {
            root.renameNode(id, root.uniqueName(wanted));
        }
        replaceTag(node, labelTagKey, label != node.name() ? label : std::string());
    }

    void registerArtboardNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "An artboard: the rectangle, background and bleed a render or an export shows";
            info.author = "curvy";
            jitnodes::NodeRegistry::instance().registerType(artboardNodeType, [] { return std::make_unique<ArtboardNode>(); }, info);
        });
    }

}
