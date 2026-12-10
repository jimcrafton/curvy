#include "curvy/document/userassetlibrary.h"

#include <jitnodes/graph/assetDefinition.h>

#include <algorithm>
#include <cctype>
#include <system_error>

namespace curvy {

    namespace fs = std::filesystem;

    namespace {

        bool isAssetFile(const fs::path& file) {
            const std::string name = file.filename().u8string();
            return name.size() > 11 && name.compare(name.size() - 11, 11, ".asset.json") == 0;
        }

    }

    fs::path userassetlibrary::userFolder(const std::string& settingsFile) {
        return fs::u8path(settingsFile).parent_path() / "library" / "assets";
    }

    std::size_t userassetlibrary::seedDefaults(const fs::path& shipped, const fs::path& user) {
        std::error_code ignored;
        if (!fs::is_directory(shipped, ignored)) {
            return 0;
        }
        fs::create_directories(user, ignored);
        std::size_t copied = 0;
        for (const fs::directory_entry& entry : fs::directory_iterator(shipped, ignored)) {
            if (!entry.is_regular_file() || !isAssetFile(entry.path())) {
                continue;
            }
            const fs::path target = user / entry.path().filename();
            if (fs::exists(target, ignored)) {
                continue;
            }
            if (fs::copy_file(entry.path(), target, ignored)) {
                ++copied;
            }
        }
        return copied;
    }

    std::string userassetlibrary::load(const fs::path& folder, std::size_t* installed) {
        return jitnodes::AssetLibrary::instance().installDirectory(folder.u8string(), installed);
    }

    bool userassetlibrary::isInputAsset(const jitnodes::AssetEntry& entry) {
        return entry.category == kCategory && entry.inputs >= 1;
    }

    std::vector<jitnodes::AssetEntry> userassetlibrary::list() {
        std::vector<jitnodes::AssetEntry> found;
        for (const jitnodes::AssetEntry& entry : jitnodes::AssetLibrary::instance().list()) {
            if (isInputAsset(entry)) {
                found.push_back(entry);
            }
        }
        return found;
    }

    bool userassetlibrary::validType(const std::string& type) {
        if (type.empty() || std::isdigit(static_cast<unsigned char>(type[0]))) {
            return false;
        }
        return std::all_of(type.begin(), type.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; });
    }

    std::string userassetlibrary::publish(const jitnodes::Network& net, jitnodes::NodeId id, const std::string& type, const fs::path& folder,
                                           const std::string& newCategory) {
        if (!validType(type)) {
            return "'" + type + "' is not a valid asset name (letters, digits and underscore)";
        }
        try {
            jitnodes::AssetDefinition definition = jitnodes::AssetDefinition::fromNode(net, id, type);
            definition.category = newCategory;
            if (definition.label.empty()) {
                definition.label = net.node(id).name();
            }
            if (jitnodes::AssetLibrary::instance().has(type)) {
                const jitnodes::AssetDefinition& registered = jitnodes::AssetLibrary::instance().definition(type);
                definition.version = std::max(definition.version, registered.version);
                definition.category = registered.category;
            }
            std::error_code ignored;
            fs::create_directories(folder, ignored);
            jitnodes::AssetLibrary::instance().save(definition, (folder / (type + ".asset.json")).u8string());
        } catch (const std::exception& problem) {
            return problem.what();
        }
        return {};
    }

    std::string userassetlibrary::revert(jitnodes::Network& net, jitnodes::NodeId id, const std::string& type) {
        try {
            if (!jitnodes::AssetLibrary::instance().has(type)) {
                return "The asset " + type + " is not installed";
            }
            jitnodes::AssetLibrary::instance().definition(type).applyTo(net, id);
        } catch (const std::exception& problem) {
            return problem.what();
        }
        return {};
    }

    std::string userassetlibrary::duplicate(const std::string& type, const std::string& newType, const fs::path& folder) {
        if (!validType(newType)) {
            return "'" + newType + "' is not a valid asset name (letters, digits and underscore)";
        }
        if (jitnodes::AssetLibrary::instance().has(newType) || jitnodes::NodeRegistry::instance().has(newType)) {
            return "There is already a node or asset called " + newType;
        }
        try {
            if (!jitnodes::AssetLibrary::instance().has(type)) {
                return "The asset " + type + " is not installed";
            }
            jitnodes::AssetDefinition definition = jitnodes::AssetLibrary::instance().definition(type);
            definition.name = newType;
            definition.version = 1;
            definition.source.clear();
            std::error_code ignored;
            fs::create_directories(folder, ignored);
            jitnodes::AssetLibrary::instance().save(definition, (folder / (newType + ".asset.json")).u8string());
        } catch (const std::exception& problem) {
            return problem.what();
        }
        return {};
    }

    namespace {

        fs::path& userFolderStore() {
            static fs::path folder;
            return folder;
        }

        fs::path& shippedFolderStore() {
            static fs::path folder;
            return folder;
        }

    }

    void userassetlibrary::setFolders(const fs::path& user, const fs::path& shipped) {
        userFolderStore() = user;
        shippedFolderStore() = shipped;
    }

    const fs::path& userassetlibrary::activeUserFolder() {
        return userFolderStore();
    }

    const fs::path& userassetlibrary::activeShippedFolder() {
        return shippedFolderStore();
    }

    bool userassetlibrary::restoreDefault(const fs::path& shipped, const fs::path& user, const std::string& name) {
        const std::string file = name + ".asset.json";
        std::error_code error;
        if (!fs::is_regular_file(shipped / file, error)) {
            return false;
        }
        fs::create_directories(user, error);
        fs::copy_file(shipped / file, user / file, fs::copy_options::overwrite_existing, error);
        if (error) {
            return false;
        }
        jitnodes::AssetLibrary::instance().installFile((user / file).u8string());
        return true;
    }

}
