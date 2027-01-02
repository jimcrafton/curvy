#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"

#include "testowner.h"
#include "testsupport.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

using curvy::FileFilter;
using curvy::FileFormat;
using curvy::FormatInfo;
using curvy::FormatOption;
using curvy::FormatOptions;
using curvy::FormatRegistry;
using curvy::IoResult;
using curvy::OptionValue;
using curvy::SketchDocument;
using curvy::TaskProgress;

namespace {

    // A format for the tests: reads "FAKE:<name>" into the document's name, writes "FAKE:<name>", and fails, cancels or throws on request.
    class FakeFormat : public FileFormat, public curvy::Importer, public curvy::Exporter {
    public:
        FakeFormat(std::string id, std::vector<std::string> extensions, bool reads, bool writes)
            : info_{id, "Fake " + id, std::move(extensions)}, reads_(reads), writes_(writes) {}

        const FormatInfo& info() const override { return info_; }
        curvy::Importer* importer() override { return reads_ ? this : nullptr; }
        curvy::Exporter* exporter() override { return writes_ ? this : nullptr; }

        bool recognises(std::string_view head) const override { return head.substr(0, 5) == "FAKE:"; }

        std::vector<FormatOption> importOptions() const override { return options(); }
        std::vector<FormatOption> exportOptions() const override { return options(); }

        IoResult read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) override {
            seen = options;
            progress.set(0.5f);
            progress.check();
            IoResult result;
            if (data.substr(0, 5) != "FAKE:") {
                result.problem = "not a fake file";
                return result;
            }
            document.setName(std::string(data.substr(5)));
            result.ok = true;
            result.warnings.push_back("1 thing skipped");
            return result;
        }

        IoResult write(const SketchDocument& document, const FormatOptions& options, std::string& out, TaskProgress& progress) override {
            seen = options;
            out = "FAKE:" + document.name();
            if (cancelWhileWriting) {
                progress.cancel();
                progress.check();
            }
            if (throwWhileWriting) {
                throw std::runtime_error("the writer broke");
            }
            IoResult result;
            result.ok = !failWriting;
            if (drawsSplats) {
                result.pictures.addSplats();
            }
            if (failWriting) {
                result.problem = "cannot write this";
            }
            return result;
        }

        std::vector<std::string> parts(const SketchDocument&, const FormatOptions&) const override { return partNames; }
        IoResult writeParts(const SketchDocument&, const FormatOptions&, std::vector<std::string>& out, TaskProgress&) override {
            for (const std::string& name : partNames) {
                out.push_back("PART:" + name);
            }
            IoResult result;
            result.ok = true;
            return result;
        }

        FormatOptions seen;
        std::vector<std::string> partNames;   // not empty: an export makes these files
        bool failWriting = false;
        bool drawsSplats = false;
        bool throwWhileWriting = false;
        bool cancelWhileWriting = false;

    private:
        static std::vector<FormatOption> options() {
            return {
                FormatOption{"outlines", "Text as outlines", "Turn text into paths.", true, {}},
                FormatOption{"precision", "Precision", "Decimals.", 3, {}},
                FormatOption{"scale", "Scale", "A factor.", 1.0, {}},
                FormatOption{"structure", "Structure", "How groups are kept.", std::string("layers"), {"layers", "flat"}},
                FormatOption{"pages", "Pages", "Which pages.", std::vector<int>(), {}},
                FormatOption{"fileName", "File names", "The parts' names.", std::string("{doc}-{artboard}"), {}},
            };
        }

