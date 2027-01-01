#include "curvy/document/sketchdocument.h"

#include "curvy/document/appearancenode.h"

#include "curvy/base/base64.h"
#include "curvy/base/zipfile.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/perspectivegizmo.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/graph/serializeValue.h>
#include <jitnodes/core/tidyJson.h>
#include <json5/json5.hpp>
#include <json5/json5_builder.hpp>
#include <json5/json5_input.hpp>
#include <json5/json5_output.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>

#ifndef CURVY_VERSION
#define CURVY_VERSION "0"
#endif

namespace curvy {

    namespace {

        constexpr int kFileVersion = kCurvyFileVersion;

        void step(TaskProgress* progress, float fraction) {
            if (progress != nullptr) {
                progress->check();
                progress->set(fraction);
            }
        }

        // A float as the shortest decimal that reads back to the same float, so 0.1f is written 0.1 and not 0.10000000149011612.
        json5::value real(float value) {
            char buffer[32];
            const auto written = std::to_chars(buffer, buffer + sizeof(buffer), value);
            double widened = double(value);
            std::from_chars(buffer, written.ptr, widened);
            return json5::value(widened);
        }

        std::string utcNow() {
            const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm parts{};
            gmtime_s(&parts, &now);
            char buffer[32];
            std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &parts);
            return buffer;
        }

        struct Bad : std::runtime_error {
            using std::runtime_error::runtime_error;
        };

        [[noreturn]] void fail(const std::string& what) { throw Bad(what); }

        bool find(const json5::value& object, const char* key, json5::value& out) {
            if (!object.is_object()) {
                return false;
            }
            for (auto [name, child] : json5::object_view(object)) {
                if (std::string_view(name) == key) {
                    out = child;
                    return true;
                }
            }
            return false;
        }

        json5::value need(const json5::value& object, const char* key, const std::string& where) {
            json5::value out;
            if (!find(object, key, out)) {
                fail(where + ": missing \"" + key + "\"");
            }
            return out;
        }

        double number(const json5::value& value, const std::string& where) {
            if (!value.is_number() || !std::isfinite(value.get<double>())) {
                fail(where + " must be a number");
            }
            return value.get<double>();
        }

        double numberOr(const json5::value& object, const char* key, double fallback, const std::string& where) {
            json5::value v;
            return find(object, key, v) ? number(v, where + "." + key) : fallback;
        }

        std::string stringOr(const json5::value& object, const char* key, const std::string& fallback, const std::string& where) {
            json5::value v;
            if (!find(object, key, v)) {
                return fallback;
            }
            if (!v.is_string()) {
                fail(where + "." + key + " must be a string");
            }
            return v.get_c_str();
        }

        newui::Color colorOf(const json5::value& value, const std::string& where) {
            const json5::array_view list(value);
            if (!list.is_valid() || list.size() != 4) {
                fail(where + " must be a colour: [r, g, b, alpha]");
            }
            float c[4];
            for (std::size_t i = 0; i < 4; ++i) {
                c[i] = float(number(list[i], where));
                if (!(c[i] >= 0.0f && c[i] <= 1.0f)) {
                    fail(where + " components must be between 0 and 1");
                }
            }
            return newui::Color(c[0], c[1], c[2], c[3]);
        }

        // The metadata's fields in the meta object being built; empty ones are left out.
        void writeMetadata(json5::builder& b, const DocumentMetadata& meta) {
            const auto text = [&b](const char* key, const std::string& value) {
                if (!value.empty()) {
                    b[key] = b.new_string(value);
                }
            };
            const auto list = [&b](const char* key, const std::vector<std::string>& values) {
                if (values.empty()) {
                    return;
                }
                b.push_array();
                for (const std::string& value : values) {
                    b += b.new_string(value);
                }
                b[key] = b.pop();
            };
            text("title", meta.title);
            list("authors", meta.authors);
            text("description", meta.description);
            list("keywords", meta.keywords);
            text("copyright", meta.copyright);
            text("licence", meta.licence);
            text("created", meta.created);
            text("modified", meta.modified);
            if (!meta.custom.empty()) {
                b.push_array();
                for (const MetadataField& field : meta.custom) {
                    b.push_object();
                    b["name"] = b.new_string(field.name);
                    b["type"] = b.new_string(fieldTypeName(field.type));
                    b["value"] = b.new_string(field.value);
                    b += b.pop();
                }
                b["custom"] = b.pop();
            }
            if (meta.location) {
                b.push_object();
                b["latitude"] = json5::value(meta.location->latitude);
                b["longitude"] = json5::value(meta.location->longitude);
                if (meta.location->altitude) {
                    b["altitude"] = json5::value(*meta.location->altitude);
                }
                text("place", meta.location->placeName);
                b["location"] = b.pop();
            }
        }

        // Lenient like the view: a field of the wrong kind, a custom field that is not of its type and a location out of range are dropped.
        DocumentMetadata readMetadata(const json5::value& meta) {
            DocumentMetadata out;
            const auto text = [&meta](const char* key) {
                json5::value v;
                return find(meta, key, v) && v.is_string() ? std::string(v.get_c_str()) : std::string();
            };
            const auto list = [&meta](const char* key) {
                std::vector<std::string> values;
                json5::value v;
                if (find(meta, key, v)) {
                    const json5::array_view entries(v);
                    for (std::size_t i = 0; entries.is_valid() && i < entries.size(); ++i) {
                        if (entries[i].is_string() && *entries[i].get_c_str() != '\0') {
                            values.push_back(entries[i].get_c_str());
                        }
                    }
                }
                return values;
            };
            out.title = text("title");
            out.authors = list("authors");
            out.description = text("description");
            out.keywords = list("keywords");
            out.copyright = text("copyright");
            out.licence = text("licence");
            out.created = text("created");
            out.modified = text("modified");
            json5::value customPart;
            if (find(meta, "custom", customPart)) {
                const json5::array_view entries(customPart);
                for (std::size_t i = 0; entries.is_valid() && i < entries.size(); ++i) {
                    json5::value name, type, value;
                    if (!find(entries[i], "name", name) || !find(entries[i], "type", type) || !find(entries[i], "value", value) || !name.is_string() ||
                        !type.is_string() || !value.is_string() || *name.get_c_str() == '\0' || out.field(name.get_c_str()) != nullptr) {
                        continue;
                    }
                    const std::optional<MetadataFieldType> kind = fieldTypeFromName(type.get_c_str());
                    const std::optional<std::string> stored = kind ? normalisedFieldValue(*kind, value.get_c_str()) : std::nullopt;
                    if (stored) {
                        out.custom.push_back(MetadataField{name.get_c_str(), *kind, *stored});
                    }
                }
            }
            json5::value locationPart;
            if (find(meta, "location", locationPart) && locationPart.is_object()) {
                json5::value latitude, longitude, altitude, place;
                if (find(locationPart, "latitude", latitude) && find(locationPart, "longitude", longitude) && latitude.is_number() && longitude.is_number()) {
                    GeoLocation location;
                    location.latitude = latitude.get<double>();
                    location.longitude = longitude.get<double>();
                    if (find(locationPart, "altitude", altitude) && altitude.is_number()) {
                        location.altitude = altitude.get<double>();
                    }
                    if (find(locationPart, "place", place) && place.is_string()) {
                        location.placeName = place.get_c_str();
                    }
                    if (locationProblem(location).empty()) {
                        out.location = location;
                    }
                }
            }
            return out;
        }

        void writeViewIds(json5::builder& b, const char* key, const std::vector<jitnodes::NodeId>& ids) {
            if (ids.empty()) {
                return;
            }
            b.push_array();
            for (jitnodes::NodeId id : ids) {
                b += json5::value(double(id));
            }
            b[key] = b.pop();
        }

        bool readViewNumber(const json5::value& object, const char* key, double& out) {
            json5::value v;
            if (!find(object, key, v) || !v.is_number() || !std::isfinite(v.get<double>())) {
                return false;
            }
            out = v.get<double>();
            return true;
        }

        bool readViewPair(const json5::value& object, const char* key, double (&out)[2]) {
            json5::value v;
            if (!find(object, key, v)) {
                return false;
            }
            const json5::array_view list(v);
            if (!list.is_valid() || list.size() != 2 || !list[0].is_number() || !list[1].is_number()) {
                return false;
            }
            out[0] = list[0].get<double>();
            out[1] = list[1].get<double>();
            return std::isfinite(out[0]) && std::isfinite(out[1]);
        }

        std::vector<jitnodes::NodeId> readViewIds(const json5::value& object, const char* key) {
            std::vector<jitnodes::NodeId> ids;
            json5::value v;
            if (!find(object, key, v)) {
                return ids;
            }
            const json5::array_view list(v);
            if (!list.is_valid()) {
                return ids;
            }
            for (std::size_t i = 0; i < list.size(); ++i) {
                if (!list[i].is_number() || !(list[i].get<double>() >= 0.0 && list[i].get<double>() < 4e9)) {
                    return {};
                }
                ids.push_back(jitnodes::NodeId(list[i].get<double>()));
            }
            return ids;
        }

        // The optional "view" section. Reading is lenient: a view is a convenience, so a part that is missing or malformed is dropped and the
        // file still opens (the page is then fitted as for any file without a view).
        // `artboard` is the active one, invalidNodeId when it is the first (what a file without it opens with).
        // `camera` likewise.
        void writeViewSection(json5::builder& b, const ViewState& view, jitnodes::NodeId artboard, jitnodes::NodeId camera) {
            b.push_object();
            if (view.canvas) {
                b.push_object();
                b["zoom"] = real(view.canvas->zoom);
                b.push_array();
                b += real(view.canvas->panX);
                b += real(view.canvas->panY);
                b["pan"] = b.pop();
                b["canvas"] = b.pop();
            }
            if (view.graph) {
                const GraphViewState& graph = *view.graph;
                b.push_object();
                b["open"] = json5::value(graph.open ? 1.0 : 0.0);
                writeViewIds(b, "level", graph.level);
                if (graph.placed) {
                    b["zoom"] = json5::value(graph.zoom);
                    b.push_array();
                    b += json5::value(graph.panX);
                    b += json5::value(graph.panY);
                    b["pan"] = b.pop();
                }
                writeViewIds(b, "selected", graph.selected);
                b["graph"] = b.pop();
            }
            if (view.activeLayer.valid()) {
                b.push_array();
                b += json5::value(double(view.activeLayer.scope));
                b += json5::value(double(view.activeLayer.id));
                b["activeLayer"] = b.pop();
            }
            if (!view.points.empty()) {
                b.push_array();
                for (const PointsViewState& part : view.points) {
                    b.push_object();
                    writeViewIds(b, "path", part.path);
                    writeViewIds(b, "anchors", part.anchors);
                    b += b.pop();
                }
                b["points"] = b.pop();
            }
            if (artboard != jitnodes::invalidNodeId) {
                b["activeArtboard"] = json5::value(double(artboard));
            }
            if (camera != jitnodes::invalidNodeId) {
                b["activeCamera"] = json5::value(double(camera));
            }
            b["view"] = b.pop();
        }

        // The node the view section keeps under `key`; invalidNodeId when there is none.
        jitnodes::NodeId readActive(const json5::value& root, const char* key) {
            json5::value part;
            double id = 0.0;
            const bool given = find(root, "view", part) && part.is_object() && readViewNumber(part, key, id) && id >= 1.0 && id < 4e9;
            return given ? jitnodes::NodeId(id) : jitnodes::invalidNodeId;
        }

