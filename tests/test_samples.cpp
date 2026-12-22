#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/pagesnapshot.h"
#include "testowner.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>

using curvy::NodeRef;
using curvy::SketchDocument;

namespace {

    class SampleFiles : public ::testing::Test {
    protected:
        static std::filesystem::path samples() {
            return std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples";
        }

        static std::string soundFile() { return (samples() / "layersAndGroups.curvy").u8string(); }
        static std::string damagedFile() { return (samples() / "layersAndGroupsDamaged.curvy").u8string(); }

        static void build(SketchDocument& document) {
            document.newBlank("Layers and groups", 595.0f, 842.0f);
            document.buildSampleLayers();
        }

        static curvy::ObjectNode& object(SketchDocument& document, const NodeRef& ref) { return static_cast<curvy::ObjectNode&>(document.node(ref)); }
    };

}

// Run with --gtest_also_run_disabled_tests --gtest_filter=*WriteTheSampleFiles to rewrite the two files in Resources/samples.
TEST_F(SampleFiles, DISABLED_WriteTheSampleFiles) {
    TestOwner owner;
    auto& sound = *owner.make<SketchDocument>();
    build(sound);
    ASSERT_TRUE(sound.save(soundFile()));

    auto& damaged = *owner.make<SketchDocument>();
    build(damaged);
    const std::vector<NodeRef> layers = damaged.childrenOf();
    const NodeRef group2 = damaged.childrenOf(layers[0])[1];
    curvy::ObjectNode& broken = object(damaged, group2);
    broken.network().removeNode(broken.mergeId());
    curvy::ObjectNode& unwired = object(damaged, layers[1]);
    unwired.network().setDisplayNode(unwired.network().inputOf(unwired.mergeId(), 0));
    ASSERT_TRUE(damaged.save(damagedFile()));
}

TEST_F(SampleFiles, everyShippedFileIsWhatTheWriterWritesForIt) {
    std::vector<std::filesystem::path> files{std::filesystem::path(__FILE__).parent_path() / "data" / "largeDocument.curvy"};
    for (const auto& entry : std::filesystem::directory_iterator(samples())) {
        if (entry.path().extension() == ".curvy") {
            files.push_back(entry.path());
        }
    }
    EXPECT_GE(files.size(), 10u);
    for (const std::filesystem::path& file : files) {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());   // git may check the files out with CRLF
        const std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(file.u8string());
        ASSERT_TRUE(info) << file.filename().u8string();
        TestOwner owner;
        auto& document = *owner.make<SketchDocument>();
        ASSERT_TRUE(document.load(file.u8string())) << file.filename().u8string() << ": " << document.lastError();
        EXPECT_EQ(document.artboards().size(), 1u) << file.filename().u8string();
        const SketchDocument::FileStamp stamp{info->appVersion, info->saved};
        std::string written = document.fileText(file.u8string(), &stamp);
        // The writer embeds the installed definition of an asset, which may be newer than the file's.
        for (std::string* part : {&text, &written}) {
            const std::size_t assets = part->find("\n    assets: [");
            const std::size_t end = assets != std::string::npos ? part->find("\n    fps:", assets) : assets;
            if (end != std::string::npos) {
                part->erase(assets, end - assets);
            }
        }
        const auto differs = std::mismatch(text.begin(), text.end(), written.begin(), written.end());
        const std::size_t at = std::size_t(differs.first - text.begin()), from = at > 60 ? at - 60 : 0;
        EXPECT_TRUE(text == written) << file.filename().u8string() << " at " << at << "\n  file:    " << text.substr(from, 160) << "\n  written: " << written.substr(from, 160);
    }
}

TEST_F(SampleFiles, theSoundFileLoadsWithNoProblems) {
    TestOwner owner;
    auto& document = *owner.make<SketchDocument>();
    ASSERT_TRUE(document.load(soundFile())) << document.lastError();
    EXPECT_TRUE(document.objectProblems().empty());
    const std::vector<NodeRef> layers = document.childrenOf();
    ASSERT_EQ(layers.size(), 3u);
    EXPECT_EQ(document.node(layers[0]).name(), "Layer1");
    EXPECT_EQ(document.childrenOf(layers[0]).size(), 2u);
    EXPECT_EQ(document.childrenOf(layers[1]).size(), 1u);
    EXPECT_EQ(document.childrenOf(layers[2]).size(), 1u);
}

TEST_F(SampleFiles, theDamagedFileIsFlaggedAndRepairsOnRequest) {
    TestOwner owner;
    auto& document = *owner.make<SketchDocument>();
    ASSERT_TRUE(document.load(damagedFile())) << document.lastError();
    EXPECT_EQ(document.objectProblems().size(), 2u);
    document.repairObjectProblems();
    EXPECT_TRUE(document.objectProblems().empty());
    for (const NodeRef& layer : document.childrenOf()) {
        EXPECT_TRUE(object(document, layer).validate().empty());
        for (const NodeRef& group : document.childrenOf(layer)) {
            EXPECT_TRUE(object(document, group).validate().empty());
        }
    }
}