        FormatInfo info_;
        bool reads_;
        bool writes_;
    };

    class FileFormats : public ::testing::Test {
    protected:
        void SetUp() override {
            auto fake = std::make_unique<FakeFormat>("fake", std::vector<std::string>{".fake", ".fk"}, true, true);
            fake_ = fake.get();
            registry_.add(std::move(fake));
            auto readOnly = std::make_unique<FakeFormat>("readonly", std::vector<std::string>{".ro"}, true, false);
            registry_.add(std::move(readOnly));
            auto writeOnly = std::make_unique<FakeFormat>("writeonly", std::vector<std::string>{".wo"}, false, true);
            registry_.add(std::move(writeOnly));
            folder_ = curvytest::tempFile("curvy_test_fileformat");
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            doc_.newBlank("Untitled", 100.0f, 100.0f);
        }

        void TearDown() override { std::filesystem::remove_all(folder_); }

        std::string pathOf(const std::string& name) const { return (folder_ / std::filesystem::u8path(name)).u8string(); }

        void writeFile(const std::string& name, const std::string& text) const {
            std::ofstream out(folder_ / std::filesystem::u8path(name), std::ios::binary | std::ios::trunc);
            out << text;
        }

        std::string readFile(const std::string& name) const {
            std::ifstream in(folder_ / std::filesystem::u8path(name), std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            return buffer.str();
        }

        std::size_t filesInFolder() const {
            std::size_t count = 0;
            for (const auto& entry : std::filesystem::directory_iterator(folder_)) {
                (void)entry;
                ++count;
            }
            return count;
        }

        FormatRegistry registry_;
        FakeFormat* fake_ = nullptr;
        std::filesystem::path folder_;
        TestOwner owner_;
        SketchDocument& doc_ = *owner_.make<SketchDocument>();
        TaskProgress progress_;
    };

}

TEST_F(FileFormats, AFormatIsFoundByItsId) {
    EXPECT_EQ(fake_, registry_.format("fake"));
    EXPECT_EQ(nullptr, registry_.format("svg"));
    EXPECT_EQ(3u, registry_.formats().size());
}

TEST_F(FileFormats, TheReaderIsChosenByExtensionWhateverItsCase) {
    EXPECT_EQ(fake_, registry_.readerFor("C:/x/drawing.fake", ""));
    EXPECT_EQ(fake_, registry_.readerFor("C:/x/drawing.FK", ""));
    EXPECT_EQ(registry_.format("readonly"), registry_.readerFor("drawing.Ro", ""));
    EXPECT_EQ(nullptr, registry_.readerFor("drawing.wo", "")) << "a format without a reader is never the reader";
}

TEST_F(FileFormats, AFileWithAnUnknownExtensionIsReadByItsFirstBytes) {
    EXPECT_EQ(fake_, registry_.readerFor("drawing.txt", "FAKE:Sky"));
    EXPECT_EQ(fake_, registry_.readerFor("drawing", "FAKE:Sky"));
    EXPECT_EQ(nullptr, registry_.readerFor("drawing.txt", "something else"));
}

TEST_F(FileFormats, TheWriterIsChosenByExtension) {
    EXPECT_EQ(fake_, registry_.writerFor("out.FAKE"));
    EXPECT_EQ(registry_.format("writeonly"), registry_.writerFor("out.wo"));
    EXPECT_EQ(nullptr, registry_.writerFor("out.ro"));
    EXPECT_EQ(nullptr, registry_.writerFor("out"));
}

TEST_F(FileFormats, OpenFiltersStartWithAllReadableFiles) {
    const std::vector<FileFilter> open = registry_.openFilters();
    ASSERT_EQ(3u, open.size());
    EXPECT_EQ("All readable files", open[0].name);
    EXPECT_EQ("*.fake;*.fk;*.ro", open[0].patterns);
    EXPECT_EQ("Fake fake", open[1].name);
    EXPECT_EQ("*.fake;*.fk", open[1].patterns);
    EXPECT_EQ("*.ro", open[2].patterns);

    const std::vector<FileFilter> exports = registry_.exportFilters();
    ASSERT_EQ(2u, exports.size());
    EXPECT_EQ("*.fake;*.fk", exports[0].patterns);
    EXPECT_EQ("*.wo", exports[1].patterns);

    FormatRegistry empty;
    EXPECT_TRUE(empty.openFilters().empty());
    curvy::addStandardFormats(empty);
    ASSERT_EQ(2u, empty.formats().size());
    EXPECT_EQ("svg", empty.formats()[0]->info().id);
    EXPECT_EQ(empty.formats()[0].get(), empty.readerFor("drawing.SVG", ""));
    EXPECT_EQ("pdf", empty.formats()[1]->info().id);
    EXPECT_EQ(empty.formats()[1].get(), empty.readerFor("logo.AI", ""));
    EXPECT_EQ(empty.formats()[1].get(), empty.writerFor("drawing.pdf"));
    EXPECT_EQ(nullptr, empty.writerFor("logo.ai")) << "Illustrator files are only read";
    EXPECT_EQ("*.pdf", empty.exportFilters()[1].patterns);
    EXPECT_EQ("*.pdf;*.ai", empty.openFilters()[2].patterns);
}

