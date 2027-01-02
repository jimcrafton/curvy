#include "curvy/io/fileformat.h"

#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <random>
#include <set>
#include <sstream>

namespace curvy {

    namespace {

        constexpr std::size_t kHeadSize = 1024;
        const std::string defaultPartName = "{doc}-{artboard}";

        std::string lowered(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        std::string extensionOf(const std::string& path) {
            return lowered(std::filesystem::u8path(path).extension().u8string());
        }

        bool hasExtension(const std::vector<std::string>& extensions, const std::string& extension) {
            if (extension.empty()) {
                return false;
            }
            for (const std::string& own : extensions) {
                if (lowered(own) == extension) {
                    return true;
                }
            }
            return false;
        }

        std::string patternsOf(const std::vector<std::string>& extensions) {
            std::string patterns;
            for (const std::string& extension : extensions) {
                if (!patterns.empty()) {
                    patterns += ';';
                }
                patterns += "*" + extension;
            }
            return patterns;
        }

        const char* typeName(const OptionValue& value) {
            switch (value.index()) {
                case 0:
                    return "true or false";
                case 1:
                    return "a whole number";
                case 2:
                    return "a number";
                case 3:
                    return "text";
                default:
                    break;
            }
            return "a page list";
        }

        IoResult failed(const std::string& problem) {
            IoResult result;
            result.problem = problem;
            return result;
        }

        IoResult cancelledResult() {
            IoResult result;
            result.cancelled = true;
            return result;
        }

        // `given` checked against what the format describes, as the values the format reads: an int given for a number option becomes a
        // double. Empty `problem` when every key is known and every value fits.
        std::string folderOf(const std::string& path) {
            std::error_code problem;
            const std::filesystem::path whole = std::filesystem::absolute(std::filesystem::u8path(path), problem);
            return problem ? std::string() : whole.parent_path().u8string();
        }

        FormatOptions checkedOptions(const FileFormat& format, const std::vector<FormatOption>& described, const FormatOptions& given,
                                     std::string& problem) {
            FormatOptions checked;
            for (const auto& [key, value] : given.values()) {
                const auto option = std::find_if(described.begin(), described.end(), [&key](const FormatOption& entry) { return entry.key == key; });
                if (option == described.end()) {
                    problem = format.info().name + " has no option \"" + key + "\"";
                    return checked;
                }
                OptionValue fitted = value;
                if (option->defaultValue.index() == 2 && value.index() == 1) {
                    fitted = double(std::get<int>(value));
                }
                if (fitted.index() != option->defaultValue.index()) {
                    problem = "the option \"" + key + "\" takes " + typeName(option->defaultValue) + ", not " + typeName(value);
                    return checked;
                }
                if (const std::string* text = std::get_if<std::string>(&fitted)) {
                    if (!option->choices.empty() && std::find(option->choices.begin(), option->choices.end(), *text) == option->choices.end()) {
                        std::string list;
                        for (const std::string& choice : option->choices) {
                            list += (list.empty() ? "" : ", ") + choice;
                        }
                        problem = "the option \"" + key + "\" is one of " + list + ", not \"" + *text + "\"";
                        return checked;
                    }
                }
                if (const double* number = std::get_if<double>(&fitted)) {
                    if (!std::isfinite(*number)) {
                        problem = "the option \"" + key + "\" takes a finite number";
                        return checked;
                    }
                }
                checked.set(key, fitted);
            }
            return checked;
        }

        bool readWhole(const std::filesystem::path& file, std::string& out) {
            std::ifstream in(file, std::ios::binary);
            if (!in) {
                return false;
            }
            std::ostringstream buffer;
            buffer << in.rdbuf();
            if (in.bad()) {
                return false;
            }
            out = buffer.str();
            return true;
        }

        std::string headOf(const std::string& path) {
            std::string head(kHeadSize, '\0');
            std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
            in.read(head.data(), std::streamsize(head.size()));
            head.resize(std::size_t(in.gcount()));
            return head;
        }

        std::filesystem::path temporaryBeside(const std::filesystem::path& target) {
            std::random_device device;
            std::mt19937_64 random((std::uint64_t(device()) << 32) ^ device());
            for (int attempt = 0; attempt < 16; ++attempt) {
                std::ostringstream name;
                name << target.filename().u8string() << '.' << std::hex << (random() & 0xffffffffull) << ".tmp";
                const std::filesystem::path candidate = target.parent_path() / std::filesystem::u8path(name.str());
                std::error_code problem;
                if (!std::filesystem::exists(candidate, problem)) {
                    return candidate;
                }
            }
            std::filesystem::path fallback = target;
            fallback += ".tmp";
            return fallback;
        }

        bool writeWhole(const std::filesystem::path& target, const std::string& data) {
            std::ofstream file(target, std::ios::binary | std::ios::trunc);
            if (file) {
                file.write(data.data(), std::streamsize(data.size()));
                file.flush();
            }
            return bool(file);
        }

        // Puts `values` in for {doc} and {artboard}, and _ for what a file name cannot hold.
        std::string fileNameFrom(const std::string& pattern, const std::string& doc, const std::string& artboard) {
            std::string name;
            for (std::size_t i = 0; i < pattern.size();) {
                if (pattern.compare(i, 5, "{doc}") == 0) {
                    name += doc;
                    i += 5;
                } else if (pattern.compare(i, 10, "{artboard}") == 0) {
                    name += artboard;
                    i += 10;
                } else {
                    name += pattern[i++];
                }
            }
            for (char& c : name) {
                if ((c >= 0 && c < 32) || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos) {
                    c = '_';
                }
            }
            name.erase(name.find_last_not_of(" .") + 1);   // Windows drops them from the end of a name
            return name.empty() ? std::string("artboard") : name;
        }

        std::vector<std::string> partPaths(const std::string& path, const std::string& pattern, const std::vector<std::string>& parts) {
            const std::filesystem::path chosen = std::filesystem::u8path(path);
            const std::string doc = chosen.stem().u8string(), extension = chosen.extension().u8string();
            std::vector<std::string> paths;
            std::set<std::string> used;
            for (const std::string& part : parts) {
                const std::string name = fileNameFrom(pattern, doc, part);
                std::string one = name;
                for (int number = 2; !used.insert(lowered(one)).second; ++number) {
                    one = name + "-" + std::to_string(number);
                }
                paths.push_back((chosen.parent_path() / std::filesystem::u8path(one + extension)).u8string());
            }
            return paths;
        }

    }

