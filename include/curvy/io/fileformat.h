#pragma once

// The interface every file format other than the native .curvy file goes through (docs/io-plan.md, agreed 2026-12-08). Options are a
// key-value map the format describes; an import always fills a new, empty document.

#include "curvy/base/backgroundtask.h"
#include "curvy/io/drawnpictures.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace curvy {
    class SketchDocument;

    // What a format is called and which files are its: the dialogs' filters, the CLI's --format and Python's curvy.formats() all come
    // from here, so no list of formats is written out anywhere else.
    // @reflect ignore=true
    struct FormatInfo {
        std::string id;                       // "svg", "pdf", "eps": what the CLI and scripts name it by
        std::string name;                     // "SVG", "PDF / Illustrator": what the dialogs show
        std::vector<std::string> extensions;  // ".svg"; the first is the one Export adds
        std::vector<std::string> writeExtensions;   // the ones it is written with, when that is not all of them

        const std::vector<std::string>& writable() const { return writeExtensions.empty() ? extensions : writeExtensions; }
    };

    // A value a format's option can take. A page or artboard list is 1-based numbers.
    using OptionValue = std::variant<bool, int, double, std::string, std::vector<int>>;

    // One option a format takes, described so that the options dialog, the CLI (--option key=value) and Python (keyword arguments)
    // can offer it without knowing the format.
    // @reflect ignore=true
    struct FormatOption {
        std::string key;                      // "textAsOutlines"
        std::string label;                    // "Text as outlines"
        std::string help;                     // one sentence for the dialog's tooltip and --help
        OptionValue defaultValue;
        std::vector<std::string> choices;     // a string option limited to these; empty when free
        std::vector<std::string> choiceLabels;   // what the dialog shows for each of the choices, in their order; empty: the choices
    };

    // What the dialog shows for `value` of `option`: its label, else the value itself.
    std::string choiceLabel(const FormatOption& option, const std::string& value);

    // An option value as a person types it: "true" / "false", a number, the text, a page list "1, 3, 4".
    std::string optionValueText(const OptionValue& value);
    // What `text` means for `option` (of its default's kind; a choice must be one of its choices); false, `out` untouched, when it is not one.
    bool parseOptionValue(const FormatOption& option, const std::string& text, OptionValue& out);

    // The options one import or export was given. A key not given reads as the format's default.
    // @reflect ignore=true
    class FormatOptions {
    public:
        void set(const std::string& key, OptionValue value) { values_[key] = std::move(value); }
        bool has(const std::string& key) const { return values_.count(key) != 0; }
        template <typename T>
        T get(const std::string& key, const T& fallback) const {
            auto found = values_.find(key);
            if (found == values_.end()) {
                return fallback;
            }
            const T* value = std::get_if<T>(&found->second);
            return value ? *value : fallback;
        }
        const std::map<std::string, OptionValue>& values() const { return values_; }

        // The folder of the file being read or written, which links to other files are relative to: FormatRegistry sets it, and it is empty
        // for bytes that are in no file.
        const std::string& folder() const { return folder_; }
        void setFolder(const std::string& folder) { folder_ = folder; }

    private:
        std::map<std::string, OptionValue> values_;
        std::string folder_;
    };

    // What every import and export reports.
    // @reflect ignore=true
    struct IoResult {
        bool ok = false;
        bool cancelled = false;
        std::string problem;                  // when !ok: a reason the user can act on ("needs a password to open")
        std::vector<std::string> warnings;    // what was skipped or approximated ("2 Type 3 fonts skipped")
        std::vector<std::string> files;       // FormatRegistry::exportFile: the files written
        DrawnPictures pictures;               // an export's: what it draws as a picture; the warnings say it too
    };

    // An export drawn but not written yet (FormatRegistry::prepareExport).
    // @reflect ignore=true
    struct PreparedExport {
        IoResult result;
        std::vector<std::string> paths;
        std::vector<std::string> contents;    // a file's for each of the paths
    };

    // Reads a format into a document. Works on bytes, never on files: FormatRegistry does the file, the extension and the
    // cancelling, so a format can be tested from a string.
    // @reflect ignore=true
    class Importer {
    public:
        virtual ~Importer() = default;
        // True when the file's first bytes (up to 1 KB) look like this format: how a file with a missing or wrong extension is read.
        virtual bool recognises(std::string_view head) const = 0;
        virtual std::vector<FormatOption> importOptions() const { return {}; }
        // For a format with a "pages" option (the pages to read): how many pages the file has, 0 when it cannot be read. Throws
        // TaskCancelled as read() does.
        virtual std::size_t pageCount(std::string_view /*data*/, TaskProgress& /*progress*/) const { return 1; }
        // Fills `document`, which is new and empty. Calls progress.set() as it goes and progress.check() between steps (which throws
        // TaskCancelled). Leaves `document` as it found it when it returns !ok.
        virtual IoResult read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) = 0;
    };

    // Writes a document in a format. One that draws what the format has nothing for as a picture lists it in IoResult::pictures, and has the whole
    // number option kPictureResolution.
    // @reflect ignore=true
    class Exporter {
    public:
        static constexpr const char* kPictureResolution = "pictureResolution";   // pixels to the inch
        static constexpr int kDefaultResolution = 144;
        static constexpr int kLeastResolution = 36;
        static constexpr int kMostResolution = 1200;

        virtual ~Exporter() = default;
        virtual std::vector<FormatOption> exportOptions() const { return {}; }
        // Writes `document` into `out`. Progress and cancelling as for Importer::read().
        virtual IoResult write(const SketchDocument& document, const FormatOptions& options, std::string& out, TaskProgress& progress) = 0;
        // The artboards' names when `options` ask for a file per artboard; empty when they ask for one file. A format with such an option
        // also has the string option "fileName", the template of the files' names (FormatRegistry::exportPaths).
        virtual std::vector<std::string> parts(const SketchDocument& /*document*/, const FormatOptions& /*options*/) const { return {}; }
        // Writes the files parts() names, in that order. Called instead of write() when there are any.
        virtual IoResult writeParts(const SketchDocument& /*document*/, const FormatOptions& /*options*/, std::vector<std::string>& /*out*/,
                                    TaskProgress& /*progress*/) {
            return {};
        }
    };

    // One file format: its description, and the reader and writer it has. SVG has both, PDF both, EPS only a writer.
    // @reflect ignore=true
    class FileFormat {
    public:
        virtual ~FileFormat() = default;
        virtual const FormatInfo& info() const = 0;
        virtual Importer* importer() { return nullptr; }  // null: files of this format can't be read
        virtual Exporter* exporter() { return nullptr; }  // null: documents can't be written in it
    };

    // A file dialog filter, newui-free so the io layer stays below ui: DocumentsController turns it into the dialog's own.
    // @reflect ignore=true
    struct FileFilter {
        std::string name;                     // "SVG"
        std::string patterns;                 // "*.svg"
    };

    // The formats the application knows. One is made by whoever needs it (WorkspaceController keeps one and hands it on through
    // WorkspaceContext and the scripting host; the CLI makes its own), filled by addStandardFormats(). Not a singleton.
    // @reflect ignore=true
    class FormatRegistry {
    public:
        void add(std::unique_ptr<FileFormat> format);

        const std::vector<std::unique_ptr<FileFormat>>& formats() const { return formats_; }
        FileFormat* format(const std::string& id) const;

        // The format to read `path` with: by its extension, else by its first bytes. Null when no format can read it.
        FileFormat* readerFor(const std::string& path, std::string_view head) const;
        // True for a file one of the formats reads, as readerFor picks (it reads the first bytes), that is not a .curvy document.
        bool reads(const std::string& path) const;
        // True for a file whose reader takes a "pages" option, so it may have several pages (it reads the first bytes).
        bool hasPages(const std::string& path) const;
        // How many pages such a file has, 0 when it cannot be read. Reads the whole file, so call it on a worker; throws TaskCancelled.
        std::size_t pageCount(const std::string& path, TaskProgress& progress) const;
        // The format to write `path` in, by its extension. Null when none can.
        FileFormat* writerFor(const std::string& path) const;

        // Open: every readable format, then "All readable files" first. Export: every writable format.
        std::vector<FileFilter> openFilters() const;
        std::vector<FileFilter> exportFilters() const;

        // Reads `path` into `document` (new and empty) with the format readerFor() picks, or `formatId` when given. Unknown option keys
        // and values of the wrong type are refused before the format runs. TaskCancelled becomes a result with `cancelled`.
        IoResult importFile(const std::string& path, SketchDocument& document, const FormatOptions& options, TaskProgress& progress,
                            const std::string& formatId = std::string()) const;
        // The files exportFile would write: `path`, or with an option that makes a file per artboard one each beside it, named by the option
        // "fileName" ({doc} is path's name, {artboard} the artboard's; what a file name cannot hold becomes _, a name used twice gets a
        // number) with path's extension.
        std::vector<std::string> exportPaths(const SketchDocument& document, const std::string& path, const FormatOptions& options,
                                             const std::string& formatId = std::string()) const;
        // Draws `document` in the format writerFor() picks, or `formatId`, for the files exportPaths gives, without writing any: what it draws
        // as a picture is then known before writeExport.
        PreparedExport prepareExport(const SketchDocument& document, const std::string& path, const FormatOptions& options, TaskProgress& progress,
                                     const std::string& formatId = std::string()) const;
        // Writes the files of an export that went well, to temporary files beside them that are renamed when all are complete, so a failed
        // one never leaves half a file.
        IoResult writeExport(const PreparedExport& prepared) const;
        // Both in one. `strict`: writes nothing and fails when something would be drawn as a picture.
        IoResult exportFile(const SketchDocument& document, const std::string& path, const FormatOptions& options, TaskProgress& progress,
                            const std::string& formatId = std::string(), bool strict = false) const;

    private:
        std::vector<std::unique_ptr<FileFormat>> formats_;
    };

    // SVG, PDF / Illustrator and EPS (and, later, the PNG / EXR frame writers RenderJob has now).
    void addStandardFormats(FormatRegistry& registry);

    // Reads `text` as a value of the option's type (the type of its default): "true" / "false", a number, a string (one of `choices`
    // when it has them) or a page list. How the CLI's --option key=value and the options dialog's text fields become values. False,
    // with `problem` saying why, when it doesn't parse.
    bool parseOptionValue(const FormatOption& option, const std::string& text, OptionValue& value, std::string& problem);

    // Reads a list of pages such as "1,5,10" or "2-4, 9" (commas, semicolons or spaces between) into sorted, unique 1-based numbers.
    // False, with `problem` saying why, when it is empty, malformed or names a page beyond `pageCount` (0: no limit known yet).
    bool parsePageList(const std::string& text, std::size_t pageCount, std::vector<int>& pages, std::string& problem);
}