TEST_F(FileFormats, ImportReadsTheFileIntoTheDocument) {
    writeFile("drawïng.fake", "FAKE:Évening");
    const IoResult result = registry_.importFile(pathOf("drawïng.fake"), doc_, FormatOptions(), progress_);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_FALSE(result.cancelled);
    EXPECT_EQ("Évening", doc_.name());
    EXPECT_EQ(std::vector<std::string>{"1 thing skipped"}, result.warnings);
}

TEST_F(FileFormats, ImportByContentAndByNamedFormat) {
    writeFile("drawing.bin", "FAKE:Content");
    IoResult result = registry_.importFile(pathOf("drawing.bin"), doc_, FormatOptions(), progress_);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ("Content", doc_.name());

    writeFile("other.bin", "FAKE:Named");
    result = registry_.importFile(pathOf("other.bin"), doc_, FormatOptions(), progress_, "readonly");
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ("Named", doc_.name());
}

TEST_F(FileFormats, ImportProblemsAreResultsNotCrashes) {
    writeFile("plain.txt", "hello");
    EXPECT_EQ("not a kind of file curvy can read", registry_.importFile(pathOf("plain.txt"), doc_, FormatOptions(), progress_).problem);
    EXPECT_EQ("the file could not be opened", registry_.importFile(pathOf("missing.fake"), doc_, FormatOptions(), progress_).problem);
    EXPECT_EQ("there is no format \"svg\"", registry_.importFile(pathOf("plain.txt"), doc_, FormatOptions(), progress_, "svg").problem);
    EXPECT_EQ("Fake writeonly files cannot be read", registry_.importFile(pathOf("plain.txt"), doc_, FormatOptions(), progress_, "writeonly").problem);
    writeFile("bad.fake", "not fake at all");
    const IoResult result = registry_.importFile(pathOf("bad.fake"), doc_, FormatOptions(), progress_);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ("not a fake file", result.problem);
    EXPECT_EQ("Untitled", doc_.name());
}

TEST_F(FileFormats, OptionsAreCheckedBeforeTheFormatRuns) {
    writeFile("drawing.fake", "FAKE:Sky");
    const auto problemWith = [this](const std::string& key, OptionValue value) {
        FormatOptions options;
        options.set(key, std::move(value));
        return registry_.importFile(pathOf("drawing.fake"), doc_, options, progress_).problem;
    };
    EXPECT_EQ("Fake fake has no option \"colour\"", problemWith("colour", true));
    EXPECT_EQ("the option \"outlines\" takes true or false, not text", problemWith("outlines", std::string("yes")));
    EXPECT_EQ("the option \"precision\" takes a whole number, not a number", problemWith("precision", 2.5));
    EXPECT_EQ("the option \"structure\" is one of layers, flat, not \"tree\"", problemWith("structure", std::string("tree")));
    EXPECT_EQ("the option \"pages\" takes a page list, not a whole number", problemWith("pages", 3));
    EXPECT_EQ("the option \"scale\" takes a finite number", problemWith("scale", std::numeric_limits<double>::infinity()));
    EXPECT_EQ("Untitled", doc_.name()) << "the format did not run";

    FormatOptions good;
    good.set("scale", 2);
    good.set("structure", std::string("flat"));
    good.set("pages", std::vector<int>{1, 3});
    const IoResult result = registry_.importFile(pathOf("drawing.fake"), doc_, good, progress_);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ(2.0, fake_->seen.get<double>("scale", 0.0)) << "a whole number given for a number option arrives as a double";
    EXPECT_EQ("flat", fake_->seen.get<std::string>("structure", ""));
    EXPECT_EQ((std::vector<int>{1, 3}), fake_->seen.get<std::vector<int>>("pages", {}));
    EXPECT_TRUE(fake_->seen.get<bool>("outlines", true)) << "a key not given reads as the default";
}