    std::string choiceLabel(const FormatOption& option, const std::string& value) {
        for (std::size_t i = 0; i < option.choices.size() && i < option.choiceLabels.size(); ++i) {
            if (option.choices[i] == value) {
                return option.choiceLabels[i];
            }
        }
        return value;
    }

    std::string optionValueText(const OptionValue& value) {
        if (const bool* flag = std::get_if<bool>(&value)) {
            return *flag ? "true" : "false";
        }
        if (const int* whole = std::get_if<int>(&value)) {
            return std::to_string(*whole);
        }
        if (const double* number = std::get_if<double>(&value)) {
            std::ostringstream out;
            out << std::setprecision(10) << *number;
            return out.str();
        }
        if (const std::string* text = std::get_if<std::string>(&value)) {
            return *text;
        }
        std::string list;
        for (const int page : std::get<std::vector<int>>(value)) {
            list += (list.empty() ? "" : ", ") + std::to_string(page);
        }
        return list;
    }

    bool parseOptionValue(const FormatOption& option, const std::string& text, OptionValue& out) {
        const std::size_t first = text.find_first_not_of(" \t");
        const std::size_t last = text.find_last_not_of(" \t");
        const std::string trimmed = first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
        switch (option.defaultValue.index()) {
            case 0: {
                const std::string word = lowered(trimmed);
                if (word == "true" || word == "yes" || word == "on" || word == "1") {
                    out = true;
                    return true;
                }
                if (word == "false" || word == "no" || word == "off" || word == "0") {
                    out = false;
                    return true;
                }
                return false;
            }
            case 1: {
                char* end = nullptr;
                const long whole = std::strtol(trimmed.c_str(), &end, 10);
                if (trimmed.empty() || end == nullptr || *end != '\0' || whole < INT_MIN || whole > INT_MAX) {
                    return false;
                }
                out = int(whole);
                return true;
            }
            case 2: {
                char* end = nullptr;
                const double number = std::strtod(trimmed.c_str(), &end);
                if (trimmed.empty() || end == nullptr || *end != '\0' || !std::isfinite(number)) {
                    return false;
                }
                out = number;
                return true;
            }
            case 3:
                if (!option.choices.empty() && std::find(option.choices.begin(), option.choices.end(), trimmed) == option.choices.end()) {
                    return false;
                }
                out = option.choices.empty() ? text : trimmed;
                return true;
            default:
                break;
        }
        std::vector<int> pages;
        std::string problem;
        if (!trimmed.empty() && !parsePageList(trimmed, 0, pages, problem)) {
            return false;
        }
        out = pages;
        return true;
    }

