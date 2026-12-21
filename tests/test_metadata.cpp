#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include "curvy/document/documentmetadata.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/settings.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

using curvy::DocumentMetadata;
using curvy::GeoLocation;
using curvy::MetadataFieldType;
using curvy::SketchDocument;
using Text = curvy::SketchDocument::MetadataText;

namespace {

    class Metadata : public ::testing::Test {
    protected:
        void SetUp() override {
            path_ = curvytest::tempFile("curvy_test_metadata.curvy");
            file_ = path_.u8string();
            std::filesystem::remove(path_);
            doc_.newBlank("Meta", 200.0f, 100.0f);
        }

        void TearDown() override { std::filesystem::remove(path_); }

        std::string text() const {
            std::ifstream in(path_, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            return buffer.str();
        }

        // Fills every field.
        void fill() {
            doc_.setMetadataText(Text::Title, "Évening sky");
            doc_.setAuthors({"Ann", "", "Bo"});
            doc_.setMetadataText(Text::Description, "Clouds at dusk");
            doc_.setKeywords({"sky", "clouds"});
            doc_.setMetadataText(Text::Copyright, "(c) 2026 Ann");
            doc_.setMetadataText(Text::Licence, "CC BY 4.0");
            doc_.setCustomField("client", MetadataFieldType::Text, "Acme");
            doc_.setCustomField("hours", MetadataFieldType::Number, "12.50");
            doc_.setCustomField("due", MetadataFieldType::Date, "2027-01-31");
            doc_.setCustomField("accent", MetadataFieldType::Color, "#FF8800");
            doc_.setLocation(GeoLocation{48.8584, 2.2945, 35.0, "Paris"});
        }

        std::filesystem::path path_;
        std::string file_;
        TestOwner owner_;
        SketchDocument& doc_ = *owner_.make<SketchDocument>();
    };

