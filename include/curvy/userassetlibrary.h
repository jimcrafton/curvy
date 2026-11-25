#pragma once

#include <jitnodes/graph/assetLibrary.h>
#include <jitnodes/graph/network.h>

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace curvy {

    // The input assets: jitnodes assets of category `Input` whose first input receives a stroke (a polyline with the attributes of
    // InputAttributePipeline) and whose output is the stroke a shape is made from. They live in the user's library folder beside the settings
    // file, seeded from the ones shipped in Resources/inputassets (a file that is already there is never overwritten), and are installed into
    // jitnodes' AssetLibrary like any other asset.
    // @reflect ignore=true
    class UserAssetLibrary {
    public:
        static constexpr const char* kCategory = "Input";

        // <folder of the settings file>/library/assets
        static std::filesystem::path userFolder(const std::string& settingsFile);
        // Copies the *.asset.json of `shipped` that are missing from `user`; returns how many were copied. A missing `shipped` copies nothing.
        static std::size_t seedDefaults(const std::filesystem::path& shipped, const std::filesystem::path& user);
        // Installs every asset of `folder`; returns the first problem ("" when all loaded) and, when given, how many were installed.
        static std::string load(const std::filesystem::path& folder, std::size_t* installed = nullptr);
        // The installed input assets by name.
        static std::vector<jitnodes::AssetEntry> list();
        static bool isInputAsset(const jitnodes::AssetEntry& entry);
        // Copies the shipped file of asset `name` over the user's copy (the "Restore default" action); false when the shipped folder has none.
        static bool restoreDefault(const std::filesystem::path& shipped, const std::filesystem::path& user, const std::string& name);

        // Letters, digits and underscore, not starting with a digit.
        static bool validType(const std::string& type);
        // Publishes the subnet `id` of `net` as the input asset `type` into `folder` (writes the file and registers it; the version goes one above
        // the registered one). An asset that is already registered keeps its category; a new one gets `newCategory`. Returns "" or why it refused.
        static std::string publish(const jitnodes::Network& net, jitnodes::NodeId id, const std::string& type, const std::filesystem::path& folder,
                                   const std::string& newCategory = kCategory);
        // Puts the registered definition of `type` back into the subnet. Returns "" or why it refused.
        static std::string revert(jitnodes::Network& net, jitnodes::NodeId id, const std::string& type);
        // Copies the installed asset `type` as `newType` (a file in `folder`, registered under the new name, its own version 1). Returns "" or why not.
        static std::string duplicate(const std::string& type, const std::string& newType, const std::filesystem::path& folder);

        // The folders the running editor uses, set at startup so scripts can publish and restore without a window. Empty until set.
        static void setFolders(const std::filesystem::path& user, const std::filesystem::path& shipped);
        static const std::filesystem::path& activeUserFolder();
        static const std::filesystem::path& activeShippedFolder();
    };

}