        ViewState readViewSection(const json5::value& root) {
            ViewState view;
            json5::value part;
            if (!find(root, "view", part) || !part.is_object()) {
                return view;
            }
            json5::value canvasPart;
            if (find(part, "canvas", canvasPart)) {
                double zoom = 0.0;
                double pan[2] = {0.0, 0.0};
                if (readViewNumber(canvasPart, "zoom", zoom) && zoom > 0.0 && readViewPair(canvasPart, "pan", pan)) {
                    view.canvas = CanvasViewState{float(zoom), float(pan[0]), float(pan[1])};
                }
            }
            json5::value graphPart;
            if (find(part, "graph", graphPart) && graphPart.is_object()) {
                GraphViewState graph;
                double open = 0.0;
                graph.open = readViewNumber(graphPart, "open", open) && open != 0.0;
                graph.level = readViewIds(graphPart, "level");
                graph.selected = readViewIds(graphPart, "selected");
                double pan[2] = {0.0, 0.0};
                if (readViewNumber(graphPart, "zoom", graph.zoom) && graph.zoom > 0.0 && readViewPair(graphPart, "pan", pan)) {
                    graph.placed = true;
                    graph.panX = pan[0];
                    graph.panY = pan[1];
                }
                view.graph = std::move(graph);
            }
            double layer[2] = {0.0, 0.0};
            if (readViewPair(part, "activeLayer", layer) && layer[0] >= 0.0 && layer[0] < 4e9 && layer[1] >= 0.0 && layer[1] < 4e9) {
                view.activeLayer = NodeRef(std::uint32_t(layer[0]), jitnodes::NodeId(layer[1]));
            }
            json5::value pointsPart;
            if (find(part, "points", pointsPart)) {
                const json5::array_view list(pointsPart);
                for (std::size_t i = 0; list.is_valid() && i < list.size(); ++i) {
                    PointsViewState points{readViewIds(list[i], "path"), readViewIds(list[i], "anchors")};
                    if (!points.path.empty() && !points.anchors.empty()) {
                        view.points.push_back(std::move(points));
                    }
                }
            }
            return view;
        }