TEST_F(FileFormats, ACancelledImportIsAResultAndLeavesTheDocument) {
    writeFile("drawing.fake", "FAKE:Sky");
    progress_.cancel();
    const IoResult result = registry_.importFile(pathOf("drawing.fake"), doc_, FormatOptions(), progress_);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.cancelled);
    EXPECT_TRUE(result.problem.empty());
    EXPECT_EQ("Untitled", doc_.name());
}

TEST_F(FileFormats, ExportWritesTheFileAndLeavesNoTemporaryFile) {
    doc_.setName("Sky");
    const IoResult result = registry_.exportFile(doc_, pathOf("out ünï.FAKE"), FormatOptions(), progress_);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ("FAKE:Sky", readFile("out ünï.FAKE"));
    EXPECT_EQ(1u, filesInFolder());

    doc_.setName("Sea");
    ASSERT_TRUE(registry_.exportFile(doc_, pathOf("out ünï.FAKE"), FormatOptions(), progress_).ok);
    EXPECT_EQ("FAKE:Sea", readFile("out ünï.FAKE")) << "an existing file is replaced";
    EXPECT_EQ(1u, filesInFolder());
}

TEST_F(FileFormats, AnExportIsPreparedWithoutAFileAndAStrictOneRefusesPictures) {
    doc_.setName("Sky");
    const curvy::PreparedExport prepared = registry_.prepareExport(doc_, pathOf("out.fake"), FormatOptions(), progress_);
    ASSERT_TRUE(prepared.result.ok) << prepared.result.problem;
    EXPECT_EQ(std::vector<std::string>{pathOf("out.fake")}, prepared.paths);
    EXPECT_EQ(std::vector<std::string>{"FAKE:Sky"}, prepared.contents);
    EXPECT_EQ(0u, filesInFolder());
    EXPECT_EQ(prepared.paths, registry_.writeExport(prepared).files);
    EXPECT_EQ("FAKE:Sky", readFile("out.fake"));
    EXPECT_TRUE(registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_, "", true).ok) << "nothing is a picture";

    fake_->drawsSplats = true;
    writeFile("out.fake", "old");
    const IoResult strict = registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_, "", true);
    EXPECT_FALSE(strict.ok);
    EXPECT_NE(std::string::npos, strict.problem.find("splats, drawn as a picture")) << strict.problem;
    EXPECT_EQ("old", readFile("out.fake"));
    EXPECT_TRUE(registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_).ok);
    EXPECT_EQ("FAKE:Sky", readFile("out.fake"));
}

TEST_F(FileFormats, AFailedOrCancelledExportLeavesTheOldFile) {
    writeFile("out.fake", "old");
    fake_->failWriting = true;
    IoResult result = registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ("cannot write this", result.problem);
    EXPECT_EQ("old", readFile("out.fake"));

    fake_->failWriting = false;
    fake_->throwWhileWriting = true;
    result = registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_);
    EXPECT_EQ("the writer broke", result.problem);
    EXPECT_EQ("old", readFile("out.fake"));

    fake_->throwWhileWriting = false;
    fake_->cancelWhileWriting = true;
    result = registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.cancelled);
    EXPECT_EQ("old", readFile("out.fake"));
    EXPECT_EQ(1u, filesInFolder()) << "no temporary file is left behind";
}

