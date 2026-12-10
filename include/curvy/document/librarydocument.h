#pragma once

#include "curvy/document/graphdocument.h"
#include "curvy/document/noderef.h"

#include <jitnodes/graph/assetDefinition.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace curvy {

    // The editing workspace of the input asset library: a graph of its own (never part of a user's document) whose root holds one subnet per
    // asset being made or changed. Publishing a subnet writes its `.asset.json` into the library folder and registers it, so brushes can use it;
    // the subnet remembers which asset it was published as by the tag `inputAsset:<type>`. The graph is saved as `library.curvy` beside the
    // `assets` folder. Every change is one undo step.
    // @reflect ignore=true
    class LibraryDocument : public GraphDocument {
    public:
        static constexpr const char* kTagPrefix = "inputAsset:";

        // `assetFolder`: where published .asset.json files go (userassetlibrary::userFolder). `graphFile`: where the library graph is kept.
        LibraryDocument(std::filesystem::path assetFolder, std::filesystem::path graphFile);

        const std::filesystem::path& assetFolder() const { return assetFolder_; }
        const std::filesystem::path& graphFile() const { return graphFile_; }

        // Reads the graph file when it exists (false when it does not read); an absent file leaves an empty graph.
        bool loadGraph();
        bool saveGraph();

        // The subnets of the root graph.
        std::vector<NodeRef> subnets() const;
        // The asset type a subnet was published as; empty when it was not.
        std::string assetOf(const NodeRef& subnet) const;
        // The subnet that was published as `type`; invalid when there is none.
        NodeRef subnetOf(const std::string& type) const;

        // A new subnet `name` (made unique) holding a `subnetInput` called "stroke" that is also its output: the smallest asset, which passes the
        // stroke through. One undo step. Throws std::runtime_error for an empty name.
        NodeRef newAsset(const std::string& name);
        // Publishes the subnet as asset `type` (letters, digits and underscore; the subnet's name when empty) with category Input: writes the
        // file, registers it and tags the subnet. Returns "" or why it refused. Republishing bumps the asset's version.
        std::string publish(const NodeRef& subnet, const std::string& type = "");
        // Puts the registered definition of the published asset back into the subnet, dropping what was changed since. One undo step.
        std::string revert(const NodeRef& subnet);
        // A new subnet with the same contents as `subnet` (not published, no tag); returns it, or an invalid ref and the reason in lastMessage().
        NodeRef duplicate(const NodeRef& subnet);
        const std::string& lastMessage() const { return message_; }

        // True when strokes would not see what the subnet holds now: it was never published, or its nodes or parameters differ from the
        // registered asset. Where the nodes sit in the graph does not count.
        bool hasUnpublishedChanges(const NodeRef& subnet) const;
        // The root subnets with unpublished changes.
        std::vector<NodeRef> unpublished() const;
        // The root subnet "Publish" means: the one holding the selected node (or being it), else the one the view is inside, else the only
        // one with unpublished changes. Invalid when none of these says.
        NodeRef publishTarget(const NodeRef& selected, std::uint32_t viewScope) const;

        // The subnet that edits the installed asset `type`: the one already published as it, or a new one filled from the registered
        // definition and tagged (one undo step). Invalid, with the reason in lastMessage(), when the asset is not installed.
        NodeRef openAsset(const std::string& type);

        // Copies the shipped file of the asset over the user's copy and registers it; the subnet, when there is one, follows (revert).
        std::string restoreDefault(const std::filesystem::path& shippedFolder, const std::string& type);

    private:
        static std::string sanitize(const std::string& name);
        // What publishing would change about an asset, as text: its graph and parameters, with node places and ids evened out.
        static std::string contentsOf(const jitnodes::AssetDefinition& definition);
        static void evenOut(jitnodes::Network& network, std::uint32_t& nextUid);

        std::filesystem::path assetFolder_;
        std::filesystem::path graphFile_;
        std::string message_;
    };

}