        // Written beside the target and renamed over it, so a crash or a full disk leaves the previous version whole.
        bool writeAtomically(const std::string& path, const std::function<void(std::ostream&)>& write) {
            const std::filesystem::path target = std::filesystem::u8path(path);
            std::filesystem::path temporary = target;
            temporary += ".tmp";
            std::error_code error;
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                if (!out) {
                    return false;
                }
                try {
                    write(out);
                } catch (...) {
                    out.close();
                    std::filesystem::remove(temporary, error);
                    throw;
                }
                out.flush();
                if (!out) {
                    out.close();
                    std::filesystem::remove(temporary, error);
                    return false;
                }
            }
            std::filesystem::rename(temporary, target, error);
            if (error) {
                std::filesystem::remove(temporary, error);
                return false;
            }
            return true;
        }

        const char* const kPackageDrawing = "drawing.json5";
        const std::string kPackagePictures = "pictures/";

        std::string packageName(const Picture& picture) { return kPackagePictures + picture.key() + "." + picture.extension(); }

        // Brings the package at `path` up to date without writing again the pictures it has: what is new goes behind its end, and the old
        // package stays whole until all of it is there. False, with the file as it was, when there is no package there, it holds a picture
        // that is not in `held`, too much of it would be left over, or it cannot be written: then a whole new one is due.
        bool updatePackage(const std::string& path, const std::string& drawing, const std::map<std::string, PictureHandle>& held, TaskProgress* progress) {
            const std::filesystem::path target = std::filesystem::u8path(path);
            std::fstream file(target, std::ios::binary | std::ios::in | std::ios::out);
            if (!file) {
                return false;
            }
            std::uint64_t before = 0;
            const auto putBack = [&]() {
                file.close();
                std::error_code error;
                std::filesystem::resize_file(target, before, error);
            };
            try {
                char head[4] = {};
                file.read(head, sizeof(head));
                if (!ZipReader::recognises(std::string_view(head, std::size_t(file.gcount())))) {
                    return false;
                }
                file.clear();
                ZipReader old(file);
                std::set<std::string> wanted;
                std::uint64_t kept = 0, added = 0;
                for (const auto& [key, picture] : held) {
                    const std::string name = packageName(*picture);
                    wanted.insert(name);
                    kept += old.taken(name);
                    added += old.has(name) ? 0 : picture->bytes().size();
                }
                const std::vector<std::string> names = old.names();
                const bool dropped = std::any_of(names.begin(), names.end(), [&](const std::string& name) { return name != kPackageDrawing && wanted.count(name) == 0; });
                constexpr std::uint64_t kLargest = 0xF0000000ull;   // a package cannot pass 4 GB
                if (!old.whole() || dropped || old.length() - kept > kept / 4 || old.length() + added + drawing.size() > kLargest) {
                    return false;
                }
                before = old.length();
                ZipWriter package(file, old);
                package.add(kPackageDrawing, drawing, true);
                std::size_t done = 0;
                for (const auto& [key, picture] : held) {
                    const std::string name = packageName(*picture);
                    if (!package.keep(name, picture->bytes().size())) {
                        package.add(name, picture->bytes(), picture->extension() == "bmp");
                    }
                    step(progress, 0.6f + 0.35f * float(++done) / float(held.size()));
                }
                package.finish();
                file.flush();
                if (!file) {
                    putBack();
                    return false;
                }
                package.wipeDropped();
                return true;
            } catch (const TaskCancelled&) {
                putBack();
                throw;
            } catch (const std::exception&) {
                if (before > 0) {
                    putBack();
                }
                return false;
            }
        }

        struct FilePictures {
            bool folder = false;
            std::vector<PictureHandle> held;            // until the graph's nodes hold them
            std::map<std::string, std::string> moved;   // linked files found by their place beside the document
        };

        // Lenient: a picture that is not there or damaged is missing in the document, which opens all the same.
        FilePictures readPictures(const json5::value& root, const std::string& path, ZipReader* package) {
            FilePictures out;
            json5::value part, list;
            if (!find(root, "pictures", part)) {
                return out;
            }
            const auto textIn = [](const json5::value& object, const char* key) {
                json5::value text;
                return find(object, key, text) && text.is_string() ? std::string(text.get_c_str()) : std::string();
            };
            const std::filesystem::path home = std::filesystem::u8path(path).parent_path();
            const std::string folder = textIn(part, "folder");
            out.folder = !folder.empty();
            // Only the name of a folder beside the document is followed, never a path out of it.
            std::vector<std::filesystem::path> folders = {std::filesystem::u8path(SketchDocument::pictureFolderOf(path))};
            if (out.folder) {
                folders.push_back(home / std::filesystem::u8path(folder).filename());
            }
            const auto bytesOf = [&](const std::string& file) -> std::optional<std::string> {
                if (package != nullptr) {
                    try {
                        return package->read(kPackagePictures + file);
                    } catch (const std::exception&) {
                        return std::nullopt;
                    }
                }
                for (const std::filesystem::path& place : folders) {
                    std::ifstream in(place / std::filesystem::u8path(file), std::ios::binary);
                    if (in) {
                        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    }
                }
                return std::nullopt;
            };
            if (find(part, "list", list) && list.is_array()) {
                for (const json5::value& entry : json5::array_view(list)) {
                    const std::string id = textIn(entry, "id"), type = textIn(entry, "type");
                    if (id.empty() || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) != 0; })) {
                        continue;
                    }
                    std::vector<std::string> types = {"png", "jpg", "webp", "tif", "bmp", "gif", "qoi"};
                    if (std::find(types.begin(), types.end(), type) != types.end()) {
                        types = {type};
                    }
                    for (const std::string& each : types) {
                        if (std::optional<std::string> bytes = bytesOf(id + "." + each)) {
                            const auto side = [&](const char* key) {
                                json5::value number;
                                const bool given = find(entry, key, number) && number.is_number();
                                return given && number.get<double>() >= 1.0 && number.get<double>() < 1e6 ? int(number.get<double>()) : 0;
                            };
                            out.held.push_back(pictures::add(std::move(*bytes), textIn(entry, "name"), side("width"), side("height")));
                            break;
                        }
                    }
                }
            }
            if (find(part, "links", list) && list.is_array()) {
                for (const json5::value& entry : json5::array_view(list)) {
                    const std::string file = textIn(entry, "file"), relative = textIn(entry, "relative");
                    if (file.empty() || relative.empty()) {
                        continue;
                    }
                    std::filesystem::path beside = (home / std::filesystem::u8path(relative)).lexically_normal();
                    beside.make_preferred();
                    std::error_code problem;
                    if (beside.u8string() != file && std::filesystem::exists(beside, problem)) {
                        out.moved[file] = beside.u8string();
                    }
                }
            }
            return out;
        }
    }

    void SketchDocument::runLocked(const std::function<void(const SketchDocument&)>& work) {
        requireUnlocked();
        LockGuard lock(*this);
        work(*this);
    }

    void SketchDocument::requireUnlocked() const {
        if (isLocked()) {
            throw std::runtime_error("the document is locked while it loads or saves");
        }
    }

    void SketchDocument::changed() {
        countEdit();
        markModified();
        updateAllViews();
    }

    void SketchDocument::setPpi(float ppi) {
        requireUnlocked();
        ppi = (std::max)(ppi, 1.0f);
        if (ppi != ppi_) {
            ppi_ = ppi;
            changed();
        }
    }

    void SketchDocument::setUnits(const DocumentUnits& units) {
        requireUnlocked();
        if (units != units_) {
            units_ = units;
            changed();
        }
    }

    void SketchDocument::setName(const std::string& name) {
        requireUnlocked();
        if (name != name_) {
            name_ = name;
            changed();
        }
    }

    void SketchDocument::setColorMode(ColorSpace mode) {
        requireUnlocked();
        if ((mode == ColorSpace::RGB || mode == ColorSpace::CMYK) && mode != colorMode_) {
            colorMode_ = mode;
            changed();
        }
    }

    // ---- Animation ----

    void SketchDocument::setFrameRange(const FrameRange& range) {
        requireUnlocked();
        if (range.first < 0 || range.last <= range.first || range.last > FrameRange::kMostFrames) {
            throw std::runtime_error("the animation needs a first frame of 0 or more and a later last frame, at most " +
                                     std::to_string(FrameRange::kMostFrames));
        }
        if (range == frameRange_) {
            return;
        }
        const FrameRange before = frameRange_;
        const auto apply = [this](const FrameRange& value) {
            frameRange_ = value;
            changed();
            onTimelineChanged(*this);
        };
        auto applied = std::make_shared<bool>(false);   // push() runs doIt at once, which makes the edit
        undoStack_.push({"Change Frame Range",
            [apply, range, applied]() {
                *applied = true;
                apply(range);
            },
            [apply, before]() { apply(before); }});
    }

    void SketchDocument::setFrameRate(double rate) {
        requireUnlocked();
        if (!std::isfinite(rate) || rate <= 0.0 || rate > kMostFrameRate) {
            throw std::runtime_error("the frame rate must be more than 0 and at most " + std::to_string(int(kMostFrameRate)));
        }
        if (rate == network().fps()) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        network().setFps(rate);
        for (const jitnodes::NodeId id : network().nodeIds()) {
            network().markDirty(id);   // expressions that read `frame` give other values now
        }
        commitGraphEdit(before, "Change Frame Rate");
        onTimelineChanged(*this);
    }

    std::optional<FrameRange> SketchDocument::workRange() const {
        if (!workRange_) {
            return std::nullopt;
        }
        const FrameRange inside{(std::max)(workRange_->first, frameRange_.first), (std::min)(workRange_->last, frameRange_.last)};
        if (inside.first > inside.last) {
            return std::nullopt;
        }
        return inside;
    }

    void SketchDocument::setWorkRange(const std::optional<FrameRange>& range) {
        requireUnlocked();
        if (range && (range->first < 0 || range->last < range->first || range->last > FrameRange::kMostFrames)) {
            throw std::runtime_error("the work range needs a first frame of 0 or more and a last frame that is not before it");
        }
        if (range == workRange_) {
            return;
        }
        workRange_ = range;
        changed();
        onTimelineChanged(*this);
    }

    // ---- Guides ----

    void SketchDocument::requireGuidesUnlocked() const {
        if (guidesLocked_) {
            throw std::runtime_error("the guides are locked");
        }
    }

    void SketchDocument::editGuides(const std::string& description, const std::function<void()>& edit) {
        requireUnlocked();
        const auto before = std::make_shared<const std::vector<Guide>>(guides_);
        edit();
        const auto after = std::make_shared<const std::vector<Guide>>(guides_);
        if (*before == *after) {
            return;
        }
        auto applied = std::make_shared<bool>(true);   // push() runs doIt at once, and the edit is already made
        undoStack_.push({description,
            [this, after, applied]() {
                if (*applied) {
                    *applied = false;
                } else {
                    guides_ = *after;
                    changed();
                    onGuidesChanged(*this);
                }
            },
            [this, before]() {
                guides_ = *before;
                changed();
                onGuidesChanged(*this);
            }});
        changed();
        onGuidesChanged(*this);
    }

    std::size_t SketchDocument::addGuide(bool vertical, double position) {
        if (!std::isfinite(position)) {
            throw std::runtime_error("a guide position must be a finite number");
        }
        editGuides("Add Guide", [&]() { guides_.push_back(Guide{vertical, position}); });
        return guides_.size() - 1;
    }

    void SketchDocument::moveGuide(std::size_t index, double position) {
        if (index >= guides_.size()) {
            throw std::runtime_error("there is no guide " + std::to_string(index));
        }
        if (!std::isfinite(position)) {
            throw std::runtime_error("a guide position must be a finite number");
        }
        requireGuidesUnlocked();
        editGuides("Move Guide", [&]() { guides_[index].position = position; });
    }

    void SketchDocument::removeGuide(std::size_t index) {
        if (index >= guides_.size()) {
            throw std::runtime_error("there is no guide " + std::to_string(index));
        }
        requireGuidesUnlocked();
        editGuides("Delete Guide", [&]() { guides_.erase(guides_.begin() + std::ptrdiff_t(index)); });
    }

    bool SketchDocument::clearGuides() {
        if (guides_.empty()) {
            return false;
        }
        requireGuidesUnlocked();
        editGuides("Clear Guides", [&]() { guides_.clear(); });
        return true;
    }

    void SketchDocument::setRulerOrigin(const RulerOrigin& origin) {
        requireUnlocked();
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y)) {
            throw std::runtime_error("the ruler origin must be a finite number");
        }
        if (origin != rulerOrigin_) {
            rulerOrigin_ = origin;
            changed();
            onGuidesChanged(*this);
        }
    }

    void SketchDocument::setGuidesLocked(bool locked) {
        requireUnlocked();
        if (locked != guidesLocked_) {
            guidesLocked_ = locked;
            onGuidesChanged(*this);
        }
    }

    void SketchDocument::setGuidesVisible(bool visible) {
        requireUnlocked();
        if (visible != guidesVisible_) {
            guidesVisible_ = visible;
            updateAllViews();
            onGuidesChanged(*this);
        }
    }

    // ---- Trace layer ----

    void SketchDocument::editTrace(const std::string& description, const std::function<void()>& edit) {
        requireUnlocked();
        if (trace_.locked()) {
            throw std::runtime_error("the trace layer is locked");
        }
        struct Snapshot {
            std::vector<TraceItem> items;
            PerspectiveRig rig;
            std::vector<TraceImage> images;
            bool operator==(const Snapshot& other) const { return items == other.items && rig == other.rig && images == other.images; }
        };
        const auto before = std::make_shared<const Snapshot>(Snapshot{trace_.items(), trace_.perspective(), trace_.images()});
        edit();
        const auto after = std::make_shared<const Snapshot>(Snapshot{trace_.items(), trace_.perspective(), trace_.images()});
        if (*before == *after) {
            return;
        }
        const auto restore = [this](const Snapshot& snapshot) {
            const bool visible = trace_.visible(), guides = trace_.guidesVisible(), locked = trace_.locked();
            const double opacity = trace_.opacity();
            trace_ = TraceLayer();
            for (const TraceItem& item : snapshot.items) {
                trace_.add(item);
            }
            for (const TraceImage& image : snapshot.images) {
                trace_.addImage(image);
            }
            trace_.perspective() = snapshot.rig;
            trace_.setVisible(visible);
            trace_.setGuidesVisible(guides);
            trace_.setLocked(locked);
            trace_.setOpacity(opacity);
            changed();
            onTraceChanged(*this);
        };
        auto applied = std::make_shared<bool>(true);   // push() runs doIt at once, and the edit is already made
        undoStack_.push({description,
            [applied, after, restore]() {
                if (*applied) {
                    *applied = false;
                } else {
                    restore(*after);
                }
            },
            [before, restore]() { restore(*before); }});
        changed();
        onTraceChanged(*this);
    }

    std::size_t SketchDocument::addTraceItem(const TraceItem& item) {
        editTrace("Add Trace Shape", [&]() { trace_.add(item); });
        return trace_.items().size() - 1;
    }

    void SketchDocument::setTraceItem(std::size_t index, const TraceItem& item) {
        editTrace("Edit Trace Shape", [&]() { trace_.set(index, item); });
    }

    void SketchDocument::removeTraceItem(std::size_t index) {
        editTrace("Delete Trace Shape", [&]() { trace_.remove(index); });
    }

    void SketchDocument::moveTraceItems(const std::vector<std::size_t>& indices, double dx, double dy) {
        if (!std::isfinite(dx) || !std::isfinite(dy)) {
            throw std::runtime_error("a trace shape can only move by a finite distance");
        }
        for (const std::size_t index : indices) {
            if (index >= trace_.items().size()) {
                throw std::runtime_error("no such trace shape");
            }
        }
        if (indices.empty() || (dx == 0.0 && dy == 0.0)) {
            return;
        }
        editTrace("Move Trace Shapes", [&]() {
            const std::set<std::size_t> once(indices.begin(), indices.end());
            for (const std::size_t index : once) {
                trace_.set(index, trace_.items()[index].translated(dx, dy));
            }
        });
    }

    void SketchDocument::scaleTraceItems(const std::vector<std::size_t>& indices, const BLPoint& pivot, double sx, double sy) {
        if (!(sx > 0.0) || !(sy > 0.0) || !std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(pivot.x) || !std::isfinite(pivot.y)) {
            throw std::runtime_error("a trace shape can only be scaled by a positive finite factor");
        }
        for (const std::size_t index : indices) {
            if (index >= trace_.items().size()) {
                throw std::runtime_error("no such trace shape");
            }
        }
        if (indices.empty() || (sx == 1.0 && sy == 1.0)) {
            return;
        }
        editTrace("Resize Trace Shapes", [&]() {
            const std::set<std::size_t> once(indices.begin(), indices.end());
            for (const std::size_t index : once) {
                trace_.set(index, trace_.items()[index].scaledAbout(pivot, sx, sy));
            }
        });
    }

    void SketchDocument::transformTraceItems(const std::vector<std::size_t>& indices, const TraceTransform& transform) {
        if (!transform.valid()) {
            throw std::runtime_error("a trace shape can only be transformed by a positive finite scale, a finite angle and a finite move");
        }
        for (const std::size_t index : indices) {
            if (index >= trace_.items().size()) {
                throw std::runtime_error("no such trace shape");
            }
        }
        if (indices.empty() || transform.identity()) {
            return;
        }
        editTrace("Transform Trace Shapes", [&]() {
            const std::set<std::size_t> once(indices.begin(), indices.end());
            for (const std::size_t index : once) {
                trace_.set(index, transform.apply(trace_.items()[index]));
            }
        });
    }

    void SketchDocument::rotateTraceItems(const std::vector<std::size_t>& indices, const BLPoint& pivot, double radians) {
        if (!std::isfinite(radians) || !std::isfinite(pivot.x) || !std::isfinite(pivot.y)) {
            throw std::runtime_error("a trace shape can only be rotated by a finite angle about a finite point");
        }
        for (const std::size_t index : indices) {
            if (index >= trace_.items().size()) {
                throw std::runtime_error("no such trace shape");
            }
        }
        if (indices.empty() || radians == 0.0) {
            return;
        }
        editTrace("Rotate Trace Shapes", [&]() {
            const std::set<std::size_t> once(indices.begin(), indices.end());
            for (const std::size_t index : once) {
                trace_.set(index, trace_.items()[index].rotatedAbout(pivot, radians));
            }
        });
    }

    void SketchDocument::removeTraceItems(const std::vector<std::size_t>& indices) {
        for (const std::size_t index : indices) {
            if (index >= trace_.items().size()) {
                throw std::runtime_error("no such trace shape");
            }
        }
        if (indices.empty()) {
            return;
        }
        editTrace("Delete Trace Shapes", [&]() {
            const std::set<std::size_t, std::greater<std::size_t>> once(indices.begin(), indices.end());
            for (const std::size_t index : once) {
                trace_.remove(index);
            }
        });
    }

    std::size_t SketchDocument::addTraceImage(const std::string& path) {
        requireUnlocked();
        if (trace_.locked()) {
            throw std::runtime_error("the trace layer is locked");
        }
        TraceImage image;
        std::string error;
        if (!TraceImage::load(path, image, &error)) {
            throw std::runtime_error(error);
        }
        const double room = 0.9;
        const double fit = (std::min)({1.0, room * double(pageWidth()) / image.width, room * double(pageHeight()) / image.height});
        if (fit > 0.0 && std::isfinite(fit)) {
            image.width *= fit;
            image.height *= fit;
        }
        const BLRect sheet = pageRect();
        image.x = sheet.x + (sheet.w - image.width) * 0.5;
        image.y = sheet.y + (sheet.h - image.height) * 0.5;
        editTrace("Add Trace Image", [&]() { trace_.addImage(image); });
        return trace_.images().size() - 1;
    }

    void SketchDocument::setTraceImage(std::size_t index, const TraceImage& image) {
        if (index >= trace_.images().size()) {
            throw std::runtime_error("no such trace image");
        }
        TraceImage next = image;
        if (next.path != trace_.images()[index].path) {
            if (!next.reload()) {
                throw std::runtime_error("the file is not an image this program can read");
            }
        } else if (!next.loaded()) {
            next.pixels = trace_.images()[index].pixels;
            next.pixelWidth = trace_.images()[index].pixelWidth;
            next.pixelHeight = trace_.images()[index].pixelHeight;
        }
        editTrace("Edit Trace Image", [&]() { trace_.setImage(index, next); });
    }

    void SketchDocument::removeTraceImage(std::size_t index) {
        if (index >= trace_.images().size()) {
            throw std::runtime_error("no such trace image");
        }
        editTrace("Delete Trace Image", [&]() { trace_.removeImage(index); });
    }

    std::size_t SketchDocument::addVanishingPoint(double x, double y) {
        if (trace_.perspective().points().size() >= PerspectiveRig::kMaxPoints) {
            throw std::runtime_error("a perspective rig has at most three vanishing points");
        }
        if (!std::isfinite(x) || !std::isfinite(y)) {
            throw std::runtime_error("a vanishing point must be a finite position");
        }
        editTrace("Add Vanishing Point", [&]() { trace_.perspective().add(BLPoint(x, y)); });
        return trace_.perspective().points().size() - 1;
    }

    void SketchDocument::setVanishingPoint(std::size_t index, double x, double y) {
        if (index >= trace_.perspective().points().size()) {
            throw std::runtime_error("no such vanishing point");
        }
        if (!std::isfinite(x) || !std::isfinite(y)) {
            throw std::runtime_error("a vanishing point must be a finite position");
        }
        editTrace("Move Vanishing Point", [&]() { trace_.perspective().set(index, BLPoint(x, y)); });
    }

    void SketchDocument::removeVanishingPoint(std::size_t index) {
        if (index >= trace_.perspective().points().size()) {
            throw std::runtime_error("no such vanishing point");
        }
        editTrace("Delete Vanishing Point", [&]() { trace_.perspective().remove(index); });
    }

    bool SketchDocument::clearPerspective() {
        if (trace_.perspective().empty()) {
            return false;
        }
        editTrace("Clear Perspective", [&]() { trace_.perspective().clear(); });
        return true;
    }

    void SketchDocument::setPerspectiveStep(double degrees) {
        if (!std::isfinite(degrees)) {
            throw std::runtime_error("the perspective step must be a finite number of degrees");
        }
        editTrace("Perspective Lines", [&]() { trace_.perspective().setStep(degrees); });
    }

    void SketchDocument::setPerspectiveStyle(PerspectiveRig::GuideStyle style) {
        editTrace("Perspective Guide Style", [&]() { trace_.perspective().setGuideStyle(style); });
    }

    void SketchDocument::setPerspectiveActive(std::size_t index) {
        if (index >= trace_.perspective().points().size()) {
            throw std::runtime_error("no such vanishing point");
        }
        if (index != trace_.perspective().active()) {
            trace_.perspective().setActive(index);
            updateAllViews();
        }
    }

    void SketchDocument::setupPerspective(int kind, int variant, double x, double y, double scale) {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(scale) || scale <= 0.0) {
            throw std::runtime_error("the perspective setup needs a finite position and a scale above zero");
        }
        const std::vector<BLPoint> points = PerspectiveGizmo::setup(kind, variant, BLPoint(x, y), scale);
        if (points.empty()) {
            throw std::runtime_error("a perspective setup has 1 to 3 points and variant 1 to 3");
        }
        setPerspectivePoints(points);
        trace_.perspective().setActive(0);
    }

    void SketchDocument::setPerspectivePoints(const std::vector<BLPoint>& points) {
        PerspectiveRig check;
        if (!check.setPoints(points)) {
            throw std::runtime_error("a perspective rig has at most three vanishing points, each a finite position");
        }
        editTrace("Set Up Perspective", [&]() { trace_.perspective().setPoints(points); });
    }

    bool SketchDocument::clearTrace() {
        if (trace_.empty()) {
            return false;
        }
        editTrace("Clear Trace Layer", [&]() { trace_.clear(); });
        return true;
    }

    void SketchDocument::setTraceVisible(bool visible) {
        requireUnlocked();
        if (visible != trace_.visible()) {
            trace_.setVisible(visible);
            updateAllViews();
            onTraceChanged(*this);
        }
    }

    void SketchDocument::setTraceGuidesVisible(bool visible) {
        requireUnlocked();
        if (visible != trace_.guidesVisible()) {
            trace_.setGuidesVisible(visible);
            updateAllViews();
            onTraceChanged(*this);
        }
    }

    void SketchDocument::setTraceOpacity(double opacity) {
        requireUnlocked();
        const double before = trace_.opacity();
        trace_.setOpacity(opacity);
        if (trace_.opacity() != before) {
            updateAllViews();
            onTraceChanged(*this);
        }
    }

    void SketchDocument::setTraceLocked(bool locked) {
        requireUnlocked();
        if (locked != trace_.locked()) {
            trace_.setLocked(locked);
            onTraceChanged(*this);
        }
    }

    // ---- Swatches and palettes ----

    void SketchDocument::clampActivePalette() {
        if (activePalette_ >= palettes_.size()) {
            activePalette_ = palettes_.empty() ? 0 : palettes_.size() - 1;
        }
    }

    Palette& SketchDocument::paletteAt(std::size_t index) {
        if (index >= palettes_.size()) {
            throw std::runtime_error("there is no palette " + std::to_string(index));
        }
        return palettes_[index];
    }

    Swatch& SketchDocument::swatchAt(std::size_t palette, std::size_t index) {
        Palette& list = paletteAt(palette);
        if (index >= list.swatches.size()) {
            throw std::runtime_error("palette \"" + list.name + "\" has no swatch " + std::to_string(index));
        }
        return list.swatches[index];
    }

    void SketchDocument::editPalettes(const std::string& description, const std::function<void()>& edit, bool withGraph) {
        requireUnlocked();
        auto before = std::make_shared<const std::vector<Palette>>(palettes_);
        std::shared_ptr<const jitnodes::GraphSnapshot> graphBefore, graphAfter;
        if (withGraph) {
            graphBefore = std::make_shared<const jitnodes::GraphSnapshot>(snapshotGraph());
        }
        edit();
        auto after = std::make_shared<const std::vector<Palette>>(palettes_);
        bool graphSame = true;
        if (withGraph) {
            graphAfter = std::make_shared<const jitnodes::GraphSnapshot>(snapshotGraph());
            graphSame = jitnodes::sameGraph(*graphBefore, *graphAfter);
        }
        if (*before == *after && graphSame) {
            return;
        }
        auto applied = std::make_shared<bool>(true);   // push() runs doIt at once, and the edit is already made
        undoStack_.push({description,
            [this, after, graphAfter, applied]() {
                if (*applied) {
                    *applied = false;
                } else {
                    palettes_ = *after;
                    clampActivePalette();
                    if (graphAfter) {
                        restoreGraph(*graphAfter);
                    }
                    changed();
                    palettesChanged();
                }
            },
            [this, before, graphBefore]() {
                palettes_ = *before;
                clampActivePalette();
                if (graphBefore) {
                    restoreGraph(*graphBefore);
                }
                changed();
                palettesChanged();
            }});
        changed();
        palettesChanged();
    }

    void SketchDocument::forEachNode(const std::function<void(jitnodes::Network&, jitnodes::NodeId)>& visit) {
        const std::function<void(jitnodes::Network&)> walk = [&](jitnodes::Network& net) {
            for (const jitnodes::NodeId id : net.nodeIds()) {
                visit(net, id);
                if (jitnodes::Network* inner = contentsOf(net.node(id))) {
                    walk(*inner);
                }
            }
        };
        walk(network());
    }

    void SketchDocument::applyLink(std::uint32_t link, const Swatch* color) {
        forEachNode([&](jitnodes::Network& net, jitnodes::NodeId id) {
            jitnodes::Node& node = net.node(id);
            if (auto* look = dynamic_cast<AppearanceNode*>(&node)) {
                bool follows = false;
                look->editStops([&](GradientStop& stop) {
                    if (stop.link != link) {
                        return;
                    }
                    follows = true;
                    if (color == nullptr) {
                        stop.link = 0;
                        return;
                    }
                    stop.r = color->r;
                    stop.g = color->g;
                    stop.b = color->b;
                    stop.a = color->a;
                });
                if (follows) {
                    net.markDirty(id);
                }
            }
            const std::vector<std::string> tags = node.tags();
            for (const std::string& tag : tags) {
                std::uint32_t tied = 0;
                std::string group;
                if (!swatchlinks::parse(tag, tied, group) || tied != link) {
                    continue;
                }
                if (color == nullptr) {
                    node.removeTag(tag);
                    continue;
                }
                if (auto* look = dynamic_cast<AppearanceNode*>(&node); look != nullptr && group == swatchlinks::paintGroup) {
                    if (color->gradient && look->hasGradient()) {
                        node.setFloat("paint", float(int(color->gradient->kind)));
                        node.setFloat("spread", float(int(color->gradient->spread)));
                        node.setFloat("colorSpace", float(int(color->gradient->blend)));
                        look->setStops(color->gradient->stops);
                        net.markDirty(id);
                    }
                    continue;
                }
                swatchlinks::Channels channels;
                if (!swatchlinks::channels(node, group, channels)) {
                    continue;
                }
                node.setFloat(channels.r, color->r);
                node.setFloat(channels.g, color->g);
                node.setFloat(channels.b, color->b);
                if (!channels.a.empty()) {
                    node.setFloat(channels.a, color->a);
                }
                net.markDirty(id);
            }
        });
    }

    void SketchDocument::setActivePalette(std::size_t index) {
        requireUnlocked();
        if (index >= palettes_.size()) {
            throw std::runtime_error("there is no palette " + std::to_string(index));
        }
        activePalette_ = index;
        palettesChanged();
    }

    namespace {
        std::string uniqueName(const std::vector<Palette>& palettes, const std::string& wanted) {
            const auto taken = [&](const std::string& name) {
                return std::any_of(palettes.begin(), palettes.end(), [&](const Palette& p) { return p.name == name; });
            };
            std::string name = wanted;
            for (int n = 2; taken(name); ++n) {
                name = wanted + " " + std::to_string(n);
            }
            return name;
        }
    }

    std::size_t SketchDocument::addPalette(const std::string& name) {
        if (name.empty()) {
            throw std::runtime_error("a palette needs a name");
        }
        std::size_t index = 0;
        editPalettes("Add Palette", [&]() {
            palettes_.push_back(Palette{uniqueName(palettes_, name), {}});
            index = palettes_.size() - 1;
        });
        return index;
    }

    std::size_t SketchDocument::addPaletteFrom(const std::string& name, const std::vector<Swatch>& swatches) {
        if (name.empty()) {
            throw std::runtime_error("a palette needs a name");
        }
        if (swatches.empty()) {
            throw std::runtime_error("there are no colours for the palette");
        }
        std::size_t index = 0;
        editPalettes("Add Palette From Image", [&]() {
            Palette palette{uniqueName(palettes_, name), swatches};
            for (Swatch& swatch : palette.swatches) {
                swatch.link = 0;
            }
            palettes_.push_back(std::move(palette));
            index = palettes_.size() - 1;
            activePalette_ = index;
        });
        return index;
    }

    std::size_t SketchDocument::importPalettes(const std::vector<Palette>& palettes) {
        std::vector<const Palette*> usable;
        for (const Palette& palette : palettes) {
            if (!palette.swatches.empty()) {
                usable.push_back(&palette);
            }
        }
        if (usable.empty()) {
            throw std::runtime_error("there are no colours to import");
        }
        std::size_t last = 0;
        editPalettes("Import Palettes", [&]() {
            for (const Palette* source : usable) {
                Palette palette{uniqueName(palettes_, source->name.empty() ? std::string("Imported") : source->name), source->swatches};
                for (Swatch& swatch : palette.swatches) {
                    swatch.link = 0;
                }
                palettes_.push_back(std::move(palette));
                last = palettes_.size() - 1;
            }
            activePalette_ = last;
        });
        return last;
    }

    std::size_t SketchDocument::addSwatches(std::size_t palette, const std::vector<Swatch>& swatches) {
        Palette& list = paletteAt(palette);
        if (swatches.empty()) {
            throw std::runtime_error("there are no colours to add");
        }
        editPalettes("Add Swatches", [&]() {
            for (const Swatch& swatch : swatches) {
                list.swatches.push_back(swatch);
                list.swatches.back().link = 0;
            }
        });
        return list.swatches.size();
    }

    std::vector<SketchDocument::ColorRow> SketchDocument::colorRows() {
        std::vector<ColorRow> rows;
        std::vector<jitnodes::NodeId> path;
        const std::function<void(jitnodes::Network&)> walk = [&](jitnodes::Network& net) {
            const std::uint32_t scope = scopeOf(path);
            for (const jitnodes::NodeId id : net.nodeIds()) {
                jitnodes::Node& node = net.node(id);
                std::vector<std::string> groups;
                const auto* look = dynamic_cast<const AppearanceNode*>(&node);
                const bool gradient = look != nullptr && look->hasGradient();
                if (gradient) {
                    for (const GradientStop& stop : look->stopsAt(network().time())) {
                        ColorRow row;
                        row.node = NodeRef(scope, id);
                        row.color.r = stop.r;
                        row.color.g = stop.g;
                        row.color.b = stop.b;
                        row.color.a = stop.a;
                        row.link = stop.link;
                        rows.push_back(row);
                    }
                }
                for (const std::string& name : gradient ? std::vector<std::string>() : node.floatNames()) {
                    if (node.paramTagValue(name, "kind").value_or("") != "color") {
                        continue;
                    }
                    const std::string group = node.paramTagValue(name, "group").value_or("");
                    if (!group.empty() && std::find(groups.begin(), groups.end(), group) == groups.end()) {
                        groups.push_back(group);
                    }
                }
                for (const std::string& group : groups) {
                    swatchlinks::Channels channels;
                    if (!swatchlinks::channels(node, group, channels)) {
                        continue;
                    }
                    ColorRow row;
                    row.node = NodeRef(scope, id);
                    row.color.r = node.getFloat(channels.r);
                    row.color.g = node.getFloat(channels.g);
                    row.color.b = node.getFloat(channels.b);
                    row.color.a = channels.a.empty() ? 1.0f : node.getFloat(channels.a);
                    for (const std::string& tag : node.tags()) {
                        std::uint32_t tied = 0;
                        std::string tagGroup;
                        if (swatchlinks::parse(tag, tied, tagGroup) && tagGroup == group) {
                            row.link = tied;
                        }
                    }
                    rows.push_back(row);
                }
                if (jitnodes::Network* inner = contentsOf(node)) {
                    path.push_back(id);
                    walk(*inner);
                    path.pop_back();
                }
            }
        };
        walk(network());
        return rows;
    }

    namespace {
        std::uint32_t colorKey(const Swatch& color) {
            const auto byte = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
            return (byte(color.r) << 24) | (byte(color.g) << 16) | (byte(color.b) << 8) | byte(color.a);
        }

        // The scope of the layer or group a row's shape is in: a shape object's own scope stands for the one it is in.
        std::uint32_t holderScopeOf(const SketchDocument& document, const NodeRef& node) {
            if (node.scope == 0) {
                return 0;
            }
            const NodeRef holder = document.parentOfScope(node.scope);
            if (holder.valid() && document.hasNode(holder) && objecttree::asShapeObject(document.node(holder)) != nullptr) {
                return holder.scope;
            }
            return node.scope;
        }
    }

    std::vector<ColorUse> SketchDocument::colorsInUse(bool onlyInNoPalette) {
        std::set<std::uint32_t> inPalette;
        if (onlyInNoPalette) {
            for (const Palette& palette : palettes_) {
                for (const Swatch& swatch : palette.swatches) {
                    if (!swatch.gradient) {
                        inPalette.insert(colorKey(swatch));
                    }
                }
            }
        }
        std::vector<ColorUse> uses;
        std::vector<std::set<std::uint32_t>> scopes;
        std::map<std::uint32_t, std::size_t> found;
        for (const ColorRow& row : colorRows()) {
            const std::uint32_t key = colorKey(row.color);
            if (inPalette.count(key) != 0) {
                continue;
            }
            auto [it, isNew] = found.emplace(key, uses.size());
            if (isNew) {
                ColorUse use;
                use.color = row.color;
                use.color.name.clear();
                uses.push_back(use);
                scopes.emplace_back();
            }
            ++uses[it->second].rows;
            scopes[it->second].insert(holderScopeOf(*this, row.node));
        }
        for (std::size_t i = 0; i < uses.size(); ++i) {
            uses[i].groups = scopes[i].size();
        }
        std::stable_sort(uses.begin(), uses.end(), [](const ColorUse& a, const ColorUse& b) { return a.rows > b.rows; });
        return uses;
    }

    ColorUse SketchDocument::swatchUse(std::size_t palette, std::size_t index, std::vector<NodeRef>* users) {
        const Swatch swatch = swatchAt(palette, index);
        if (users != nullptr) {
            users->clear();
        }
        ColorUse use;
        use.color = swatch;
        std::set<std::uint32_t> scopes;
        if (swatch.gradient) {   // the nodes tied to it, or painted alike
            const std::string tie = swatchlinks::tag(swatch.link, swatchlinks::paintGroup);
            std::vector<jitnodes::NodeId> path;
            const std::function<void(jitnodes::Network&)> walk = [&](jitnodes::Network& net) {
                for (const jitnodes::NodeId id : net.nodeIds()) {
                    const auto* look = dynamic_cast<const AppearanceNode*>(&net.node(id));
                    const auto tags = net.node(id).tags();
                    if (look != nullptr && look->hasGradient() &&
                        (swatch.link != 0 ? std::find(tags.begin(), tags.end(), tie) != tags.end()
                                          : Swatch::ofGradient(look->gradientAt(network().time())).gradient == swatch.gradient)) {
                        const NodeRef ref(scopeOf(path), id);
                        ++use.rows;
                        scopes.insert(holderScopeOf(*this, ref));
                        if (users != nullptr) {
                            users->push_back(ref);
                        }
                    }
                    if (jitnodes::Network* inner = contentsOf(net.node(id))) {
                        path.push_back(id);
                        walk(*inner);
                        path.pop_back();
                    }
                }
            };
            walk(network());
            use.groups = scopes.size();
            return use;
        }
        for (const ColorRow& row : colorRows()) {
            if (swatch.link != 0 ? row.link != swatch.link : colorKey(row.color) != colorKey(swatch)) {
                continue;
            }
            ++use.rows;
            scopes.insert(holderScopeOf(*this, row.node));
            if (users != nullptr && std::find(users->begin(), users->end(), row.node) == users->end()) {
                users->push_back(row.node);
            }
        }
        use.groups = scopes.size();
        return use;
    }

    void SketchDocument::tieSwatch(const NodeRef& ref, const std::string& group, std::uint32_t link, bool clearAnimation) {
        requireUnlocked();
        const Swatch* swatch = nullptr;
        for (const Palette& palette : palettes_) {
            for (const Swatch& candidate : palette.swatches) {
                if (link != 0 && candidate.link == link) {
                    swatch = &candidate;
                }
            }
        }
        if (swatch == nullptr) {
            throw std::runtime_error("no linked swatch has the link " + std::to_string(link));
        }
        if (swatch->gradient) {
            throw std::runtime_error("a gradient swatch paints a whole fill or stroke, not one colour");
        }
        if (!hasNode(ref)) {
            throw std::runtime_error("the node is not in the document");
        }
        jitnodes::Node& target = node(ref);
        swatchlinks::Channels channels;
        if (!swatchlinks::channels(target, group, channels)) {
            throw std::runtime_error(target.name() + " has no colour row '" + group + "'");
        }
        const std::string row = target.name() + "'s " + group;
        if (swatchlinks::animated(target, group)) {
            if (!clearAnimation) {
                throw std::runtime_error(row + " has keys or an expression: tying it to a swatch clears them (clear_animation)");
            }
            for (const std::string* name : {&channels.r, &channels.g, &channels.b, &channels.a}) {
                if (name->empty()) {
                    continue;
                }
                for (std::uint32_t layer : target.animLayersOf(*name)) {
                    const jitnodes::AnimLayer* found = network().findAnimLayer(layer);
                    if (found != nullptr && found->locked) {
                        throw std::runtime_error(row + " is animated on the locked animation layer " + found->name);
                    }
                }
            }
        }
        const bool cleared = swatchlinks::animated(target, group);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::pair<const std::string*, float> values[] = {
            {&channels.r, swatch->r}, {&channels.g, swatch->g}, {&channels.b, swatch->b}, {&channels.a, swatch->a}};
        for (const auto& [name, value] : values) {
            if (!name->empty()) {
                target.clearAnimation(*name);
                target.setFloat(*name, value);
            }
        }
        swatchlinks::untie(target, group);
        target.addTag(swatchlinks::tag(link, group));
        networkOf(ref.scope).markDirty(ref.id);
        commitGraphEdit(before, cleared ? "Clear Animation and Tie Swatch" : "Tie Swatch");
    }

    void SketchDocument::tieStopSwatch(const NodeRef& ref, std::size_t stop, std::uint32_t link) {
        requireUnlocked();
        const auto* look = hasNode(ref) ? dynamic_cast<const AppearanceNode*>(&node(ref)) : nullptr;
        Gradient::Stops stops = look != nullptr ? look->stopsAt(network().time()) : Gradient::Stops();
        if (stop >= stops.size()) {
            throw std::runtime_error("the node has no such gradient stop");
        }
        for (const Palette& palette : palettes_) {
            for (const Swatch& swatch : palette.swatches) {
                if (link != 0 && swatch.link == link) {
                    if (swatch.gradient) {
                        throw std::runtime_error("a gradient swatch paints a whole fill or stroke, not one stop");
                    }
                    const jitnodes::GraphSnapshot before = snapshotGraph();
                    stops[stop].r = swatch.r;
                    stops[stop].g = swatch.g;
                    stops[stop].b = swatch.b;
                    stops[stop].a = swatch.a;
                    stops[stop].link = link;
                    setGradientStopsLive(ref, stops);
                    commitGraphEdit(before, "Tie Swatch");
                    return;
                }
            }
        }
        throw std::runtime_error("no linked swatch has the link " + std::to_string(link));
    }

    std::size_t SketchDocument::duplicatePalette(std::size_t index) {
        Palette copy = paletteAt(index);
        for (Swatch& swatch : copy.swatches) {
            swatch.link = 0;   // a copy is plain: only the original is tied to colour rows
        }
        std::size_t result = 0;
        editPalettes("Duplicate Palette", [&]() {
            copy.name = uniqueName(palettes_, copy.name + " copy");
            palettes_.insert(palettes_.begin() + std::ptrdiff_t(index) + 1, copy);
            result = index + 1;
        });
        return result;
    }

    void SketchDocument::renamePalette(std::size_t index, const std::string& name) {
        Palette& palette = paletteAt(index);
        if (name.empty()) {
            throw std::runtime_error("a palette needs a name");
        }
        if (name == palette.name) {
            return;
        }
        for (std::size_t i = 0; i < palettes_.size(); ++i) {
            if (i != index && palettes_[i].name == name) {
                throw std::runtime_error("there is already a palette called \"" + name + "\"");
            }
        }
        editPalettes("Rename Palette", [&]() { palette.name = name; });
    }

    void SketchDocument::deletePalette(std::size_t index) {
        paletteAt(index);
        if (palettes_.size() < 2) {
            throw std::runtime_error("a document keeps at least one palette");
        }
        std::vector<std::uint32_t> links;
        for (const Swatch& swatch : palettes_[index].swatches) {
            if (swatch.link != 0) {
                links.push_back(swatch.link);
            }
        }
        editPalettes("Delete Palette", [&]() {
            for (const std::uint32_t link : links) {
                applyLink(link, nullptr);
            }
            palettes_.erase(palettes_.begin() + std::ptrdiff_t(index));
            if (activePalette_ > index || activePalette_ >= palettes_.size()) {
                activePalette_ = activePalette_ > 0 ? activePalette_ - 1 : 0;
            }
        }, !links.empty());
    }

    std::size_t SketchDocument::addSwatch(std::size_t palette, const Swatch& swatch) {
        Palette& list = paletteAt(palette);
        std::size_t index = 0;
        editPalettes("Add Swatch", [&]() {
            list.swatches.push_back(swatch);
            list.swatches.back().link = 0;
            index = list.swatches.size() - 1;
        });
        return index;
    }

    void SketchDocument::replaceSwatch(std::size_t palette, std::size_t index, const Swatch& swatch) {
        Swatch& target = swatchAt(palette, index);
        const std::uint32_t link = target.link;
        if (link != 0 && target.gradient.has_value() != swatch.gradient.has_value()) {
            throw std::runtime_error(target.gradient ? "a linked gradient swatch stays a gradient: unlink it first" : "a linked colour swatch stays a colour: unlink it first");
        }
        editPalettes("Replace Swatch", [&]() {
            const std::string name = swatch.name.empty() ? target.name : swatch.name;
            target = swatch;
            target.name = name;
            target.link = link;
            if (link != 0) {
                applyLink(link, &target);
            }
        }, link != 0);
    }

    void SketchDocument::setSwatchLinked(std::size_t palette, std::size_t index, bool linked) {
        Swatch& target = swatchAt(palette, index);
        const std::uint32_t old = target.link;
        if (linked == (old != 0)) {
            return;
        }
        std::uint32_t next = 1;
        for (const Palette& list : palettes_) {
            for (const Swatch& swatch : list.swatches) {
                next = (std::max)(next, swatch.link + 1);
            }
        }
        editPalettes(linked ? "Link Swatch" : "Unlink Swatch", [&]() {
            if (linked) {
                target.link = next;
            } else {
                applyLink(old, nullptr);
                target.link = 0;
            }
        }, !linked);
    }

    void SketchDocument::renameSwatch(std::size_t palette, std::size_t index, const std::string& name) {
        Swatch& target = swatchAt(palette, index);
        editPalettes("Rename Swatch", [&]() { target.name = name; });
    }

    void SketchDocument::deleteSwatch(std::size_t palette, std::size_t index) {
        const std::uint32_t link = swatchAt(palette, index).link;
        editPalettes("Delete Swatch", [&]() {
            if (link != 0) {
                applyLink(link, nullptr);
            }
            std::vector<Swatch>& list = palettes_[palette].swatches;
            list.erase(list.begin() + std::ptrdiff_t(index));
        }, link != 0);
    }

    void SketchDocument::moveSwatch(std::size_t palette, std::size_t from, std::size_t to) {
        swatchAt(palette, from);
        editPalettes("Move Swatch", [&]() {
            std::vector<Swatch>& list = palettes_[palette].swatches;
            const Swatch moved = list[from];
            list.erase(list.begin() + std::ptrdiff_t(from));
            list.insert(list.begin() + std::ptrdiff_t((std::min)(to, list.size())), moved);
        });
    }

    void SketchDocument::noteRecentColor(const Swatch& color) {
        Swatch plain = color;
        plain.name.clear();
        plain.link = 0;
        recent_.erase(std::remove_if(recent_.begin(), recent_.end(), [&](const Swatch& s) { return s.sameColor(plain); }), recent_.end());
        recent_.insert(recent_.begin(), plain);
        if (recent_.size() > kRecentLimit) {
            recent_.resize(kRecentLimit);
        }
        palettesChanged();
    }

    void SketchDocument::install(const std::string& name, float width, float height, float ppi, ColorSpace colorMode, const newui::Color& pageColor,
                                 const DocumentUnits& units) {
        ++replaceCount_;
        unseen_ = Unseen();
        clearGraph();
        activeArtboard_ = artboards::add(network(), BLRect(0.0, 0.0, double(width), double(height)), pageColor);
        activeCamera_ = jitnodes::invalidNodeId;
        onGraphChanged(*this);
        network().setTime(0.0);   // clearing the graph keeps its time and frame rate
        network().setFps(kDefaultFrameRate);
        frameRange_ = FrameRange();
        workRange_.reset();
        objectProblems_.clear();
        undoStack_.clear();
        reset();
        name_ = name;
        ppi_ = (std::max)(ppi, 1.0f);
        units_ = units;
        colorMode_ = colorMode == ColorSpace::CMYK ? ColorSpace::CMYK : ColorSpace::RGB;
        palettes_ = {makeDefaultPalette()};
        activePalette_ = 0;
        recent_.clear();
        guides_.clear();
        guidesLocked_ = false;
        guidesVisible_ = false;
        trace_ = TraceLayer();
        rulerOrigin_ = RulerOrigin();
        viewState_ = ViewState();
        snapshot_.clear();
        metadata_ = DocumentMetadata();
        pictureStorage_ = PictureStorage::Package;
        savedFormatVersion_ = 0;
        savedAppVersion_.clear();
        updateAllViews();
    }

    void SketchDocument::newBlank(const std::string& name, float width, float height, float ppi, ColorSpace colorMode, const newui::Color& pageColor,
                                  const DocumentUnits& units, const std::string& author) {
        requireUnlocked();
        install(name, width, height, ppi, colorMode, pageColor, units);
        if (author.find_first_not_of(" \t\r\n") != std::string::npos) {
            metadata_.authors = {author};
        }
    }

    void SketchDocument::adoptImport(SketchDocument& scratch, const std::string& name) {
        requireUnlocked();
        scratch.requireUnlocked();
        if (&scratch == this) {
            throw std::runtime_error("a document cannot adopt itself");
        }
        const jitnodes::NodeId artboard = scratch.activeArtboard().id, camera = scratch.activeCamera().id;
        install(name, scratch.pageWidth(), scratch.pageHeight(), scratch.ppi_, scratch.colorMode_, scratch.pageColor(), scratch.units_);
        palettes_ = scratch.palettes_;
        activePalette_ = scratch.activePalette_;
        metadata_ = scratch.metadata_;
        network().setFps(scratch.network().fps());
        takeGraph(scratch);
        network().setTime(0.0);
        activeArtboard_ = artboard;
        activeCamera_ = camera;
        scratch.newBlank(std::string(), scratch.pageWidth(), scratch.pageHeight());
        std::vector<jitnodes::NodeId> path;
        findObjectProblems(network(), path);
        leaveTextsUntilSeen();
        graphReplaced();
        markModified();
    }

    // ---- The .curvy file ----

    void SketchDocument::writePictures(json5::builder& b, const std::string& path) const {
        const std::map<std::string, PictureHandle> held = embeddedPictures();
        std::set<std::string> links;
        forEachImageNode([&](const NodeRef& image) {
            const std::string& file = node(image).getString("file");
            if (!file.empty()) {
                links.insert(file);
            }
        });
        if (held.empty() && links.empty() && pictureStorage_ == PictureStorage::Package) {
            return;
        }
        const std::filesystem::path home = std::filesystem::u8path(path).parent_path();
        b.push_object();
        if (pictureStorage_ == PictureStorage::Folder) {
            b["folder"] = b.new_string(std::filesystem::u8path(pictureFolderOf(path)).filename().u8string());
        }
        if (!held.empty()) {
            b.push_array();
            for (const auto& [key, picture] : held) {
                b.push_object();
                b["id"] = b.new_string(key);
                if (picture != nullptr) {
                    b["type"] = b.new_string(picture->extension());
                    b["name"] = b.new_string(picture->name());
                    b["width"] = json5::value(double(picture->width()));
                    b["height"] = json5::value(double(picture->height()));
                }
                b += b.pop();
            }
            b["list"] = b.pop();
        }
        if (!links.empty()) {
            b.push_array();
            for (const std::string& file : links) {
                std::error_code problem;
                const std::filesystem::path relative = std::filesystem::relative(std::filesystem::u8path(file), home, problem);
                b.push_object();
                b["file"] = b.new_string(file);
                if (!problem && !relative.empty()) {
                    b["relative"] = b.new_string(relative.generic_u8string());
                }
                b += b.pop();
            }
            b["links"] = b.pop();
        }
        b["pictures"] = b.pop();
    }

    bool SketchDocument::writeToFile(const std::string& path) {
        LockGuard lock(*this);
        lastError_.clear();
        const std::string created = metadata_.created, modified = metadata_.modified;
        const auto unstamp = [&]() {
            metadata_.created = created;
            metadata_.modified = modified;
        };
        try {
            step(taskProgress_, 0.02f);
            if (stampingSave_) {
                const std::string now = utcNow();
                if (metadata_.created.empty()) {
                    metadata_.created = now;
                }
                metadata_.modified = now;
            }
            const std::string text = fileText(path);
            step(taskProgress_, 0.6f);

            // A copy that is not the document's own file (an autosave) is always whole in itself.
            const bool folder = pictureStorage_ == PictureStorage::Folder && stampingSave_;
            std::map<std::string, PictureHandle> held = folder ? std::map<std::string, PictureHandle>() : embeddedPictures();
            for (auto it = held.begin(); it != held.end();) {
                it = it->second == nullptr ? held.erase(it) : std::next(it);
            }
            if (folder) {
                writePictureFolder(path);
            }
            const bool updated = !held.empty() && updatePackage(path, text, held, taskProgress_);
            const bool written = updated || writeAtomically(path, [&](std::ostream& out) {
                if (held.empty()) {
                    out << text;
                    return;
                }
                ZipWriter package(out);
                package.add(kPackageDrawing, text, true);
                std::size_t done = 0;
                for (const auto& [key, picture] : held) {
                    package.add(packageName(*picture), picture->bytes(), picture->extension() == "bmp");
                    step(taskProgress_, 0.6f + 0.35f * float(++done) / float(held.size()));
                }
                package.finish();
            });
            if (!written) {
                lastError_ = "the file could not be written";
                unstamp();
                return false;
            }
            if (stampingSave_) {
                savedFormatVersion_ = kFileVersion;
                savedAppVersion_ = CURVY_VERSION;
            }
            step(taskProgress_, 1.0f);
            return true;
        } catch (const TaskCancelled&) {
            unstamp();
            return false;   // nothing was written: the old file stays as it was
        } catch (const std::exception& problem) {
            unstamp();
            lastError_ = problem.what();
            return false;
        }
    }

    std::string SketchDocument::fileText(const std::string& path, const FileStamp* stamp) {
        {
            json5::document out;
            json5::builder b(out);
            b.push_object();
            b["format"] = b.new_string("curvy");
            b["version"] = json5::value(double(kFileVersion));

            b.push_object();
            b["app"] = b.new_string("curvy");
            b["appVersion"] = b.new_string(stamp != nullptr ? stamp->appVersion : std::string(CURVY_VERSION));
            b["saved"] = b.new_string(stamp != nullptr ? stamp->saved : utcNow());
            writeMetadata(b, metadata_);
            if (!snapshot_.empty()) {
                b["snapshot"] = b.new_string(encodeBase64(snapshot_));
            }
            b["meta"] = b.pop();

            b.push_object();
            b["name"] = b.new_string(name_);
            b.push_object();
            b["ppi"] = real(ppi_);
            b["colorMode"] = b.new_string(colorMode_ == ColorSpace::CMYK ? "cmyk" : "rgb");
            b["page"] = b.pop();

            b.push_object();
            b["length"] = b.new_string(units::name(units_.length));
            b["angle"] = b.new_string(units::name(units_.angle));
            b["units"] = b.pop();

            b.push_object();
            b["active"] = json5::value(double(activePalette_));
            b.push_array();
            for (const Palette& palette : palettes_) {
                b.push_object();
                b["name"] = b.new_string(palette.name);
                b.push_array();
                for (const Swatch& swatch : palette.swatches) {
                    b.push_object();
                    b.push_array();
                    b += real(swatch.r);
                    b += real(swatch.g);
                    b += real(swatch.b);
                    b += real(swatch.a);
                    b["color"] = b.pop();
                    if (!swatch.name.empty()) {
                        b["name"] = b.new_string(swatch.name);
                    }
                    if (swatch.link != 0) {
                        b["link"] = json5::value(double(swatch.link));
                    }
                    if (swatch.gradient) {
                        b["gradient"] = b.new_string(swatch.gradient->text());
                    }
                    b += b.pop();
                }
                b["swatches"] = b.pop();
                b += b.pop();
            }
            b["list"] = b.pop();
            b["palettes"] = b.pop();

            if (!guides_.empty() || guidesLocked_ || guidesVisible_) {
                b.push_object();
                b.push_array();
                for (const Guide& guide : guides_) {
                    b.push_array();
                    b += b.new_string(guide.vertical ? "v" : "h");
                    b += json5::value(guide.position);
                    b += b.pop();
                }
                b["list"] = b.pop();
                b["locked"] = json5::value(guidesLocked_ ? 1.0 : 0.0);
                b["visible"] = json5::value(guidesVisible_ ? 1.0 : 0.0);
                b["guides"] = b.pop();
            }
            if (!trace_.empty() || !trace_.images().empty() || !trace_.perspective().empty() || trace_.perspective().step() != PerspectiveRig::kDefaultStep ||
                trace_.perspective().guideStyle() != PerspectiveRig::kDefaultGuideStyle ||
                trace_.locked() || !trace_.visible() || !trace_.guidesVisible() || trace_.opacity() != TraceLayer::kDefaultOpacity) {
                b.push_object();
                if (!trace_.images().empty()) {
                    // A picture is a link: the path is saved relative to the document when both are on one drive, so the pair can be moved together.
                    const std::filesystem::path home = std::filesystem::u8path(path).parent_path();
                    b.push_array();
                    for (const TraceImage& image : trace_.images()) {
                        std::string stored = image.path;
                        std::error_code problem;
                        const std::filesystem::path relative = std::filesystem::relative(std::filesystem::u8path(image.path), home, problem);
                        if (!problem && !relative.empty()) {
                            stored = relative.generic_u8string();
                        }
                        b.push_array();
                        b += b.new_string(stored);
                        b += json5::value(image.x);
                        b += json5::value(image.y);
                        b += json5::value(image.width);
                        b += json5::value(image.height);
                        b += json5::value(image.opacity);
                        b += json5::value(image.visible ? 1.0 : 0.0);
                        b += b.pop();
                    }
                    b["images"] = b.pop();
                }
                if (trace_.perspective().step() != PerspectiveRig::kDefaultStep) {
                    b["perspectiveStep"] = json5::value(trace_.perspective().step());
                }
                if (trace_.perspective().guideStyle() != PerspectiveRig::kDefaultGuideStyle) {
                    b["perspectiveStyle"] = json5::value(double(int(trace_.perspective().guideStyle())));
                }
                if (!trace_.perspective().empty()) {
                    b.push_array();
                    for (const BLPoint& point : trace_.perspective().points()) {
                        b.push_array();
                        b += json5::value(point.x);
                        b += json5::value(point.y);
                        b += b.pop();
                    }
                    b["perspective"] = b.pop();
                }
                b.push_array();
                for (const TraceItem& item : trace_.items()) {
                    b.push_array();
                    b += b.new_string(TraceItem::kindName(item.kind));
                    if (item.hasPoints()) {
                        b += json5::value(item.closed ? 1.0 : 0.0);
                        for (const BLPoint& point : item.points) {
                            b += json5::value(point.x);
                            b += json5::value(point.y);
                        }
                        b += b.pop();
                        continue;
                    }
                    b += json5::value(item.x);
                    b += json5::value(item.y);
                    b += json5::value(item.width);
                    b += json5::value(item.height);
                    b += b.pop();
                }
                b["items"] = b.pop();
                b["locked"] = json5::value(trace_.locked() ? 1.0 : 0.0);
                b["visible"] = json5::value(trace_.visible() ? 1.0 : 0.0);
                b["guidesVisible"] = json5::value(trace_.guidesVisible() ? 1.0 : 0.0);
                b["opacity"] = json5::value(trace_.opacity());
                b["trace"] = b.pop();
            }
            if (rulerOrigin_ != RulerOrigin()) {
                b.push_array();
                b += json5::value(rulerOrigin_.x);
                b += json5::value(rulerOrigin_.y);
                b["rulerOrigin"] = b.pop();
            }
            if (frameRange_ != FrameRange() || workRange_) {
                b.push_object();
                b["first"] = json5::value(double(frameRange_.first));
                b["last"] = json5::value(double(frameRange_.last));
                if (workRange_) {
                    b.push_array();
                    b += json5::value(double(workRange_->first));
                    b += json5::value(double(workRange_->last));
                    b["work"] = b.pop();
                }
                b["timeline"] = b.pop();
            }
            b["document"] = b.pop();
            const std::vector<NodeRef> boards = artboards();
            const jitnodes::NodeId chosen = !boards.empty() && activeArtboard() != boards.front() ? activeArtboard().id : jitnodes::invalidNodeId;
            const std::vector<NodeRef> all = cameras();
            const jitnodes::NodeId camera = !all.empty() && activeCamera() != all.front() ? activeCamera().id : jitnodes::invalidNodeId;
            if (viewState_.canvas || viewState_.graph || viewState_.activeLayer.valid() || !viewState_.points.empty() || chosen != jitnodes::invalidNodeId ||
                camera != jitnodes::invalidNodeId) {
                writeViewSection(b, viewState_, chosen, camera);
            }
            step(taskProgress_, 0.05f);

            writePictures(b, path);

            b["graph"] = jitnodes::saveNetworkValue(b, network(), true);
            b.pop();
            step(taskProgress_, 0.5f);

            return jitnodes::tidyJson5(out);
        }
    }

    bool SketchDocument::readFromFile(const std::string& path) {
        LockGuard lock(*this);
        lastError_.clear();
        try {
            step(taskProgress_, 0.02f);
            std::string text;
            std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
            if (!file) {
                fail("the file could not be opened");
            }
            std::optional<ZipReader> package;
            {
                char head[4] = {};
                file.read(head, sizeof(head));
                const bool packed = ZipReader::recognises(std::string_view(head, std::size_t(file.gcount())));
                file.clear();
                file.seekg(0);
                if (packed) {
                    package.emplace(file);
                    std::optional<std::string> drawing = package->read(kPackageDrawing);
                    if (!drawing) {
                        fail("not a curvy file (a package without a drawing)");
                    }
                    text = std::move(*drawing);
                } else {
                    std::ostringstream buffer;
                    buffer << file.rdbuf();
                    text = buffer.str();
                }
            }
            step(taskProgress_, 0.2f);

            json5::document parsed;
            if (const json5::error problem = json5::from_string(text, parsed)) {
                fail(std::string("parse error at line ") + std::to_string(problem.line) + ", column " + std::to_string(problem.column) + ": " +
                     json5::error::type_string[problem.type]);
            }
            const json5::value root = parsed;
            step(taskProgress_, 0.4f);
            if (!root.is_object() || stringOr(root, "format", "", "file") != "curvy") {
                fail("not a curvy file (format is not \"curvy\")");
            }
            const int version = int(number(need(root, "version", "file"), "version"));
            if (version < kFileVersion) {
                fail("the file is of version " + std::to_string(version) + ", made by an older curvy; this build opens only version " +
                     std::to_string(kFileVersion) + " files and does not convert older ones");
            }
            if (version > kFileVersion) {
                fail("the file is of version " + std::to_string(version) + ", made by a newer curvy; this build opens version " +
                     std::to_string(kFileVersion) + " files");
            }

            std::string snapshot;   // optional and lenient: a damaged one is dropped, never refuses the file
            json5::value meta;
            DocumentMetadata metadata;
            std::string appVersion;
            if (find(root, "meta", meta)) {
                json5::value text;
                if (find(meta, "snapshot", text) && text.is_string()) {
                    snapshot = decodeBase64(text.get_c_str()).value_or(std::string());
                }
                if (find(meta, "appVersion", text) && text.is_string()) {
                    appVersion = text.get_c_str();
                }
                metadata = readMetadata(meta);
            }
            const json5::value info = need(root, "document", "file");
            const std::string name = stringOr(info, "name", "Untitled", "document");
            const json5::value page = need(info, "page", "document");
            const float ppi = float(numberOr(page, "ppi", 72.0, "page"));
            if (!(ppi > 0.0f)) {
                fail("page: ppi must be positive");
            }
            const std::string mode = stringOr(page, "colorMode", "rgb", "page");
            if (mode != "rgb" && mode != "cmyk") {
                fail("page: colorMode must be \"rgb\" or \"cmyk\"");
            }
            json5::value part;
            // The units are optional and lenient: a missing key or an unknown name leaves the default (pixels, degrees).
            DocumentUnits units;
            json5::value unitsPart;
            if (find(info, "units", unitsPart)) {
                if (const std::optional<LengthUnit> length = units::lengthFromName(stringOr(unitsPart, "length", "", "units"))) {
                    units.length = *length;
                }
                if (const std::optional<AngleUnit> angle = units::angleFromName(stringOr(unitsPart, "angle", "", "units"))) {
                    units.angle = *angle;
                }
            }
            // The guides are optional and lenient like the view: an entry that is not ["v"|"h", number] is dropped.
            std::vector<Guide> guides;
            bool guidesLocked = false, guidesVisible = false;
            json5::value guidesPart;
            if (find(info, "guides", guidesPart) && guidesPart.is_object()) {
                json5::value listPart;
                if (find(guidesPart, "list", listPart)) {
                    const json5::array_view list(listPart);
                    for (std::size_t g = 0; list.is_valid() && g < list.size(); ++g) {
                        const json5::array_view entry(list[g]);
                        if (!entry.is_valid() || entry.size() != 2 || !entry[0].is_string() || !entry[1].is_number() || !std::isfinite(entry[1].get<double>())) {
                            continue;
                        }
                        const std::string axis = entry[0].get_c_str();
                        if (axis == "v" || axis == "h") {
                            guides.push_back(Guide{axis == "v", entry[1].get<double>()});
                        }
                    }
                }
                json5::value flag;
                if (find(guidesPart, "locked", flag) && flag.is_number()) {
                    guidesLocked = flag.get<double>() != 0.0;
                }
                if (find(guidesPart, "visible", flag) && flag.is_number()) {
                    guidesVisible = flag.get<double>() != 0.0;
                }
            }
            // The trace layer is optional and lenient like the guides: an entry that is not a known kind with a valid shape is dropped.
            TraceLayer trace;
            json5::value tracePart;
            if (find(info, "trace", tracePart) && tracePart.is_object()) {
                json5::value itemsPart;
                if (find(tracePart, "items", itemsPart)) {
                    const json5::array_view list(itemsPart);
                    for (std::size_t t = 0; list.is_valid() && t < list.size(); ++t) {
                        const json5::array_view entry(list[t]);
                        if (!entry.is_valid() || entry.size() < 5 || !entry[0].is_string()) {
                            continue;
                        }
                        bool known = false;
                        TraceItem item;
                        item.kind = TraceItem::kindFromName(entry[0].get_c_str(), &known);
                        if (known && item.hasPoints()) {
                            bool numbers = entry.size() % 2 == 0 && entry[1].is_number();
                            for (std::size_t n = 2; numbers && n < entry.size(); ++n) {
                                numbers = entry[n].is_number();
                            }
                            if (!numbers) {
                                continue;
                            }
                            item.closed = entry[1].get<double>() != 0.0;
                            for (std::size_t n = 2; n + 1 < entry.size(); n += 2) {
                                item.points.push_back(BLPoint(entry[n].get<double>(), entry[n + 1].get<double>()));
                            }
                            item.updateBox();
                            if (item.valid()) {
                                trace.add(item);
                            }
                            continue;
                        }
                        if (entry.size() != 5) {
                            continue;
                        }
                        if (!known || !entry[1].is_number() || !entry[2].is_number() || !entry[3].is_number() || !entry[4].is_number()) {
                            continue;
                        }
                        item.x = entry[1].get<double>();
                        item.y = entry[2].get<double>();
                        item.width = entry[3].get<double>();
                        item.height = entry[4].get<double>();
                        if (item.valid()) {
                            trace.add(item);
                        }
                    }
                }
                json5::value imagesPart;
                if (find(tracePart, "images", imagesPart)) {
                    const std::filesystem::path home = std::filesystem::u8path(path).parent_path();
                    const json5::array_view list(imagesPart);
                    for (std::size_t t = 0; list.is_valid() && t < list.size(); ++t) {
                        const json5::array_view entry(list[t]);
                        if (!entry.is_valid() || entry.size() != 7 || !entry[0].is_string()) {
                            continue;
                        }
                        bool numbers = true;
                        for (std::size_t n = 1; n < entry.size(); ++n) {
                            numbers = numbers && entry[n].is_number();
                        }
                        if (!numbers) {
                            continue;
                        }
                        TraceImage image;
                        std::filesystem::path linked = std::filesystem::u8path(entry[0].get_c_str());
                        if (linked.is_relative()) {
                            linked = (home / linked).lexically_normal();
                        }
                        image.path = linked.u8string();
                        image.x = entry[1].get<double>();
                        image.y = entry[2].get<double>();
                        image.width = entry[3].get<double>();
                        image.height = entry[4].get<double>();
                        image.opacity = entry[5].get<double>();
                        image.visible = entry[6].get<double>() != 0.0;
                        if (!image.valid()) {
                            continue;
                        }
                        image.reload();   // a file that is gone stays as a placeholder box, so the link and the place are not lost
                        trace.addImage(image);
                    }
                }
                json5::value perspectivePart;
                if (find(tracePart, "perspective", perspectivePart)) {
                    const json5::array_view list(perspectivePart);
                    for (std::size_t t = 0; list.is_valid() && t < list.size(); ++t) {
                        const json5::array_view entry(list[t]);
                        if (entry.is_valid() && entry.size() == 2 && entry[0].is_number() && entry[1].is_number()) {
                            trace.perspective().add(BLPoint(entry[0].get<double>(), entry[1].get<double>()));
                        }
                    }
                }
                json5::value flag;
                if (find(tracePart, "perspectiveStep", flag) && flag.is_number()) {
                    trace.perspective().setStep(flag.get<double>());
                }
                if (find(tracePart, "perspectiveStyle", flag) && flag.is_number()) {
                    const double style = flag.get<double>();
                    if (style >= 0.0 && style < double(PerspectiveRig::kGuideStyleCount)) {
                        trace.perspective().setGuideStyle(PerspectiveRig::GuideStyle(int(style)));
                    }
                }
                if (find(tracePart, "locked", flag) && flag.is_number()) {
                    trace.setLocked(flag.get<double>() != 0.0);
                }
                if (find(tracePart, "visible", flag) && flag.is_number()) {
                    trace.setVisible(flag.get<double>() != 0.0);
                }
                if (find(tracePart, "guidesVisible", flag) && flag.is_number()) {
                    trace.setGuidesVisible(flag.get<double>() != 0.0);
                }
                if (find(tracePart, "opacity", flag) && flag.is_number() && std::isfinite(flag.get<double>())) {
                    trace.setOpacity(flag.get<double>());
                }
            }
            RulerOrigin rulerOrigin;
            json5::value originPart;
            if (find(info, "rulerOrigin", originPart)) {
                const json5::array_view pair(originPart);
                if (pair.is_valid() && pair.size() == 2 && pair[0].is_number() && pair[1].is_number() && std::isfinite(pair[0].get<double>()) &&
                    std::isfinite(pair[1].get<double>())) {
                    rulerOrigin = RulerOrigin{pair[0].get<double>(), pair[1].get<double>()};
                }
            }
            // The frame ranges are optional and lenient: numbers that do not make a range are ignored.
            FrameRange frameRange;
            std::optional<FrameRange> workRange;
            json5::value timelinePart;
            if (find(info, "timeline", timelinePart) && timelinePart.is_object()) {
                const auto frameOf = [](const json5::value& value) -> std::optional<int> {
                    if (!value.is_number()) {
                        return std::nullopt;
                    }
                    const double frame = value.get<double>();
                    if (!(frame >= 0.0 && frame <= double(FrameRange::kMostFrames))) {
                        return std::nullopt;
                    }
                    return int(frame);
                };
                json5::value firstPart, lastPart, workPart;
                if (find(timelinePart, "first", firstPart) && find(timelinePart, "last", lastPart)) {
                    const std::optional<int> first = frameOf(firstPart), last = frameOf(lastPart);
                    if (first && last && *first < *last) {
                        frameRange = FrameRange{*first, *last};
                    }
                }
                if (find(timelinePart, "work", workPart)) {
                    const json5::array_view pair(workPart);
                    if (pair.is_valid() && pair.size() == 2) {
                        const std::optional<int> first = frameOf(pair[0]), last = frameOf(pair[1]);
                        if (first && last && *first <= *last) {
                            workRange = FrameRange{*first, *last};
                        }
                    }
                }
            }
            // The palettes are optional (files from before swatches have none and get the default palette).
            std::vector<Palette> palettes = {makeDefaultPalette()};
            std::size_t active = 0;
            json5::value palettePart;
            if (find(info, "palettes", palettePart)) {
                const json5::value listPart = need(palettePart, "list", "palettes");
                const json5::array_view list(listPart);
                if (!list.is_valid() || list.size() == 0) {
                    fail("palettes.list must be a list with at least one palette");
                }
                palettes.clear();
                for (std::size_t p = 0; p < list.size(); ++p) {
                    const std::string where = "palettes.list[" + std::to_string(p) + "]";
                    Palette palette;
                    palette.name = stringOr(list[p], "name", "", where);
                    if (palette.name.empty()) {
                        fail(where + " needs a name");
                    }
                    if (std::any_of(palettes.begin(), palettes.end(), [&](const Palette& other) { return other.name == palette.name; })) {
                        fail(where + ": the palette name \"" + palette.name + "\" is used twice");
                    }
                    json5::value swatchesPart;
                    if (find(list[p], "swatches", swatchesPart)) {
                        const json5::array_view swatches(swatchesPart);
                        if (!swatches.is_valid()) {
                            fail(where + ".swatches must be a list");
                        }
                        for (std::size_t s = 0; s < swatches.size(); ++s) {
                            const std::string swatchWhere = where + ".swatches[" + std::to_string(s) + "]";
                            const newui::Color color = colorOf(need(swatches[s], "color", swatchWhere), swatchWhere + ".color");
                            const double link = numberOr(swatches[s], "link", 0.0, swatchWhere);
                            palette.swatches.push_back(Swatch{color.r, color.g, color.b, color.a, stringOr(swatches[s], "name", "", swatchWhere),
                                                              link >= 1.0 && link < 1e9 ? std::uint32_t(link) : 0u, std::nullopt});
                            const Gradient gradient = Gradient::fromText(stringOr(swatches[s], "gradient", "", swatchWhere));
                            if (gradient.kind != Gradient::Kind::Solid && !gradient.stops.empty()) {
                                palette.swatches.back().gradient = gradient;
                            }
                        }
                    }
                    palettes.push_back(std::move(palette));
                }
                active = std::size_t((std::max)(0.0, numberOr(palettePart, "active", 0.0, "palettes")));
                if (active >= palettes.size()) {
                    active = 0;
                }
            }
            step(taskProgress_, 0.5f);

            // The graph is checked on a scratch network first, so a bad one refuses the file before this document is touched.
            const json5::value graph = need(root, "graph", "file");
            try {
                jitnodes::Network scratch(1);
                jitnodes::loadNetworkValue(scratch, graph, false);
            } catch (const std::exception& problem) {
                fail(std::string("graph: ") + problem.what());
            }
            const FilePictures filePictures = readPictures(root, path, package ? &*package : nullptr);
            step(taskProgress_, 0.9f);   // the last point a cancel is honoured: from here the document changes

            const Artboard blank;
            install(name, float(blank.rect.w), float(blank.rect.h), ppi, mode == "cmyk" ? ColorSpace::CMYK : ColorSpace::RGB, blank.background, units);
            palettes_ = std::move(palettes);
            activePalette_ = active;
            guides_ = std::move(guides);
            trace_ = std::move(trace);
            rulerOrigin_ = rulerOrigin;
            frameRange_ = frameRange;
            workRange_ = workRange;
            guidesLocked_ = guidesLocked;
            guidesVisible_ = guidesVisible;
            viewState_ = readViewSection(root);
            snapshot_ = std::move(snapshot);
            metadata_ = std::move(metadata);
            savedFormatVersion_ = version;
            savedAppVersion_ = std::move(appVersion);
            jitnodes::loadNetworkValue(network(), graph, false);   // the scratch load above has checked this value
            pictureStorage_ = filePictures.folder ? PictureStorage::Folder : PictureStorage::Package;
            forEachImageNode([&](const NodeRef& image) {
                auto& each = static_cast<ImageNode&>(node(image));
                const auto moved = filePictures.moved.find(each.file());
                if (moved != filePictures.moved.end()) {
                    each.setString("file", moved->second);
                }
                each.resolve();
            });
            if (artboards::idsOf(network()).empty()) {
                artboards::add(network(), blank.rect, blank.background);
            }
            activeArtboard_ = readActive(root, "activeArtboard");
            activeCamera_ = readActive(root, "activeCamera");
            std::vector<jitnodes::NodeId> path;
            findObjectProblems(network(), path);
            leaveTextsUntilSeen();
            graphReplaced();
            if (taskProgress_ != nullptr) {
                taskProgress_->set(1.0f);
            }
            return true;
        } catch (const TaskCancelled&) {
            return false;
        } catch (const std::exception& problem) {
            lastError_ = problem.what();
            return false;
        }
    }

}