TEST_F(FileFormats, AnExportOfSeveralFilesNamesThemByTheTemplate) {
    EXPECT_EQ(std::vector<std::string>{pathOf("out.fake")}, registry_.exportPaths(doc_, pathOf("out.fake"), FormatOptions()));
    const auto names = [this](const FormatOptions& options) {
        std::vector<std::string> found;
        for (const std::string& path : registry_.exportPaths(doc_, pathOf("out.fake"), options)) {
            found.push_back(std::filesystem::u8path(path).filename().u8string());
        }
        return found;
    };
    fake_->partNames = {"Front", "a/b: c?", "front", "Größe."};
    EXPECT_EQ((std::vector<std::string>{"out-Front.fake", "out-a_b_ c_.fake", "out-front-2.fake", "out-Größe.fake"}), names(FormatOptions()));
    FormatOptions plain;
    plain.set("fileName", std::string("{artboard}"));
    fake_->partNames = {"...", "{doc}"};
    EXPECT_EQ((std::vector<std::string>{"artboard.fake", "{doc}.fake"}), names(plain)) << "a name is not a template";

    fake_->partNames = {"Front", "Back"};
    const IoResult result = registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ((std::vector<std::string>{pathOf("out-Front.fake"), pathOf("out-Back.fake")}), result.files);
    EXPECT_EQ("PART:Back", readFile("out-Back.fake"));
    EXPECT_EQ(2u, filesInFolder()) << "no out.fake and no temporary file";
}

TEST_F(FileFormats, AFileThatCannotBeReplacedStopsAnExportOfSeveralAndLeavesNoTemporaryFile) {
    std::filesystem::create_directories(std::filesystem::u8path(pathOf("out-Back.fake")) / "inside");
    fake_->partNames = {"Front", "Back"};
    const IoResult result = registry_.exportFile(doc_, pathOf("out.fake"), FormatOptions(), progress_);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ("\"out-Back.fake\" could not be written", result.problem);
    EXPECT_EQ(2u, filesInFolder()) << "out-Front.fake and the folder";
}

TEST_F(FileFormats, AnExportIntoAFolderThatIsMissingFailsCleanly) {
    const IoResult result = registry_.exportFile(doc_, pathOf("no such folder/out.fake"), FormatOptions(), progress_);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ("the file could not be written", result.problem);
    EXPECT_EQ(0u, filesInFolder());
}

TEST_F(FileFormats, ExportProblems) {
    EXPECT_EQ("no format writes \".ro\" files", registry_.exportFile(doc_, pathOf("out.ro"), FormatOptions(), progress_).problem);
    EXPECT_EQ("documents cannot be written as Fake readonly",
              registry_.exportFile(doc_, pathOf("out.x"), FormatOptions(), progress_, "readonly").problem);
    ASSERT_TRUE(registry_.exportFile(doc_, pathOf("out.x"), FormatOptions(), progress_, "fake").ok) << "a named format ignores the extension";
    FormatOptions bad;
    bad.set("nope", 1);
    EXPECT_EQ("Fake fake has no option \"nope\"", registry_.exportFile(doc_, pathOf("out.fake"), bad, progress_).problem);
}

TEST(PageList, NumbersAndRangesBecomeSortedUniquePages) {
    std::vector<int> pages;
    std::string problem;
    ASSERT_TRUE(curvy::parsePageList("1,5,10", 10, pages, problem)) << problem;
    EXPECT_EQ((std::vector<int>{1, 5, 10}), pages);
    ASSERT_TRUE(curvy::parsePageList("2-4, 9", 10, pages, problem)) << problem;
    EXPECT_EQ((std::vector<int>{2, 3, 4, 9}), pages);
    ASSERT_TRUE(curvy::parsePageList(" 4 - 2 ; 3 3", 10, pages, problem)) << problem;
    EXPECT_EQ((std::vector<int>{2, 3, 4}), pages) << "a reversed range and repeats";
    ASSERT_TRUE(curvy::parsePageList("7:8", 0, pages, problem)) << problem;
    EXPECT_EQ((std::vector<int>{7, 8}), pages) << "no limit when the page count is not known";
}