    void FormatRegistry::add(std::unique_ptr<FileFormat> format) {
        if (format != nullptr) {
            formats_.push_back(std::move(format));
        }
    }

    FileFormat* FormatRegistry::format(const std::string& id) const {
        for (const std::unique_ptr<FileFormat>& entry : formats_) {
            if (entry->info().id == id) {
                return entry.get();
            }
        }
        return nullptr;
    }

    FileFormat* FormatRegistry::readerFor(const std::string& path, std::string_view head) const {
        const std::string extension = extensionOf(path);
        for (const std::unique_ptr<FileFormat>& entry : formats_) {
            if (entry->importer() != nullptr && hasExtension(entry->info().extensions, extension)) {
                return entry.get();
            }
        }
        const std::string_view start = head.substr(0, (std::min)(head.size(), kHeadSize));
        for (const std::unique_ptr<FileFormat>& entry : formats_) {
            if (entry->importer() != nullptr && entry->importer()->recognises(start)) {
                return entry.get();
            }
        }
        return nullptr;
    }

    bool FormatRegistry::reads(const std::string& path) const {
        return extensionOf(path) != ".curvy" && readerFor(path, headOf(path)) != nullptr;
    }

    bool FormatRegistry::hasPages(const std::string& path) const {
        FileFormat* reader = extensionOf(path) != ".curvy" ? readerFor(path, headOf(path)) : nullptr;
        if (reader == nullptr) {
            return false;
        }
        const std::vector<FormatOption> options = reader->importer()->importOptions();
        return std::any_of(options.begin(), options.end(), [](const FormatOption& option) { return option.key == "pages"; });
    }

    std::size_t FormatRegistry::pageCount(const std::string& path, TaskProgress& progress) const {
        std::string data;
        if (!readWhole(std::filesystem::u8path(path), data)) {
            return 0;
        }
        FileFormat* reader = readerFor(path, std::string_view(data).substr(0, kHeadSize));
        return reader != nullptr ? reader->importer()->pageCount(data, progress) : 0;
    }

    FileFormat* FormatRegistry::writerFor(const std::string& path) const {
        const std::string extension = extensionOf(path);
        for (const std::unique_ptr<FileFormat>& entry : formats_) {
            if (entry->exporter() != nullptr && hasExtension(entry->info().writable(), extension)) {
                return entry.get();
            }
        }
        return nullptr;
    }

    std::vector<FileFilter> FormatRegistry::openFilters() const {
        std::vector<FileFilter> filters;
        std::string all;
        for (const std::unique_ptr<FileFormat>& entry : formats_) {
            if (entry->importer() == nullptr || entry->info().extensions.empty()) {
                continue;
            }
            const std::string patterns = patternsOf(entry->info().extensions);
            filters.push_back(FileFilter{entry->info().name, patterns});
            all += (all.empty() ? "" : ";") + patterns;
        }
        if (!filters.empty()) {
            filters.insert(filters.begin(), FileFilter{"All readable files", all});
        }
        return filters;
    }

    std::vector<FileFilter> FormatRegistry::exportFilters() const {
        std::vector<FileFilter> filters;
        for (const std::unique_ptr<FileFormat>& entry : formats_) {
            if (entry->exporter() != nullptr && !entry->info().extensions.empty()) {
                filters.push_back(FileFilter{entry->info().name, patternsOf(entry->info().writable())});
            }
        }
        return filters;
    }

    IoResult FormatRegistry::importFile(const std::string& path, SketchDocument& document, const FormatOptions& options, TaskProgress& progress,
                                        const std::string& formatId) const {
        FileFormat* chosen = nullptr;
        if (!formatId.empty()) {
            chosen = format(formatId);
            if (chosen == nullptr) {
                return failed("there is no format \"" + formatId + "\"");
            }
            if (chosen->importer() == nullptr) {
                return failed(chosen->info().name + " files cannot be read");
            }
        }
        std::string data;
        if (!readWhole(std::filesystem::u8path(path), data)) {
            return failed("the file could not be opened");
        }
        if (chosen == nullptr) {
            chosen = readerFor(path, std::string_view(data).substr(0, (std::min)(data.size(), kHeadSize)));
            if (chosen == nullptr) {
                return failed("not a kind of file curvy can read");
            }
        }
        Importer& importer = *chosen->importer();
        std::string problem;
        FormatOptions checked = checkedOptions(*chosen, importer.importOptions(), options, problem);
        checked.setFolder(folderOf(path));
        if (!problem.empty()) {
            return failed(problem);
        }
        try {
            progress.check();
            return importer.read(data, document, checked, progress);
        } catch (const TaskCancelled&) {
            return cancelledResult();
        } catch (const std::exception& error) {
            return failed(error.what());
        }
    }

