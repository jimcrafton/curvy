#include "curvy/document/sketchdocument.h"

#include "curvy/document/flarenode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>

namespace curvy {

    using jitnodes::NodeId;

    NodeRef SketchDocument::lightNodeOf(const NodeRef& object) const {
        const ObjectNode* shape = hasNode(object) ? objecttree::asShapeObject(node(object)) : nullptr;
        if (shape != nullptr) {
            for (const NodeId id : shape->network().nodeIds()) {
                if (shape->network().node(id).typeName() == lightNodeType) {
                    return NodeRef(scopeOfSubnet(object), id);
                }
            }
        }
        return kNoNode;
    }

    std::vector<NodeRef> SketchDocument::lights() {
        std::vector<NodeRef> found;
        const std::function<void(const NodeRef&)> walk = [&](const NodeRef& parent) {
            for (const NodeRef& item : itemsOf(parent)) {
                if (isLight(item)) {
                    found.push_back(item);
                } else if (objecttree::asContainer(node(item)) != nullptr) {
                    walk(item);
                }
            }
        };
        for (const NodeRef& layer : childrenOf()) {
            walk(layer);
        }
        return found;
    }

    Light SketchDocument::light(const NodeRef& object) const {
        const NodeRef inner = lightNodeOf(object);
        if (!inner.valid()) {
            throw std::runtime_error("that is not a light");
        }
        const auto value = [&](const char* name) { return double(networkOf(inner.scope).paramValueQuiet(inner.id, name)); };
        Light light;
        light.x = value("x");
        light.y = value("y");
        light.colour = newui::Color(float(value("r")), float(value("g")), float(value("b")), 1.0f);
        light.brightness = value("brightness");
        light.depth = double(networkOf(object.scope).paramValueQuiet(object.id, "depth"));
        return light;
    }

    NodeRef SketchDocument::addLight(const NodeRef& object, const Light& light, const std::string& label) {
        requireUnlocked();
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a light goes into a layer or a group");
        }
        for (const double value : {light.x, light.y, light.depth, light.brightness, double(light.colour.r), double(light.colour.g), double(light.colour.b)}) {
            if (!std::isfinite(value)) {
                throw std::runtime_error("a light's values are finite numbers");
            }
        }
        std::string text = label.empty() ? std::string() : trimmedLabel(label);
        if (text.empty()) {
            std::set<std::string> taken;
            for (const NodeRef& other : lights()) {
                taken.insert(objectLabel(node(other)));
            }
            int number = 1;
            do {
                text = "Light " + std::to_string(number++);
            } while (taken.count(text) != 0);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        ObjectNode& holder = objecttree::addShapeObject(owner->network(), owner->mergeId(), identifierOf(text));
        if (text != holder.name()) {
            holder.addTag(std::string(labelTagKey) + ":" + text);
        }
        holder.setFloat("depth", float(light.depth));
        jitnodes::Network& chain = holder.network();
        const NodeId id = chain.addNode(lightNodeType, objecttree::geometryNameOf(holder));
        jitnodes::Node& inner = chain.node(id);
        inner.setFloat("x", float(light.x));
        inner.setFloat("y", float(light.y));
        inner.setFloat("r", light.colour.r);
        inner.setFloat("g", light.colour.g);
        inner.setFloat("b", light.colour.b);
        inner.setFloat("brightness", std::clamp(float(light.brightness), -10.0f, 10.0f));
        chain.setDisplayNode(id);
        const NodeRef made(scopeOfSubnet(object), holder.id());
        commitGraphEdit(before, "Add Light");
        return made;
    }

    void SketchDocument::mendAfterRename(const NodeRef& ref, const std::string& oldName, const std::string& oldLabel) {
        if (!isLight(ref)) {
            return;
        }
        const std::string name = node(ref).name(), label = objectLabel(node(ref));
        for (const NodeId id : network().nodeIds()) {
            jitnodes::Node& flare = network().node(id);
            if (flare.typeName() != flareNodeType) {
                continue;
            }
            const std::string wanted = flare.getString("light");
            if (wanted == oldLabel || wanted == oldName) {
                flare.setString("light", wanted == oldLabel ? label : name);
                network().markDirty(id);
            }
        }
        // The names are on the picture's result, so it has to be made again.
        const NodeRef inner = lightNodeOf(ref);
        networkOf(inner.scope).markDirty(inner.id);
    }

}