    curvy::ScriptResult runOn(SketchDocument& document, const std::string& code) {
        return curvytest::sharedConsole().run(code, &document);
    }

}

TEST(MetadataValues, CustomFieldValuesAreStoredInOneFormPerType) {
    EXPECT_EQ("12.5", curvy::normalisedFieldValue(MetadataFieldType::Number, "12.50"));
    EXPECT_EQ("0.1", curvy::normalisedFieldValue(MetadataFieldType::Number, "0.1"));
    EXPECT_EQ("-3", curvy::normalisedFieldValue(MetadataFieldType::Number, "-3"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Number, "12 apples"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Number, "inf"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Number, ""));
    EXPECT_EQ("2024-02-29", curvy::normalisedFieldValue(MetadataFieldType::Date, "2024-02-29"));
    EXPECT_EQ("2026-12-20T10:00:00Z", curvy::normalisedFieldValue(MetadataFieldType::Date, "2026-12-20T10:00:00Z"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Date, "2023-02-29"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Date, "2026-13-01"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Date, "20/12/2026"));
    EXPECT_EQ("#ff8800", curvy::normalisedFieldValue(MetadataFieldType::Color, "#FF8800"));
    EXPECT_EQ("#ff880080", curvy::normalisedFieldValue(MetadataFieldType::Color, "#ff880080"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Color, "ff8800"));
    EXPECT_FALSE(curvy::normalisedFieldValue(MetadataFieldType::Color, "#ff88zz"));
    EXPECT_EQ("anything", curvy::normalisedFieldValue(MetadataFieldType::Text, "anything"));
}

TEST(MetadataValues, LocationsOutOfRangeAreRefused) {
    EXPECT_TRUE(curvy::locationProblem(GeoLocation{-90.0, 180.0, std::nullopt, ""}).empty());
    EXPECT_FALSE(curvy::locationProblem(GeoLocation{90.5, 0.0, std::nullopt, ""}).empty());
    EXPECT_FALSE(curvy::locationProblem(GeoLocation{0.0, -181.0, std::nullopt, ""}).empty());
    EXPECT_FALSE(curvy::locationProblem(GeoLocation{0.0, 0.0, std::numeric_limits<double>::infinity(), ""}).empty());
}

TEST_F(Metadata, ANewDocumentHasNoneButTheDefaultAuthor) {
    EXPECT_EQ(DocumentMetadata(), doc_.metadata());
    EXPECT_EQ(0, doc_.savedFormatVersion());
    EXPECT_TRUE(doc_.savedAppVersion().empty());
    doc_.newBlank("Authored", 100.0f, 100.0f, 72.0f, curvy::ColorSpace::RGB, newui::Color(1.0f, 1.0f, 1.0f, 1.0f), curvy::DocumentUnits(), "Ann");
    EXPECT_EQ(std::vector<std::string>{"Ann"}, doc_.metadata().authors);
    EXPECT_FALSE(doc_.isModified());
    EXPECT_FALSE(doc_.undoStack().canUndo()) << "the default author is the starting state, not an edit";
}

TEST_F(Metadata, EachEditIsOneUndoStepAndMarksTheDocumentModified) {
    int heard = 0;
    doc_.onMetadataChanged += [&heard](SketchDocument&) {
        ++heard;
        return newui::SyncReturn::Handled;
    };
    doc_.setMetadataText(Text::Title, "Sky");
    EXPECT_TRUE(doc_.isModified());
    EXPECT_EQ("Change Title", doc_.undoStack().undoDescription());
    doc_.setAuthors({"Ann"});
    EXPECT_EQ("Change Authors", doc_.undoStack().undoDescription());
    doc_.setCustomField("hours", MetadataFieldType::Number, "3");
    doc_.setLocation(GeoLocation{1.0, 2.0, std::nullopt, ""});
    EXPECT_EQ("Change Location", doc_.undoStack().undoDescription());
    EXPECT_EQ(4, heard);

    doc_.undoStack().undo();
    EXPECT_FALSE(doc_.metadata().location);
    doc_.undoStack().undo();
    EXPECT_EQ(nullptr, doc_.metadata().field("hours"));
    doc_.undoStack().undo();
    EXPECT_TRUE(doc_.metadata().authors.empty());
    doc_.undoStack().undo();
    EXPECT_TRUE(doc_.metadata().title.empty());
    EXPECT_EQ(8, heard);
    doc_.undoStack().redo();
    EXPECT_EQ("Sky", doc_.metadata().title);

    const std::size_t depth = doc_.undoStack().depth();
    doc_.setMetadataText(Text::Title, "Sky");
    EXPECT_EQ(depth, doc_.undoStack().depth()) << "no change, no step";
}

TEST_F(Metadata, ListsDropEmptyNamesAndCustomFieldsKeepTheirPlace) {
    doc_.setKeywords({"a", " ", "", "b"});
    EXPECT_EQ((std::vector<std::string>{"a", "b"}), doc_.metadata().keywords);
    doc_.setCustomField("one", MetadataFieldType::Text, "1");
    doc_.setCustomField("two", MetadataFieldType::Text, "2");
    doc_.setCustomField("one", MetadataFieldType::Number, "1.0");
    ASSERT_EQ(2u, doc_.metadata().custom.size());
    EXPECT_EQ("one", doc_.metadata().custom[0].name);
    EXPECT_EQ(MetadataFieldType::Number, doc_.metadata().custom[0].type);
    EXPECT_EQ("1", doc_.metadata().custom[0].value);
    doc_.removeCustomField("one");
    EXPECT_EQ("Remove Field one", doc_.undoStack().undoDescription());
    EXPECT_EQ(1u, doc_.metadata().custom.size());
}

TEST_F(Metadata, BadValuesAreRefusedWithoutAStep) {
    const std::size_t depth = doc_.undoStack().depth();
    EXPECT_THROW(doc_.setCustomField("", MetadataFieldType::Text, "x"), std::invalid_argument);
    EXPECT_THROW(doc_.setCustomField("due", MetadataFieldType::Date, "soon"), std::invalid_argument);
    EXPECT_THROW(doc_.removeCustomField("missing"), std::invalid_argument);
    EXPECT_THROW(doc_.setLocation(GeoLocation{100.0, 0.0, std::nullopt, ""}), std::invalid_argument);
    EXPECT_EQ(depth, doc_.undoStack().depth());
    EXPECT_FALSE(doc_.isModified());
}

TEST_F(Metadata, EveryFieldIsSavedAndLoaded) {
    fill();
    ASSERT_TRUE(doc_.save(file_));
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_)) << loaded.lastError();
    EXPECT_EQ(doc_.metadata(), loaded.metadata());
    const DocumentMetadata& meta = loaded.metadata();
    EXPECT_EQ("Évening sky", meta.title);
    EXPECT_EQ((std::vector<std::string>{"Ann", "Bo"}), meta.authors);
    EXPECT_EQ("12.5", meta.field("hours")->value);
    EXPECT_EQ("#ff8800", meta.field("accent")->value);
    ASSERT_TRUE(meta.location);
    EXPECT_EQ(48.8584, meta.location->latitude);
    EXPECT_EQ(35.0, meta.location->altitude);
    EXPECT_EQ("Paris", meta.location->placeName);
    EXPECT_EQ(curvy::kCurvyFileVersion, loaded.savedFormatVersion());
    EXPECT_FALSE(loaded.savedAppVersion().empty());
    EXPECT_FALSE(loaded.isModified());
}