    PreparedExport FormatRegistry::prepareExport(const SketchDocument& document, const std::string& path, const FormatOptions& options, TaskProgress& progress,
                                                 const std::string& formatId) const {
        const auto refused = [](const std::string& problem) { return PreparedExport{failed(problem), {}, {}}; };
        FileFormat* chosen = nullptr;
        if (!formatId.empty()) {
            chosen = format(formatId);
            if (chosen == nullptr) {
                return refused("there is no format \"" + formatId + "\"");
            }
            if (chosen->exporter() == nullptr) {
                return refused("documents cannot be written as " + chosen->info().name);
            }
        } else {
            chosen = writerFor(path);
            if (chosen == nullptr) {
                return refused("no format writes \"" + std::filesystem::u8path(path).extension().u8string() + "\" files");
            }
        }
        Exporter& exporter = *chosen->exporter();
        std::string problem;
        FormatOptions checked = checkedOptions(*chosen, exporter.exportOptions(), options, problem);
        checked.setFolder(folderOf(path));
        if (!problem.empty()) {
            return refused(problem);
        }
        PreparedExport prepared;
        std::vector<std::string>& out = prepared.contents;
        std::vector<std::string>& paths = prepared.paths;
        IoResult& result = prepared.result;
        try {
            progress.check();
            const std::vector<std::string> parts = exporter.parts(document, checked);
            if (parts.empty()) {
                paths.push_back(path);
                out.emplace_back();
                result = exporter.write(document, checked, out.front(), progress);
            } else {
                paths = partPaths(path, checked.get<std::string>("fileName", defaultPartName), parts);
                result = exporter.writeParts(document, checked, out, progress);
            }
            progress.check();
        } catch (const TaskCancelled&) {
            return PreparedExport{cancelledResult(), {}, {}};
        } catch (const std::exception& error) {
            return refused(error.what());
        }
        if (result.ok && out.size() != paths.size()) {
            return refused("the format did not write every file");
        }
        return prepared;
    }

    IoResult FormatRegistry::writeExport(const PreparedExport& prepared) const {
        const std::vector<std::string>& out = prepared.contents;
        const std::vector<std::string>& paths = prepared.paths;
        IoResult result = prepared.result;
        if (!result.ok) {
            return result;
        }
        std::vector<std::filesystem::path> temporaries;
        const auto giveUp = [&temporaries](const std::string& file) {
            std::error_code ignored;
            for (const std::filesystem::path& temporary : temporaries) {
                std::filesystem::remove(temporary, ignored);
            }
            return failed(file.empty() ? std::string("the file could not be written") : "\"" + file + "\" could not be written");
        };
        const auto nameOf = [&paths](std::size_t i) {   // which one, when there are several
            return paths.size() > 1 ? std::filesystem::u8path(paths[i]).filename().u8string() : std::string();
        };
        for (std::size_t i = 0; i < paths.size(); ++i) {
            temporaries.push_back(temporaryBeside(std::filesystem::u8path(paths[i])));
            if (!writeWhole(temporaries.back(), out[i])) {
                return giveUp(nameOf(i));
            }
        }
        for (std::size_t i = 0; i < paths.size(); ++i) {
            std::error_code error;
            std::filesystem::rename(temporaries[i], std::filesystem::u8path(paths[i]), error);
            if (error) {
                return giveUp(nameOf(i));
            }
        }
        result.files = paths;
        return result;
    }

    IoResult FormatRegistry::exportFile(const SketchDocument& document, const std::string& path, const FormatOptions& options, TaskProgress& progress,
                                        const std::string& formatId, bool strict) const {
        const PreparedExport prepared = prepareExport(document, path, options, progress, formatId);
        if (!strict || !prepared.result.ok || prepared.result.pictures.empty()) {
            return writeExport(prepared);
        }
        std::string found;
        for (const std::string& line : prepared.result.pictures.warnings()) {
            found += (found.empty() ? "" : "; ") + line;
        }
        IoResult result = failed("not everything stays vectors, and it is strict: " + found);
        result.pictures = prepared.result.pictures;
        return result;
    }

    std::vector<std::string> FormatRegistry::exportPaths(const SketchDocument& document, const std::string& path, const FormatOptions& options,
                                                         const std::string& formatId) const {
        FileFormat* chosen = formatId.empty() ? writerFor(path) : format(formatId);
        const Exporter* exporter = chosen != nullptr ? chosen->exporter() : nullptr;
        const std::vector<std::string> parts = exporter != nullptr ? exporter->parts(document, options) : std::vector<std::string>();
        return parts.empty() ? std::vector<std::string>{path} : partPaths(path, options.get<std::string>("fileName", defaultPartName), parts);
    }

