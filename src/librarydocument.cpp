#include "curvy/librarydocument.h"

#include "curvy/inputassetlibrary.h"

#include <jitnodes/graph/assetDefinition.h>
#include <jitnodes/graph/assetLibrary.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace curvy {

    LibraryDocument::LibraryDocument(std::filesystem::path assetFolder, std::filesystem::path graphFile)
        : assetFolder_(std::move(assetFolder)), graphFile_(std::move(graphFile)) {}

    bool LibraryDocument::loadGraph() {
        std::error_code ignored;
        if (!std::filesystem::exists(graphFile_, ignored)) {
            return true;
        }
        return load(graphFile_.u8string());
    }

    bool LibraryDocument::saveGraph() {
        std::error_code ignored;
        std::filesystem::create_directories(graphFile_.parent_path(), ignored);
        return save(graphFile_.u8string());
    }

    std::vector<NodeRef> LibraryDocument::subnets() const {
        std::vector<NodeRef> found;
        const jitnodes::Network& net = network();
        for (jitnodes::NodeId id : net.nodeIds()) {
            if (net.node(id).childNetwork() != nullptr) {
                found.push_back(NodeRef(id));
            }
        }
        return found;
    }

    std::string LibraryDocument::assetOf(const NodeRef& subnet) const {
        if (!hasNode(subnet)) {
            return {};
        }
        const std::string prefix = kTagPrefix;
        for (const std::string& tag : node(subnet).tags()) {
            if (tag.compare(0, prefix.size(), prefix) == 0) {
                return tag.substr(prefix.size());
            }
        }
        return {};
    }

    NodeRef LibraryDocument::subnetOf(const std::string& type) const {
        for (const NodeRef& subnet : subnets()) {
            if (assetOf(subnet) == type) {
                return subnet;
            }
        }
        return NodeRef();
    }

    std::string LibraryDocument::sanitize(const std::string& name) {
        std::string type;
        for (char c : name) {
            type.push_back(std::isalnum(static_cast<unsigned char>(c)) ? c : '_');
        }
        if (type.empty() || std::isdigit(static_cast<unsigned char>(type[0]))) {
            type = "input" + type;
        }
        return type;
    }

    NodeRef LibraryDocument::newAsset(const std::string& name) {
        if (name.empty()) {
            throw std::runtime_error("an asset needs a name");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::Network& net = network();
        const jitnodes::NodeId id = net.addNode("subnet", net.uniqueName(name));
        jitnodes::Network* inner = net.node(id).childNetwork();
        const jitnodes::NodeId input = inner->addNode("subnetInput", "stroke");
        inner->node(input).setFloat("index", 0.0f);
        inner->setDisplayNode(input);
        commitGraphEdit(before, "New input asset");
        return NodeRef(id);
    }

    std::string LibraryDocument::publish(const NodeRef& subnet, const std::string& typeName) {
        message_.clear();
        if (!hasNode(subnet) || node(subnet).childNetwork() == nullptr) {
            return message_ = "Select a subnet first";
        }
        const std::string type = typeName.empty() ? (assetOf(subnet).empty() ? sanitize(node(subnet).name()) : assetOf(subnet)) : typeName;
        const std::string problem = InputAssetLibrary::publish(networkOf(subnet.scope), subnet.id, type, assetFolder_);
        if (!problem.empty()) {
            return message_ = problem;
        }
        const std::string tag = std::string(kTagPrefix) + type;
        if (assetOf(subnet) != tag.substr(std::string(kTagPrefix).size())) {
            const jitnodes::GraphSnapshot before = snapshotGraph();
            std::vector<std::string> tags;
            for (const std::string& existing : node(subnet).tags()) {
                if (existing.compare(0, std::string(kTagPrefix).size(), kTagPrefix) != 0) {
                    tags.push_back(existing);
                }
            }
            tags.push_back(tag);
            node(subnet).setTags(tags);
            commitGraphEdit(before, "Publish input asset");
        }
        return {};
    }

    std::string LibraryDocument::revert(const NodeRef& subnet) {
        message_.clear();
        const std::string type = assetOf(subnet);
        if (type.empty()) {
            return message_ = "This subnet has not been published";
        }
        try {
            const jitnodes::AssetDefinition definition = jitnodes::AssetLibrary::instance().definition(type);
            const jitnodes::GraphSnapshot before = snapshotGraph();
            definition.applyTo(networkOf(subnet.scope), subnet.id);
            commitGraphEdit(before, "Revert input asset");
        } catch (const std::exception& problem) {
            return message_ = problem.what();
        }
        return {};
    }

    NodeRef LibraryDocument::duplicate(const NodeRef& subnet) {
        message_.clear();
        if (!hasNode(subnet) || node(subnet).childNetwork() == nullptr) {
            message_ = "Select a subnet first";
            return NodeRef();
        }
        try {
            jitnodes::AssetDefinition definition = jitnodes::AssetDefinition::fromNode(network(), subnet.id, "duplicateScratch");
            const jitnodes::GraphSnapshot before = snapshotGraph();
            jitnodes::Network& net = network();
            const jitnodes::NodeId id = net.addNode("subnet", net.uniqueName(node(subnet).name()));
            definition.applyTo(net, id);
            commitGraphEdit(before, "Duplicate input asset");
            return NodeRef(id);
        } catch (const std::exception& problem) {
            message_ = problem.what();
            return NodeRef();
        }
    }

    NodeRef LibraryDocument::openAsset(const std::string& type) {
        message_.clear();
        const NodeRef existing = subnetOf(type);
        if (existing.valid()) {
            return existing;
        }
        if (!jitnodes::AssetLibrary::instance().has(type)) {
            message_ = "The input asset " + type + " is not installed";
            return NodeRef();
        }
        try {
            const jitnodes::AssetDefinition definition = jitnodes::AssetLibrary::instance().definition(type);
            const jitnodes::GraphSnapshot before = snapshotGraph();
            jitnodes::Network& net = network();
            const jitnodes::NodeId id = net.addNode("subnet", net.uniqueName(definition.label.empty() ? type : definition.label));
            definition.applyTo(net, id);
            net.node(id).setTags({std::string(kTagPrefix) + type});
            commitGraphEdit(before, "Open input asset");
            return NodeRef(id);
        } catch (const std::exception& problem) {
            message_ = problem.what();
            return NodeRef();
        }
    }

    std::string LibraryDocument::restoreDefault(const std::filesystem::path& shippedFolder, const std::string& type) {
        if (!InputAssetLibrary::restoreDefault(shippedFolder, assetFolder_, type)) {
            return message_ = "There is no shipped asset called " + type;
        }
        const NodeRef subnet = subnetOf(type);
        return subnet.valid() ? revert(subnet) : std::string();
    }

}