TEST(PageList, BadListsSayWhy) {
    std::vector<int> pages{99};
    std::string problem;
    EXPECT_FALSE(curvy::parsePageList("", 10, pages, problem));
    EXPECT_EQ("no pages were listed", problem);
    EXPECT_FALSE(curvy::parsePageList(" , ", 10, pages, problem));
    EXPECT_EQ("no pages were listed", problem);
    EXPECT_FALSE(curvy::parsePageList("1,x", 10, pages, problem));
    EXPECT_EQ("\"x\" is not a page number", problem);
    EXPECT_FALSE(curvy::parsePageList("3-", 10, pages, problem));
    EXPECT_EQ("a page range needs an end page", problem);
    EXPECT_FALSE(curvy::parsePageList("0", 10, pages, problem));
    EXPECT_EQ("pages start at 1", problem);
    EXPECT_FALSE(curvy::parsePageList("2-11", 10, pages, problem));
    EXPECT_EQ("page 11 is not in the file's 10 pages", problem);
    EXPECT_EQ(std::vector<int>{99}, pages) << "untouched on failure";
}

TEST(OptionValues, TextBecomesAValueOfTheOptionsType) {
    OptionValue value;
    std::string problem;
    const FormatOption flag{"outlines", "", "", true, {}};
    ASSERT_TRUE(curvy::parseOptionValue(flag, "False", value, problem));
    EXPECT_EQ(OptionValue(false), value);
    ASSERT_TRUE(curvy::parseOptionValue(flag, "1", value, problem));
    EXPECT_EQ(OptionValue(true), value);
    EXPECT_FALSE(curvy::parseOptionValue(flag, "maybe", value, problem));
    EXPECT_EQ("outlines is true or false, not \"maybe\"", problem);

    const FormatOption whole{"precision", "", "", 3, {}};
    ASSERT_TRUE(curvy::parseOptionValue(whole, " 5 ", value, problem));
    EXPECT_EQ(OptionValue(5), value);
    EXPECT_FALSE(curvy::parseOptionValue(whole, "5.5", value, problem));
    EXPECT_FALSE(curvy::parseOptionValue(whole, "", value, problem));

    const FormatOption number{"scale", "", "", 1.0, {}};
    ASSERT_TRUE(curvy::parseOptionValue(number, "2.5", value, problem));
    EXPECT_EQ(OptionValue(2.5), value);
    EXPECT_FALSE(curvy::parseOptionValue(number, "nan", value, problem));
    EXPECT_FALSE(curvy::parseOptionValue(number, "2.5mm", value, problem));

    const FormatOption choice{"structure", "", "", std::string("layers"), {"layers", "flat"}};
    ASSERT_TRUE(curvy::parseOptionValue(choice, "flat", value, problem));
    EXPECT_EQ(OptionValue(std::string("flat")), value);
    EXPECT_FALSE(curvy::parseOptionValue(choice, "tree", value, problem));
    EXPECT_EQ("structure is one of layers, flat, not \"tree\"", problem);

    const FormatOption free{"title", "", "", std::string(), {}};
    ASSERT_TRUE(curvy::parseOptionValue(free, " any text ", value, problem));
    EXPECT_EQ(OptionValue(std::string(" any text ")), value);

    const FormatOption pages{"pages", "", "", std::vector<int>(), {}};
    ASSERT_TRUE(curvy::parseOptionValue(pages, "1-3", value, problem));
    EXPECT_EQ(OptionValue(std::vector<int>{1, 2, 3}), value);
    ASSERT_TRUE(curvy::parseOptionValue(pages, "", value, problem));
    EXPECT_EQ(OptionValue(std::vector<int>()), value) << "an empty list is every page";
    EXPECT_FALSE(curvy::parseOptionValue(pages, "1,x", value, problem));
    EXPECT_EQ("pages: \"x\" is not a page number", problem);
}