    void addStandardFormats(FormatRegistry& registry) {
        registry.add(std::make_unique<SvgFormat>());
        registry.add(std::make_unique<PdfFormat>());
    }

    bool parseOptionValue(const FormatOption& option, const std::string& text, OptionValue& value, std::string& problem) {
        const std::string trimmed = [&text]() {
            const std::size_t first = text.find_first_not_of(" \t");
            const std::size_t last = text.find_last_not_of(" \t");
            return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
        }();
        switch (option.defaultValue.index()) {
            case 0: {
                const std::string word = lowered(trimmed);
                if (word == "true" || word == "1" || word == "yes" || word == "on") {
                    value = true;
                    return true;
                }
                if (word == "false" || word == "0" || word == "no" || word == "off") {
                    value = false;
                    return true;
                }
                problem = option.key + " is true or false, not \"" + text + "\"";
                return false;
            }
            case 1: {
                int number = 0;
                const char* end = trimmed.data() + trimmed.size();
                const auto parsed = std::from_chars(trimmed.data(), end, number);
                if (trimmed.empty() || parsed.ec != std::errc() || parsed.ptr != end) {
                    problem = option.key + " is a whole number, not \"" + text + "\"";
                    return false;
                }
                value = number;
                return true;
            }
            case 2: {
                char* end = nullptr;
                const double number = trimmed.empty() ? 0.0 : std::strtod(trimmed.c_str(), &end);
                if (trimmed.empty() || end != trimmed.c_str() + trimmed.size() || !std::isfinite(number)) {
                    problem = option.key + " is a number, not \"" + text + "\"";
                    return false;
                }
                value = number;
                return true;
            }
            case 3: {
                if (!option.choices.empty() && std::find(option.choices.begin(), option.choices.end(), trimmed) == option.choices.end()) {
                    std::string list;
                    for (const std::string& choice : option.choices) {
                        list += (list.empty() ? "" : ", ") + choice;
                    }
                    problem = option.key + " is one of " + list + ", not \"" + text + "\"";
                    return false;
                }
                value = option.choices.empty() ? text : trimmed;
                return true;
            }
            default:
                break;
        }
        if (trimmed.empty()) {
            value = std::vector<int>();   // an empty page list is every page
            return true;
        }
        std::vector<int> pages;
        if (!parsePageList(trimmed, 0, pages, problem)) {
            problem = option.key + ": " + problem;
            return false;
        }
        value = pages;
        return true;
    }

    bool parsePageList(const std::string& text, std::size_t pageCount, std::vector<int>& pages, std::string& problem) {
        std::vector<int> found;
        std::size_t i = 0;
        const auto separator = [&text](std::size_t at) {
            return text[at] == ',' || text[at] == ';' || std::isspace(static_cast<unsigned char>(text[at]));
        };
        const auto skipSeparators = [&]() {
            while (i < text.size() && separator(i)) {
                ++i;
            }
        };
        const auto skipSpaces = [&]() {
            while (i < text.size() && text[i] == ' ') {
                ++i;
            }
        };
        const auto number = [&](long& out) {
            if (i >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i]))) {
                return false;
            }
            out = 0;
            while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
                out = (std::min)(out * 10 + (text[i] - '0'), 1000000L);
                ++i;
            }
            return true;
        };
        for (skipSeparators(); i < text.size(); skipSeparators()) {
            long first = 0;
            if (!number(first)) {
                problem = "\"" + text.substr(i, 1) + "\" is not a page number";
                return false;
            }
            long last = first;
            skipSpaces();
            if (i < text.size() && (text[i] == '-' || text[i] == ':')) {
                ++i;
                skipSpaces();
                if (!number(last)) {
                    problem = "a page range needs an end page";
                    return false;
                }
            }
            if (first > last) {
                std::swap(first, last);
            }
            if (first < 1) {
                problem = "pages start at 1";
                return false;
            }
            if (pageCount != 0 && std::size_t(last) > pageCount) {
                problem = "page " + std::to_string(last) + " is not in the file's " + std::to_string(pageCount) + " pages";
                return false;
            }
            for (long n = first; n <= last; ++n) {
                found.push_back(int(n));
            }
        }
        if (found.empty()) {
            problem = "no pages were listed";
            return false;
        }
        std::sort(found.begin(), found.end());
        found.erase(std::unique(found.begin(), found.end()), found.end());
        pages = std::move(found);
        return true;
    }

}