TEST_F(Metadata, TheFieldsAreInTheMetaBlockAndEmptyOnesAreLeftOut) {
    doc_.setMetadataText(Text::Title, "Sky");
    ASSERT_TRUE(doc_.save(file_));
    const std::string content = text();
    const std::size_t meta = content.find("meta"), title = content.find("title"), document = content.find("document");
    EXPECT_LT(meta, title);
    EXPECT_LT(title, document);
    EXPECT_EQ(std::string::npos, content.find("authors"));
    EXPECT_EQ(std::string::npos, content.find("location"));
    EXPECT_EQ(std::string::npos, content.find("licence"));
}

TEST_F(Metadata, AFileWithoutMetadataOpensWithNone) {
    ASSERT_TRUE(doc_.save(file_));
    std::string content = text();
    for (const char* key : {"created", "modified"}) {
        const std::size_t at = content.find(std::string(key) + ":");
        ASSERT_NE(std::string::npos, at) << key;
        const std::size_t end = content.find('\n', at);
        content.erase(at, end - at + 1);
    }
    {
        std::ofstream out(path_, std::ios::binary | std::ios::trunc);
        out << content;
    }
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_)) << loaded.lastError() << "\n" << content;
    EXPECT_EQ(DocumentMetadata(), loaded.metadata());
}

TEST_F(Metadata, BadEntriesInTheFileAreDropped) {
    ASSERT_TRUE(doc_.save(file_));
    std::string content = text();
    const std::size_t meta = content.find("meta: {");
    ASSERT_NE(std::string::npos, meta) << content;
    content.insert(meta + 7, "authors: ['Ann', 3], custom: [{name: 'n', type: 'number', value: 'many'}, {name: 'c', type: 'color', value: '#00ff00'}], "
                             "location: {latitude: 300, longitude: 0}, title: 5, ");
    {
        std::ofstream out(path_, std::ios::binary | std::ios::trunc);
        out << content;
    }
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_)) << loaded.lastError();
    EXPECT_EQ(std::vector<std::string>{"Ann"}, loaded.metadata().authors);
    ASSERT_EQ(1u, loaded.metadata().custom.size());
    EXPECT_EQ("c", loaded.metadata().custom[0].name);
    EXPECT_FALSE(loaded.metadata().location);
    EXPECT_TRUE(loaded.metadata().title.empty());
}

TEST_F(Metadata, CreatedIsSetOnceAndModifiedOnEverySave) {
    ASSERT_TRUE(doc_.save(file_));
    const std::string created = doc_.metadata().created;
    EXPECT_EQ(20u, created.size()) << created;
    EXPECT_EQ(created, doc_.metadata().modified);
    EXPECT_EQ(curvy::kCurvyFileVersion, doc_.savedFormatVersion());

    doc_.setMetadataText(Text::Title, "Again");
    ASSERT_TRUE(doc_.save(file_));
    EXPECT_EQ(created, doc_.metadata().created);
    EXPECT_GE(doc_.metadata().modified, created);

    doc_.undoStack().undo();
    EXPECT_EQ(created, doc_.metadata().created) << "undoing an edit keeps the dates the saves set";
    EXPECT_FALSE(doc_.metadata().modified.empty());
}

TEST_F(Metadata, ACopyDoesNotStampTheDocument) {
    ASSERT_TRUE(doc_.saveCopy(file_));
    EXPECT_TRUE(doc_.metadata().created.empty());
    EXPECT_TRUE(doc_.metadata().modified.empty());
    EXPECT_EQ(0, doc_.savedFormatVersion());
}

TEST_F(Metadata, TheRecentDocumentsSnapshotRewriteKeepsTheMetadata) {
    fill();
    ASSERT_TRUE(doc_.save(file_));
    const std::string original = text();
    std::error_code problem;
    const auto written = std::filesystem::last_write_time(path_, problem);
    TestOwner owner;
    auto& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file_));
    EXPECT_EQ(curvy::StoredSnapshot::Written, curvy::storeSnapshotInFile(loaded, file_, original, written, "png"));
    TestOwner again;
    auto& reread = *again.make<SketchDocument>();
    ASSERT_TRUE(reread.load(file_));
    EXPECT_EQ(doc_.metadata(), reread.metadata());
}

TEST(MetadataSettings, TheDefaultAuthorIsSavedAndResetWithTheFilesPage) {
    curvy::Settings settings;
    EXPECT_TRUE(settings.defaultAuthor.empty());
    settings.defaultAuthor = "Ann";
    curvy::Settings back;
    back.fromText(settings.toText());
    EXPECT_EQ("Ann", back.defaultAuthor);
    back.resetPage(curvy::SettingsPage::Files);
    EXPECT_TRUE(back.defaultAuthor.empty());
}

TEST_F(Metadata, PythonReadsAndEditsTheMetadata) {
    auto result = runOn(doc_,
                        "m = doc.meta\n"
                        "print(m.title, m.authors, m.location, m.created, m.saved_version)\n"
                        "m.title = 'Sky'\n"
                        "m.authors = ['Ann', 'Bo']\n"
                        "m.keywords = ['a']\n"
                        "m.description = 'd'\n"
                        "m.copyright = 'c'\n"
                        "m.licence = 'l'\n"
                        "m.custom['hours'] = 2.5\n"
                        "m.custom['client'] = 'Acme'\n"
                        "m.custom.set('due', '2027-01-31', type='date')\n"
                        "m.location = {'latitude': 1.5, 'longitude': -2, 'place': 'Here'}\n"
                        "print(m.title, m.authors, m.keywords, m.description, m.copyright, m.licence)\n"
                        "print(list(m.custom), m.custom['hours'], m.custom.type_of('due'), 'client' in m.custom, len(m.custom))\n"
                        "print(sorted(m.location.items()))\n"
                        "del m.custom['client']\n"
                        "print(m.custom.keys())\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(" [] None None None\n"
              "Sky ['Ann', 'Bo'] ['a'] d c l\n"
              "['hours', 'client', 'due'] 2.5 date True 3\n"
              "[('altitude', None), ('latitude', 1.5), ('longitude', -2.0), ('place', 'Here')]\n"
              "['hours', 'due']\n",
              result.output);
    EXPECT_EQ("Sky", doc_.metadata().title);
    EXPECT_EQ("2.5", doc_.metadata().field("hours")->value);
    ASSERT_TRUE(doc_.metadata().location);
    EXPECT_EQ("Here", doc_.metadata().location->placeName);

    doc_.undoStack().undo();
    EXPECT_EQ(DocumentMetadata(), doc_.metadata()) << "a script run is one undo step";
}

TEST_F(Metadata, PythonRefusesBadValues) {
    EXPECT_FALSE(runOn(doc_, "doc.meta.custom.set('due', 'soon', type='date')").ok);
    EXPECT_FALSE(runOn(doc_, "doc.meta.custom['flag'] = True").ok);
    EXPECT_FALSE(runOn(doc_, "doc.meta.custom.set('x', '1', type='colour')").ok);
    EXPECT_FALSE(runOn(doc_, "doc.meta.location = {'latitude': 91, 'longitude': 0}").ok);
    EXPECT_FALSE(runOn(doc_, "doc.meta.custom['missing']").ok);
    EXPECT_FALSE(runOn(doc_, "del doc.meta.custom['missing']").ok);
    auto result = runOn(doc_, "doc.meta.location = {'latitude': 1, 'longitude': 2}\ndoc.meta.location = None\nprint(doc.meta.location)");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ("None\n", result.output);
}

TEST_F(Metadata, PythonSeesTheSavedDates) {
    ASSERT_TRUE(doc_.save(file_));
    auto result = runOn(doc_, "m = doc.meta\nprint(m.created == m.modified, len(m.created), m.saved_version, m.saved_by is not None)");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ("True 20 " + std::to_string(curvy::kCurvyFileVersion) + " True\n", result.output);
}
