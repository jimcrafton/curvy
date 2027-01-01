#include "curvy/io/svg/svgformat.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/gradient.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textpath.h"
#include "curvy/io/imageobject.h"
#include "curvy/io/pathgeometry.h"
#include "curvy/io/svg/svgimage.h"
#include "curvy/io/svg/svgsyntax.h"
#include "curvy/io/svg/svgtext.h"
#include "curvy/io/svg/svgxml.h"
#include "curvy/io/textobject.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>

namespace curvy {

    namespace {

        using jitnodes::Matrix2D;
        using jitnodes::Network;
        using jitnodes::NodeId;
        using svg::XmlNode;

        // What curvy does not draw yet, counted per kind and reported as one warning line each (in this order).
        class Tally {
        public:
            void add(const std::string& kind, std::size_t count = 1) {
                if (count > 0) {
                    counts_[kind] += count;
                }
            }

            std::vector<std::string> warnings() const {
                struct Line {
                    const char* kind;
                    const char* one;
                    const char* many;
                    const char* what;
                };
                static const Line lines[] = {
                    {"font", "text in a font that is not installed", "texts in fonts that are not installed", "shown in a substitute"},
                    {"textpath", "text on a path that is missing", "texts on paths that are missing", "skipped"},
                    {"turned", "text with letters turned one by one", "texts with letters turned one by one", "kept straight"},
                    {"vertical", "vertical text", "vertical texts", "written across"},
                    {"decoration", "underlined or struck text", "underlined or struck texts", "drawn without the line"},
                    {"flowed", "flowed text (<flowRoot>)", "flowed texts (<flowRoot>)", "skipped"},
                    {"image", "image on the web or of a kind curvy cannot read", "images on the web or of a kind curvy cannot read", "skipped"},
                    {"missing", "linked image whose file is missing", "linked images whose files are missing", "shown as a crossed box"},
                    {"gradient", "gradient whose focal circle is not inside it", "gradients whose focal circles are not inside them", "drawn nearly the same"},
                    {"pattern", "pattern", "patterns", "drawn as the fallback colour, or left out without one"},
                    {"dash", "dashed stroke", "dashed strokes", "drawn solid"},
                    {"capjoin", "stroke with round or square caps or joins", "strokes with round or square caps or joins",
                     "drawn with butt caps and miter joins"},
                    {"marker", "marker", "markers", "left out"},
                    {"clip", "clip path", "clip paths", "dropped"},
                    {"mask", "mask", "masks", "dropped"},
                    {"filter", "filter", "filters", "dropped"},
                    {"blend", "blend mode curvy does not have", "blend modes curvy does not have", "drawn as Normal"},
                    {"colour", "colour that could not be read", "colours that could not be read", "left out"},
                    {"transform", "transform with an error", "transforms with an error", "read up to the error"},
                    {"path", "path with an error in its data", "paths with an error in their data", "drawn up to the error"},
                    {"stretch", "viewBox stretched unevenly (preserveAspectRatio=\"none\")", "viewBoxes stretched unevenly",
                     "kept as the top layers' transform"},
                    {"flat", "element whose transform flattens it", "elements whose transform flattens them", "skipped"},
                    {"use", "<use> whose target is missing or refers back to itself", "<use> elements whose target is missing or refers back to itself",
                     "skipped"},
                    {"useout", "<use> of something in another file", "<use> elements of something in another file", "skipped"},
                    {"usescale", "<use> at another size than the first", "<use> elements at another size than the first",
                     "given a symbol of its own, so its strokes keep their width"},
                    {"css", "CSS selector curvy does not read", "CSS selectors curvy does not read", "skipped"},
                    {"unknown", "unknown element", "unknown elements", "skipped"},
                };
                std::vector<std::string> out;
                for (const Line& line : lines) {
                    const auto found = counts_.find(line.kind);
                    if (found != counts_.end()) {
                        out.push_back(std::to_string(found->second) + " " + (found->second == 1 ? line.one : line.many) + " " + line.what);
                    }
                }
                return out;
            }

        private:
            std::map<std::string, std::size_t> counts_;
        };

        // The presentation properties in effect for an element: its own (attributes, then style="", which wins) over the inherited ones.
        struct Style {
            std::map<std::string, std::string> props;

            const std::string* get(const std::string& key) const {
                const auto found = props.find(key);
                return found == props.end() ? nullptr : &found->second;
            }
            // Set and not "none".
            bool given(const std::string& key) const {
                const std::string* value = get(key);
                return value != nullptr && !value->empty() && *value != "none";
            }
        };

        std::map<std::string, std::string> declarations(const XmlNode& node) {
            std::map<std::string, std::string> out;
            const std::string* css = node.attr("style");
            if (css == nullptr) {
                return out;
            }
            std::size_t pos = 0;
            while (pos < css->size()) {
                std::size_t end = css->find(';', pos);
                if (end == std::string::npos) {
                    end = css->size();
                }
                const std::string declaration = css->substr(pos, end - pos);
                const std::size_t colon = declaration.find(':');
                if (colon != std::string::npos) {
                    std::string value = svg::trim(declaration.substr(colon + 1));
                    const std::size_t important = value.find("!important");
                    if (important != std::string::npos) {
                        value = svg::trim(value.substr(0, important));
                    }
                    out[svg::trim(declaration.substr(0, colon))] = value;
                }
                pos = end + 1;
            }
            return out;
        }

        // A plain number; "50%" is 0.5.
        double number(const std::string* text, double fallback) {
            if (text == nullptr) {
                return fallback;
            }
            const std::string t = svg::trim(*text);
            char* end = nullptr;
            double value = std::strtod(t.c_str(), &end);
            if (end == t.c_str() || !std::isfinite(value)) {
                return fallback;
            }
            if (*end == '%') {
                value /= 100.0;
            }
            return value;
        }

        const char* const notInherited[] = {"opacity", "display", "mix-blend-mode", "clip-path", "mask", "filter", "alignment-baseline",
                                            "baseline-shift", "text-decoration"};

        Style styleFor(const XmlNode& node, const Style& inherited) {
            static const char* const keys[] = {"fill", "fill-rule", "fill-opacity", "stroke", "stroke-width", "stroke-opacity", "stroke-linecap",
                                               "stroke-linejoin", "stroke-dasharray", "opacity", "display", "visibility", "mix-blend-mode",
                                               "color", "marker", "marker-start", "marker-mid", "marker-end", "clip-path", "mask", "filter",
                                               "font-family", "font-size", "font-weight", "font-style", "font-stretch", "font-kerning",
                                               "font-variation-settings", "letter-spacing", "word-spacing", "text-anchor", "text-decoration",
                                               "dominant-baseline", "alignment-baseline", "baseline-shift", "direction", "writing-mode", "image-rendering"};
            Style style = inherited;
            for (const char* key : notInherited) {
                style.props.erase(key);
            }
            if (const std::string* space = node.attr("xml:space")) {
                style.props["white-space"] = *space == "preserve" ? "pre-xml" : "normal";
            }
            std::map<std::string, std::string> own;
            for (const char* key : keys) {
                if (const std::string* value = node.attr(key)) {
                    own[key] = svg::trim(*value);
                }
            }
            for (const auto& [key, value] : declarations(node)) {
                if (key == "font") {
                    svg::expandFont(value, own);   // before its longhands, which come after it in the map
                } else {
                    own[key] = value;
                }
            }
            for (const auto& [key, value] : own) {
                style.props[key] = value;
            }
            // Relative to the parent's, so kept as numbers.
            if (own.count("font-size") != 0 && own["font-size"] != "inherit") {
                const std::string* parent = inherited.get("font-size");
                style.props["font-size"] = svg::formatNumber(svg::fontSizeFrom(own["font-size"], number(parent, 16.0)), 6);
            }
            if (own.count("font-weight") != 0 && own["font-weight"] != "inherit") {
                const std::string* parent = inherited.get("font-weight");
                style.props["font-weight"] = svg::formatNumber(svg::fontWeightFrom(own["font-weight"], number(parent, 400.0)), 0);
            }
            for (auto entry = style.props.begin(); entry != style.props.end();) {
                if (entry->second != "inherit") {
                    ++entry;
                    continue;
                }
                const std::string* from = inherited.get(entry->first);
                if (from != nullptr) {
                    entry->second = *from;
                    ++entry;
                } else {
                    entry = style.props.erase(entry);
                }
            }
            return style;
        }

        // A property of the element alone: style="" first, then the attribute.
        std::string ownProperty(const XmlNode& node, const char* name) {
            const std::map<std::string, std::string> declared = declarations(node);
            const auto found = declared.find(name);
            if (found != declared.end()) {
                return found->second;
            }
            const std::string* attribute = node.attr(name);
            return attribute != nullptr ? svg::trim(*attribute) : std::string();
        }

        double unitNumber(const std::string* text, double fallback) {
            return std::clamp(number(text, fallback), 0.0, 1.0);
        }

        // "url(#id)" -> "id"; empty for anything else.
        std::string urlId(const std::string& text) {
            if (text.compare(0, 4, "url(") != 0) {
                return std::string();
            }
            const std::size_t hash = text.find('#');
            const std::size_t close = text.find(')');
            if (hash == std::string::npos || close == std::string::npos || close < hash) {
                return std::string();
            }
            std::string id = text.substr(hash + 1, close - hash - 1);
            while (!id.empty() && (id.back() == '\'' || id.back() == '"')) {
                id.pop_back();
            }
            return id;
        }

        const std::string* hrefOf(const XmlNode& node) {
            const std::string* href = node.attr("href");
            return href != nullptr ? href : node.attr("xlink:href");
        }

        // Puts a box of this size at (0, 0) into a viewport of `width` by `height` as the element's preserveAspectRatio says.
        Matrix2D fittedInto(const XmlNode& node, double boxWidth, double boxHeight, double width, double height) {
            if (!(boxWidth > 0.0) || !(boxHeight > 0.0) || !(width > 0.0) || !(height > 0.0)) {
                return Matrix2D();
            }
            std::string align = "xMidYMid";
            bool slice = false;
            if (const std::string* preserve = node.attr("preserveAspectRatio")) {
                std::istringstream in(*preserve);
                std::string word;
                while (in >> word) {
                    if (word == "slice") {
                        slice = true;
                    } else if (word == "meet") {
                        slice = false;
                    } else if (word != "defer") {
                        align = word;
                    }
                }
            }
            double sx = width / boxWidth, sy = height / boxHeight;
            if (align != "none") {
                const double s = slice ? (std::max)(sx, sy) : (std::min)(sx, sy);
                sx = s;
                sy = s;
            }
            const double slackX = width - boxWidth * sx, slackY = height - boxHeight * sy;
            double fx = 0.0, fy = 0.0;
            if (align != "none") {
                fx = align.find("xMin") == 0 ? 0.0 : (align.find("xMax") == 0 ? 1.0 : 0.5);
                fy = align.find("YMin") != std::string::npos ? 0.0 : (align.find("YMax") != std::string::npos ? 1.0 : 0.5);
            }
            return Matrix2D{sx, 0.0, 0.0, sy, slackX * fx, slackY * fy};
        }

        // A viewport `width` x `height` showing its viewBox, placed by preserveAspectRatio (xMidYMid meet by default). Identity without a
        // usable viewBox.
        Matrix2D viewportMatrix(const XmlNode& node, double width, double height) {
            const std::string* box = node.attr("viewBox");
            if (box == nullptr) {
                return Matrix2D();
            }
            const std::vector<double> v = svg::numberList(*box);
            const bool usable = v.size() == 4 && v[2] > 0.0 && v[3] > 0.0 && width > 0.0 && height > 0.0;
            return usable ? Matrix2D::translation(-v[0], -v[1]).then(fittedInto(node, v[2], v[3], width, height)) : Matrix2D();
        }

        const XmlNode* findDeep(const XmlNode& node, const std::string& name) {
            for (const auto& child : node.children) {
                if (child->name == name) {
                    return child.get();
                }
                if (const XmlNode* found = findDeep(*child, name)) {
                    return found;
                }
            }
            return nullptr;
        }

        std::string textOf(const XmlNode* node) {
            return node != nullptr ? svg::trim(node->allText()) : std::string();
        }

        // <title>, <desc> and the Dublin Core of <metadata> (as Inkscape writes it: rdf:RDF / cc:Work / dc:*).
        DocumentMetadata metadataOf(const XmlNode& root) {
            DocumentMetadata meta;
            meta.title = textOf(root.child("title"));
            meta.description = textOf(root.child("desc"));
            const XmlNode* block = root.child("metadata");
            const XmlNode* work = block != nullptr ? findDeep(*block, "Work") : nullptr;
            if (work == nullptr) {
                return meta;
            }
            if (meta.title.empty()) {
                meta.title = textOf(work->child("title"));
            }
            if (meta.description.empty()) {
                meta.description = textOf(work->child("description"));
            }
            std::optional<GeoLocation> point;
            std::string place;
            for (const auto& child : work->children) {
                if (child->name == "creator" || child->name == "contributor") {
                    bool agents = false;
                    for (const auto& agent : child->children) {
                        if (agent->name == "Agent") {
                            agents = true;
                            const std::string name = textOf(agent->child("title"));
                            if (!name.empty()) {
                                meta.authors.push_back(name);
                            }
                        }
                    }
                    if (!agents && !textOf(child.get()).empty()) {
                        meta.authors.push_back(textOf(child.get()));
                    }
                } else if (child->name == "subject") {
                    bool items = false;
                    std::vector<const XmlNode*> open{child.get()};
                    while (!open.empty()) {
                        const XmlNode* at = open.back();
                        open.pop_back();
                        for (auto entry = at->children.rbegin(); entry != at->children.rend(); ++entry) {
                            open.push_back(entry->get());
                        }
                        if (at->name == "li" && !textOf(at).empty()) {
                            items = true;
                            meta.keywords.push_back(textOf(at));
                        }
                    }
                    if (!items) {
                        std::istringstream words(textOf(child.get()));
                        std::string word;
                        while (std::getline(words, word, ',')) {
                            if (!svg::trim(word).empty()) {
                                meta.keywords.push_back(svg::trim(word));
                            }
                        }
                    }
                } else if (child->name == "rights") {
                    meta.copyright = textOf(child.get());
                } else if (child->name == "license") {
                    const std::string* resource = child->attr("rdf:resource");
                    meta.licence = resource != nullptr ? svg::trim(*resource) : textOf(child.get());
                } else if (child->name == "Point") {
                    char* end = nullptr;
                    const std::string lat = textOf(child->child("lat"));
                    const std::string lon = textOf(child->child("long"));
                    const std::string alt = textOf(child->child("alt"));
                    GeoLocation location;
                    location.latitude = std::strtod(lat.c_str(), &end);
                    const bool latOk = !lat.empty() && end != nullptr && *end == '\0';
                    location.longitude = std::strtod(lon.c_str(), &end);
                    const bool lonOk = !lon.empty() && end != nullptr && *end == '\0';
                    if (!alt.empty()) {
                        location.altitude = std::strtod(alt.c_str(), nullptr);
                    }
                    if (latOk && lonOk && locationProblem(location).empty()) {
                        point = location;
                    }
                } else if (child->name == "coverage") {
                    place = textOf(child.get());
                } else if (child->name == "date") {
                    const std::string date = textOf(child.get());
                    if (const std::optional<std::string> normal = normalisedFieldValue(MetadataFieldType::Date, date)) {
                        meta.created = *normal;
                    } else if (!date.empty()) {
                        meta.custom.push_back(MetadataField{"date", MetadataFieldType::Text, date});
                    }
                }
            }
            if (point) {
                point->placeName = place;
                meta.location = point;
            }
            return meta;
        }

        // A gradient element and those it refers to, nearest first: what one does not say itself, the next one does.
        std::vector<const XmlNode*> gradientChain(const XmlNode& gradient, const std::map<std::string, const XmlNode*>& byId) {
            std::vector<const XmlNode*> chain = {&gradient};
            for (;;) {
                const std::string* href = hrefOf(*chain.back());
                const std::string link = href != nullptr ? svg::trim(*href) : std::string();
                const auto found = link.size() > 1 && link[0] == '#' ? byId.find(link.substr(1)) : byId.end();
                if (found == byId.end() || (found->second->name != "linearGradient" && found->second->name != "radialGradient") ||
                    std::find(chain.begin(), chain.end(), found->second) != chain.end()) {
                    return chain;
                }
                chain.push_back(found->second);
            }
        }

        Gradient::Stops stopsOf(const std::vector<const XmlNode*>& chain) {
            Gradient::Stops stops;
            for (const XmlNode* gradient : chain) {
                for (const auto& child : gradient->children) {
                    if (child->name != "stop") {
                        continue;
                    }
                    const std::string offsetText = ownProperty(*child, "offset");
                    GradientStop stop;
                    stop.offset = (std::max)(unitNumber(&offsetText, 0.0), stops.empty() ? 0.0 : stops.back().offset);
                    std::string colorText = ownProperty(*child, "stop-color");
                    if (colorText == "currentColor") {
                        colorText = ownProperty(*child, "color");
                        colorText = colorText.empty() ? ownProperty(*gradient, "color") : colorText;
                    }
                    const newui::Color color = svg::parseColor(colorText).value_or(newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
                    const std::string opacityText = ownProperty(*child, "stop-opacity");
                    stop.r = color.r;
                    stop.g = color.g;
                    stop.b = color.b;
                    stop.a = color.a * float(unitNumber(opacityText.empty() ? nullptr : &opacityText, 1.0));
                    stops.push_back(stop);
                }
                if (!stops.empty()) {
                    break;
                }
            }
            return stops;
        }

        bool layerGroup(const XmlNode& node) {
            const std::string* mode = node.attr("inkscape:groupmode");
            return node.name == "g" && mode != nullptr && *mode == "layer";
        }

        // The element's label: inkscape:label, else (a group) its <title>.
        std::string labelOf(const XmlNode& node) {
            if (const std::string* label = node.attr("inkscape:label")) {
                return svg::trim(*label);
            }
            if (node.name == "g") {
                return textOf(node.child("title"));
            }
            return std::string();
        }

        // The node name: the id made an identifier, else the label's, else `fallback` (blank: the document's own default).
        std::string nameOf(const XmlNode& node, const std::string& fallback) {
            if (const std::string* id = node.attr("id"); id != nullptr && !svg::trim(*id).empty()) {
                return identifierOf(svg::trim(*id));
            }
            const std::string label = labelOf(node);
            return label.empty() ? fallback : identifierOf(label);
        }

        double uniformScale(const Matrix2D& m) {
            return std::sqrt(std::fabs(m.determinant()));
        }

        // One SVG import: what it needs while reading, made per call.
        class SvgReader {
        public:
            SvgReader(SketchDocument& document, const std::string& folder, TaskProgress& progress) : document_(document), folder_(folder), progress_(progress) {}

            IoResult read(std::string_view data) {
                IoResult result;
                progress_.set(0.0f);
                std::unique_ptr<XmlNode> root = svg::parseXml(data);
                if (!root) {
                    result.problem = "not a well-formed SVG file (the XML could not be read)";
                    return result;
                }
                if (root->name != "svg") {
                    result.problem = "not an SVG file (its root element is <" + root->name + ">)";
                    return result;
                }
                tally_.add("css", svg::applyStyleRules(*root));
                collectIds(*root);
                elements_ = countElements(*root);
                const DocumentMetadata meta = metadataOf(*root);
                double width = 0.0, height = 0.0;
                setUpPage(*root, width, height);
                progress_.check();
                progress_.set(0.1f);

                const jitnodes::GraphSnapshot before = document_.snapshotGraph();
                try {
                    readTopLevel(*root);
                    followCurves();
                    wireAll();
                } catch (...) {
                    document_.restoreGraph(before);
                    throw;
                }
                document_.graphReplaced();
                document_.snapshotGraph();   // goes along with the graph (adoptImport), so the first edit does not have to make it
                document_.setPageSize(float(width), float(height));
                document_.installMetadata(meta);
                document_.undoStack().clear();
                progress_.set(1.0f);
                result.ok = true;
                result.warnings = tally_.warnings();
                return result;
            }

        private:
            // A layer or group being filled. The top level's pending layer has no network until something goes into it.
            struct Target {
                Network* net = nullptr;
                NodeId merge = jitnodes::invalidNodeId;
                Matrix2D ctm;   // the content's matrix to the page, in points
                NodeId symbol = jitnodes::invalidNodeId;   // the symbol it is in
            };

            void collectIds(const XmlNode& node) {
                if (const std::string* id = node.attr("id")) {
                    byId_.emplace(*id, &node);
                }
                for (const auto& child : node.children) {
                    collectIds(*child);
                }
            }

            static std::size_t countElements(const XmlNode& node) {
                std::size_t count = 1;
                for (const auto& child : node.children) {
                    count += countElements(*child);
                }
                return count;
            }

            void tick() {
                progress_.check();
                ++seen_;
                progress_.set(0.1f + 0.85f * float(seen_) / float((std::max)(elements_, std::size_t(1))));
            }

            // The page in points from width / height (user units are pixels, 0.75 pt), the viewBox the root matrix.
            void setUpPage(const XmlNode& root, double& width, double& height) {
                std::vector<double> box;
                if (const std::string* text = root.attr("viewBox")) {
                    box = svg::numberList(*text);
                }
                const bool haveBox = box.size() == 4 && box[2] > 0.0 && box[3] > 0.0;
                double w = 0.0, h = 0.0;
                if (!root.attr("width") || !svg::parseLength(*root.attr("width"), w) || !(w > 0.0)) {
                    w = haveBox ? box[2] : 816.0;
                }
                if (!root.attr("height") || !svg::parseLength(*root.attr("height"), h) || !(h > 0.0)) {
                    h = haveBox ? box[3] : 1056.0;
                }
                viewportWidth_ = haveBox ? box[2] : w;
                viewportHeight_ = haveBox ? box[3] : h;
                root_ = viewportMatrix(root, w, h).then(Matrix2D::scaling(svg::kPointsPerPixel));
                width = w * svg::kPointsPerPixel;
                height = h * svg::kPointsPerPixel;
                if (root_.isTranslateScale()) {
                    units_ = root_;
                    unitsInverse_ = root_.inverse();
                } else {
                    tally_.add("stretch");
                }
            }

            // An object's transform as written: conjugated into points when the units are converted, so it acts on point coordinates the
            // way `own` acts on user units.
            Matrix2D objectMatrix(const Matrix2D& own) const {
                return units_ ? unitsInverse_.then(own).then(*units_) : own;
            }

            BLPoint toPoints(double x, double y) const {
                if (!units_) {
                    return BLPoint(x, y);
                }
                const auto [px, py] = units_->apply(x, y);
                return BLPoint(px, py);
            }

            double toPoints(double length) const {
                return units_ ? length * units_->a : length;
            }


            // The objects made for each merge, in stacking order; wired once, at the end, by wireAll.
            void queueWire(Network& net, NodeId merge, NodeId object) {
                wires_[{&net, merge}].push_back(object);
            }

            void wireAll() {
                for (const auto& [where, objects] : wires_) {
                    std::vector<NodeId> order = objecttree::mergeInputs(*where.first, where.second);
                    order.insert(order.end(), objects.begin(), objects.end());
                    objecttree::setMergeInputs(*where.first, where.second, order);
                }
                wires_.clear();
            }

            NodeId rootMerge() {
                if (rootMerge_ == jitnodes::invalidNodeId) {
                    rootMerge_ = objecttree::ensureRootMerge(document_.network());
                }
                return rootMerge_;
            }

            // Inkscape layers become layers; the rest of the top level goes into a layer made for each run of it.
            void readTopLevel(const XmlNode& root) {
                const Style rootStyle = styleFor(root, Style());
                Target pending;
                for (const auto& child : root.children) {
                    if (layerGroup(*child) && (child->prefix.empty() || child->prefix == "svg")) {
                        tick();
                        pending = Target();
                        bool complete = true;
                        const Matrix2D own = child->attr("transform") ? svg::parseTransform(*child->attr("transform"), &complete) : Matrix2D();
                        if (!complete) {
                            tally_.add("transform");
                        }
                        Target top;
                        top.net = &document_.network();
                        top.merge = rootMerge();
                        top.ctm = units_ ? root_ : Matrix2D();
                        const Style style = styleFor(*child, rootStyle);
                        noteOwnEffects(style);
                        if (std::optional<Target> layer = addContainer(top, *child, layerTag, units_ ? own : own.then(root_), style)) {
                            readChildren(*child, *layer, style);
                        }
                        continue;
                    }
                    readElement(*child, pending, rootStyle, Matrix2D());
                }
            }

            // The pending top-level layer is made here, the first time something goes into it.
            Target& open(Target& target) {
                if (target.net == nullptr) {
                    Network& net = document_.network();
                    const NodeId id = objecttree::makeObject(net, layerTag, "");
                    queueWire(net, rootMerge(), id);
                    ObjectNode& layer = *objecttree::asContainer(net.node(id));
                    jitnodes::TransformValues values;
                    if (!units_ && jitnodes::decomposeTransform(root_, 0.0, 0.0, 0.0, values)) {
                        writeTransform(layer, values);
                    }
                    target.net = &layer.network();
                    target.merge = layer.mergeId();
                    target.ctm = root_;
                }
                return target;
            }

            static void writeTransform(jitnodes::Node& object, const jitnodes::TransformValues& v) {
                const std::pair<const char*, double> values[] = {{"tx", v.tx}, {"ty", v.ty}, {"rot", v.rot}, {"sx", v.sx}, {"sy", v.sy}, {"skew", v.skew}};
                for (const auto& [name, value] : values) {
                    const float rounded = std::fabs(value) < 1e-9 ? 0.0f : float(value);
                    if (rounded != jitnodes::transformParamDefault(name)) {
                        object.setFloat(name, rounded);
                    }
                }
            }

            void noteOwnEffects(const Style& style) {
                const std::pair<const char*, const char*> effects[] = {{"clip-path", "clip"}, {"mask", "mask"}, {"filter", "filter"}};
                for (const auto& [property, kind] : effects) {
                    if (style.given(property)) {
                        tally_.add(kind);
                    }
                }
            }

            // Opacity, blend, the lock, the label and hiding, on any object. The element's own display:none or visibility:hidden bypasses
            // the object, as the Outline's eye hides it; what it holds is hidden with it.
            void applyObjectSettings(ObjectNode& object, const XmlNode& node, const Style& style) {
                const double opacity = unitNumber(style.get("opacity"), 1.0);
                if (opacity < 1.0) {
                    object.setFloat("opacity", float(opacity));
                }
                if (const std::string* blend = style.get("mix-blend-mode"); blend != nullptr && *blend != "normal") {
                    const std::vector<std::string>& cssNames = svg::cssBlendModes();
                    const auto found = std::find(cssNames.begin(), cssNames.end(), *blend);
                    if (found == cssNames.end()) {
                        tally_.add("blend");
                    } else {
                        object.setFloat("blend", float(found - cssNames.begin()));
                    }
                }
                if (const std::string* insensitive = node.attr("sodipodi:insensitive"); insensitive != nullptr && *insensitive == "true") {
                    object.setFloat("locked", 1.0f);
                }
                const std::string label = labelOf(node);
                if (!label.empty() && label != object.name()) {
                    object.addTag(std::string(labelTagKey) + ":" + label);
                }
                const std::string display = ownProperty(node, "display");
                const std::string visibility = ownProperty(node, "visibility");
                if (display == "none" || visibility == "hidden" || visibility == "collapse") {
                    object.setBypassed(true);
                }
            }

            // A layer or group for `node` in `parent`, its object transform `own` (relative to the parent's content). Nothing when `own`
            // flattens it.
            std::optional<Target> addContainer(Target& parent, const XmlNode& node, const char* role, const Matrix2D& own, const Style& style) {
                jitnodes::TransformValues values;
                if (!jitnodes::decomposeTransform(objectMatrix(own), 0.0, 0.0, 0.0, values)) {
                    tally_.add("flat");
                    return std::nullopt;
                }
                Target& into = open(parent);
                const NodeId id = objecttree::makeObject(*into.net, role, nameOf(node, ""));
                queueWire(*into.net, into.merge, id);
                ObjectNode& object = *objecttree::asContainer(into.net->node(id));
                writeTransform(object, values);
                applyObjectSettings(object, node, style);
                Target inner;
                inner.net = &object.network();
                inner.merge = object.mergeId();
                inner.ctm = own.then(into.ctm);
                inner.symbol = into.symbol;
                return inner;
            }

            void readChildren(const XmlNode& node, Target& target, const Style& style) {
                for (const auto& child : node.children) {
                    readElement(*child, target, style, Matrix2D());
                }
            }

            // `outer` is applied after the element's own transform (a <use>'s placement of what it shows).
            void readElement(const XmlNode& node, Target& target, const Style& inherited, const Matrix2D& outer) {
                tick();
                if (!node.prefix.empty() && node.prefix != "svg") {
                    return;   // an editor's own elements (sodipodi:namedview ...)
                }
                static const std::set<std::string> definitions = {"defs", "symbol", "clipPath", "mask", "pattern", "linearGradient", "radialGradient",
                                                                  "style", "metadata", "title", "desc", "marker", "script", "filter", "font",
                                                                  "font-face", "cursor", "view", "animate", "animateTransform", "animateMotion",
                                                                  "set"};
                const std::string& name = node.name;
                if (definitions.count(name) != 0) {
                    return;
                }
                if (name == "flowRoot") {
                    tally_.add("flowed");
                    return;
                }
                bool complete = true;
                Matrix2D own = node.attr("transform") ? svg::parseTransform(*node.attr("transform"), &complete) : Matrix2D();
                if (!complete) {
                    tally_.add("transform");
                }
                own = own.then(outer);
                const Style style = styleFor(node, inherited);
                if (name == "use") {
                    readUse(node, target, style, own);
                    return;
                }
                if (name == "image") {
                    readImage(node, target, style, own);
                    return;
                }
                noteOwnEffects(style);
                if (name == "g" || name == "a" || name == "switch") {
                    if (std::optional<Target> group = addContainer(target, node, groupTag, own, style)) {
                        readChildren(node, *group, style);
                    }
                    return;
                }
                if (name == "svg") {
                    double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
                    svg::parseLength(ownProperty(node, "x"), x, viewportWidth_);
                    svg::parseLength(ownProperty(node, "y"), y, viewportHeight_);
                    if (!svg::parseLength(ownProperty(node, "width"), w, viewportWidth_)) {
                        w = viewportWidth_;
                    }
                    if (!svg::parseLength(ownProperty(node, "height"), h, viewportHeight_)) {
                        h = viewportHeight_;
                    }
                    const Matrix2D placed = viewportMatrix(node, w, h).then(Matrix2D::translation(x, y)).then(own);
                    if (std::optional<Target> group = addContainer(target, node, groupTag, placed, style)) {
                        readChildren(node, *group, style);
                    }
                    return;
                }
                static const std::set<std::string> shapes = {"path", "rect", "circle", "ellipse", "line", "polyline", "polygon"};
                if (shapes.count(name) != 0) {
                    readShape(node, target, style, own);
                    return;
                }
                if (name == "text") {
                    readText(node, target, style, own);
                    return;
                }
                tally_.add("unknown");
            }

            // What <use>s show, made a symbol once for every look it inherits.
            struct Symbol {
                NodeId id = jitnodes::invalidNodeId;
                const XmlNode* shown = nullptr;
                std::string inherited;   // the style from outside
                double scale = 1.0;      // to the page
                bool stroked = false;    // a stroke's width is the page's: another scale needs a symbol of its own
                bool reading = false;
            };

            static std::string inheritedText(const Style& style) {
                std::string text;
                for (const auto& [name, value] : style.props) {
                    if (std::find(std::begin(notInherited), std::end(notInherited), name) == std::end(notInherited)) {
                        text += name + ":" + value + ";";
                    }
                }
                return text;
            }

            static bool hasStroke(const Network& net) {
                for (const NodeId id : net.nodeIds()) {
                    const jitnodes::Node& node = net.node(id);
                    if (node.typeName() == strokeNodeType || (node.childNetwork() != nullptr && hasStroke(*node.childNetwork()))) {
                        return true;
                    }
                }
                return false;
            }

            std::string symbolLabel(const XmlNode& shown) {
                std::string wanted = labelOf(shown);
                if (const std::string* id = shown.attr("id"); wanted.empty() && id != nullptr) {
                    wanted = svg::trim(*id);
                }
                std::string label = wanted;
                for (int number = 2; !symbolLabels_.insert(label).second; ++number) {
                    label = wanted + " " + std::to_string(number);
                }
                return label;
            }

            // The symbol for `shown`, made on its first use; `ctm` is the first use's. invalidNodeId when it is being read: it shows itself.
            NodeId symbolFor(const XmlNode& shown, const Style& style, const Matrix2D& ctm) {
                const std::string inherited = inheritedText(style);
                const double scale = uniformScale(ctm);
                bool atOtherScale = false;
                const auto [from, to] = symbolsOf_.equal_range(&shown);
                for (auto each = from; each != to; ++each) {
                    const Symbol& known = symbols_[each->second];
                    if (known.reading) {
                        return jitnodes::invalidNodeId;
                    }
                    if (known.inherited != inherited) {
                        continue;
                    }
                    if (!known.stroked || std::fabs(known.scale - scale) <= 1e-4 * (std::max)(known.scale, scale)) {
                        return known.id;
                    }
                    atOtherScale = true;
                }
                if (atOtherScale) {
                    tally_.add("usescale");
                }
                const std::string label = symbolLabel(shown);
                const NodeId id = objecttree::makeObject(document_.network(), symbolTag, identifierOf(label));
                ObjectNode& definition = static_cast<ObjectNode&>(document_.network().node(id));
                if (label != definition.name()) {
                    definition.addTag(std::string(labelTagKey) + ":" + label);
                }
                const std::size_t index = symbols_.size();
                symbols_.push_back({id, &shown, inherited, scale, false, true});
                symbolsOf_.emplace(&shown, index);
                Target inside;
                inside.net = &definition.network();
                inside.merge = definition.mergeId();
                inside.ctm = ctm;
                inside.symbol = id;
                if (shown.name == "symbol" || shown.name == "svg") {
                    readChildren(shown, inside, styleFor(shown, style));
                } else {
                    readElement(shown, inside, style, Matrix2D());
                }
                symbols_[index].stroked = hasStroke(definition.network());
                symbols_[index].reading = false;
                return id;
            }

            // <use>: an instance of a symbol made of what it names, placed at (x, y) under the use's transform; a <symbol> or <svg> in a
            // viewport of the use's size.
            void readUse(const XmlNode& node, Target& target, const Style& style, const Matrix2D& own) {
                const std::string* href = hrefOf(node);
                const auto found = href != nullptr && href->size() > 1 && (*href)[0] == '#' ? byId_.find(href->substr(1)) : byId_.end();
                if (found == byId_.end()) {
                    tally_.add(href != nullptr && !href->empty() && (*href)[0] != '#' ? "useout" : "use");
                    return;
                }
                const XmlNode& shown = *found->second;
                double x = 0.0, y = 0.0;
                svg::parseLength(ownProperty(node, "x"), x, viewportWidth_);
                svg::parseLength(ownProperty(node, "y"), y, viewportHeight_);
                Matrix2D placed = Matrix2D::translation(x, y).then(own);
                Style look = style;
                noteOwnEffects(style);
                if (shown.name == "symbol" || shown.name == "svg") {
                    double w = 0.0, h = 0.0;
                    if (!svg::parseLength(ownProperty(node, "width"), w, viewportWidth_) && !svg::parseLength(ownProperty(shown, "width"), w)) {
                        w = 0.0;
                    }
                    if (!svg::parseLength(ownProperty(node, "height"), h, viewportHeight_) && !svg::parseLength(ownProperty(shown, "height"), h)) {
                        h = 0.0;
                    }
                    const std::vector<double> box = shown.attr("viewBox") ? svg::numberList(*shown.attr("viewBox")) : std::vector<double>();
                    if (w <= 0.0 && box.size() == 4) {
                        w = box[2];
                    }
                    if (h <= 0.0 && box.size() == 4) {
                        h = box[3];
                    }
                    placed = viewportMatrix(shown, w, h).then(placed);
                    // A symbol has no opacity or blend of its own here: each instance gets it.
                    const Style inner = styleFor(shown, style);
                    noteOwnEffects(inner);
                    if (inner.given("opacity")) {
                        look.props["opacity"] = svg::formatNumber(unitNumber(style.get("opacity"), 1.0) * unitNumber(inner.get("opacity"), 1.0), 6);
                    }
                    if (inner.given("mix-blend-mode") && !style.given("mix-blend-mode")) {
                        look.props["mix-blend-mode"] = *inner.get("mix-blend-mode");
                    }
                }
                jitnodes::TransformValues values;
                if (!jitnodes::decomposeTransform(objectMatrix(placed), 0.0, 0.0, 0.0, values)) {
                    tally_.add("flat");
                    return;
                }
                Target& into = open(target);
                const NodeId symbol = symbolFor(shown, style, placed.then(into.ctm));
                if (symbol == jitnodes::invalidNodeId) {
                    tally_.add("use");
                    return;
                }
                const jitnodes::Node& definition = document_.network().node(symbol);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, nameOf(node, definition.name()));
                queueWire(*into.net, into.merge, holder.id());
                SketchDocument::showInstance(holder, definition);
                writeTransform(holder, values);
                applyObjectSettings(holder, node, look);
            }

            // What a fill or stroke is painted with; with a gradient, the colour's alpha is its opacity.
            struct Paint {
                newui::Color color{0.0f, 0.0f, 0.0f, 1.0f};
                std::optional<Gradient> gradient;
            };

            // The box of what is painted, in its user space; nothing when that is not known.
            using BoxOf = std::function<std::optional<BLBox>()>;

            // A paint ("none", a colour, currentColor, url(#gradient) with an optional fallback); nothing for none.
            std::optional<Paint> paintOf(const Style& style, const char* property, const char* opacityProperty, bool fillByDefault, const BoxOf& boxOf) {
                const std::string* value = style.get(property);
                std::optional<Paint> paint;
                const auto solid = [&paint](const std::optional<newui::Color>& color) {
                    if (color) {
                        paint = Paint{*color, std::nullopt};
                    }
                };
                if (value == nullptr) {
                    if (fillByDefault) {
                        paint = Paint();
                    }
                } else if (*value == "none" || value->empty()) {
                    return std::nullopt;
                } else if (*value == "currentColor") {
                    const std::string* current = style.get("color");
                    paint = Paint();
                    solid(current != nullptr ? svg::parseColor(*current) : std::nullopt);
                } else if (value->compare(0, 4, "url(") == 0) {
                    const auto found = byId_.find(urlId(*value));
                    const std::size_t close = value->find(')');
                    const std::string fallback = close == std::string::npos ? std::string() : svg::trim(value->substr(close + 1));
                    if (found != byId_.end() && (found->second->name == "linearGradient" || found->second->name == "radialGradient")) {
                        paint = gradientOf(*found->second, boxOf);
                    } else {
                        if (found != byId_.end() && found->second->name == "pattern") {
                            tally_.add("pattern");
                        }
                        if (!fallback.empty() && fallback != "none") {
                            solid(svg::parseColor(fallback));
                        }
                    }
                } else {
                    solid(svg::parseColor(*value));
                    if (!paint) {
                        tally_.add("colour");
                    }
                }
                if (paint) {
                    paint->color.a *= float(unitNumber(style.get(opacityProperty), 1.0));
                }
                return paint;
            }

            // A linearGradient or radialGradient over what has this box, in the space its points are in. One colour where the gradient has only
            // one or no length; nothing without stops, or for a box without width or height when it goes by the box.
            std::optional<Paint> gradientOf(const XmlNode& element, const BoxOf& boxOf) {
                const std::vector<const XmlNode*> chain = gradientChain(element, byId_);
                const auto said = [&chain](const char* name) {
                    for (const XmlNode* each : chain) {
                        if (const std::string* value = each->attr(name)) {
                            return svg::trim(*value);
                        }
                    }
                    return std::string();
                };
                Gradient gradient;
                gradient.stops = stopsOf(chain);
                if (gradient.stops.empty()) {
                    return std::nullopt;
                }
                const bool byBox = said("gradientUnits") != "userSpaceOnUse";
                const auto place = [&](const char* name, double base, double fallback) {
                    double value = fallback * (byBox ? 1.0 : base);
                    const std::string text = said(name);
                    return !text.empty() && svg::parseLength(text, value, byBox ? 1.0 : base) ? value : fallback * (byBox ? 1.0 : base);
                };
                const std::string spread = said("spreadMethod");
                gradient.spread = spread == "repeat" ? Gradient::Spread::Repeat : spread == "reflect" ? Gradient::Spread::Reflect : Gradient::Spread::Pad;
                gradient.blend = ownProperty(element, "color-interpolation") == "linearRGB" ? Gradient::Blend::Linear : Gradient::Blend::Srgb;
                bool flat = gradient.stops.size() < 2;
                if (element.name == "linearGradient") {
                    gradient.axis = Gradient::Axis::User;
                    gradient.startX = place("x1", viewportWidth_, 0.0);
                    gradient.startY = place("y1", viewportHeight_, 0.0);
                    gradient.endX = place("x2", viewportWidth_, 1.0);
                    gradient.endY = place("y2", viewportHeight_, 0.0);
                    flat = flat || (gradient.startX == gradient.endX && gradient.startY == gradient.endY);
                } else {
                    const double across = std::hypot(viewportWidth_, viewportHeight_) / std::sqrt(2.0);
                    const BLPoint centre(place("cx", viewportWidth_, 0.5), place("cy", viewportHeight_, 0.5));
                    const double radius = place("r", across, 0.5), focalRadius = (std::max)(place("fr", across, 0.0), 0.0);
                    const BLPoint focus(said("fx").empty() ? centre.x : place("fx", viewportWidth_, 0.5), said("fy").empty() ? centre.y : place("fy", viewportHeight_, 0.5));
                    flat = flat || !(radius > 0.0) || focalRadius >= radius;
                    if (!flat && !gradient.setCircles(focus, focalRadius, centre, radius)) {
                        tally_.add("gradient");
                    }
                }
                Paint paint;
                const GradientStop& shown = flat ? gradient.stops.back() : gradient.stops.front();
                paint.color = newui::Color(shown.r, shown.g, shown.b, flat ? shown.a : 1.0f);
                if (flat) {
                    return paint;
                }

                bool complete = true;
                Matrix2D m = svg::parseTransform(said("gradientTransform"), &complete);
                if (!complete) {
                    tally_.add("transform");
                }
                const std::optional<BLBox> box = byBox ? boxOf() : std::nullopt;
                if (byBox && !box) {
                    // By the box the text has once it is on its curve.
                    paint.gradient = gradient.through(BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f)).inBox(BLBox(0.0, 0.0, 1.0, 1.0));
                    return paint;
                }
                if (byBox) {
                    const double w = box->x1 - box->x0, h = box->y1 - box->y0;
                    if (!(w > 1e-9) || !(h > 1e-9)) {
                        return std::nullopt;
                    }
                    m = m.then(Matrix2D{w, 0.0, 0.0, h, box->x0, box->y0});
                }
                if (units_) {
                    m = m.then(*units_);
                }
                if (!m.invertible()) {
                    return std::nullopt;
                }
                gradient = gradient.through(BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f));
                if (byBox) {
                    const BLPoint first = toPoints(box->x0, box->y0), last = toPoints(box->x1, box->y1);
                    gradient = gradient.inBox(BLBox(first.x, first.y, last.x, last.y));
                }
                paint.gradient = gradient;
                return paint;
            }

            struct ShapeSpec {
                std::string type;                      // a generator; empty for a path
                std::map<std::string, float> params;
                std::vector<Subpath> subpaths;
                BLBox box{0.0, 0.0, 0.0, 0.0};
            };

            double length(const XmlNode& node, const char* name, double base, double fallback = 0.0) const {
                double value = fallback;
                const std::string text = ownProperty(node, name);
                if (text.empty() || text == "auto" || !svg::parseLength(text, value, base)) {
                    return fallback;
                }
                return value;
            }

            // What the element draws in its own user space; nothing when it draws nothing (no size, too few points, no path data).
            std::optional<ShapeSpec> specOf(const XmlNode& node) {
                ShapeSpec spec;
                const std::string& name = node.name;
                if (name == "rect") {
                    const double x = length(node, "x", viewportWidth_), y = length(node, "y", viewportHeight_);
                    const double w = length(node, "width", viewportWidth_), h = length(node, "height", viewportHeight_);
                    if (!(w > 0.0) || !(h > 0.0)) {
                        return std::nullopt;
                    }
                    double rx = length(node, "rx", viewportWidth_, -1.0), ry = length(node, "ry", viewportHeight_, -1.0);
                    if (rx < 0.0) {
                        rx = ry;
                    }
                    if (ry < 0.0) {
                        ry = rx;
                    }
                    spec.box = BLBox(x, y, x + w, y + h);
                    rx = std::clamp(rx, 0.0, w / 2.0);
                    ry = std::clamp(ry, 0.0, h / 2.0);
                    if (std::fabs(rx - ry) > 1e-9) {
                        BLPath path;
                        path.add_round_rect(BLRoundRect(x, y, w, h, rx, ry));
                        spec.subpaths = subpathsOf(path);
                        return spec;
                    }
                    spec.type = "rect";
                    spec.params = {{"x", float(x)}, {"y", float(y)}, {"width", float(w)}, {"height", float(h)}, {"radius", float(rx)}};
                    return spec;
                }
                if (name == "circle" || name == "ellipse") {
                    const double cx = length(node, "cx", viewportWidth_), cy = length(node, "cy", viewportHeight_);
                    double rx = name == "circle" ? length(node, "r", viewportWidth_) : length(node, "rx", viewportWidth_, -1.0);
                    double ry = name == "circle" ? rx : length(node, "ry", viewportHeight_, -1.0);
                    if (rx < 0.0) {
                        rx = ry;
                    }
                    if (ry < 0.0) {
                        ry = rx;
                    }
                    if (!(rx > 0.0) || !(ry > 0.0)) {
                        return std::nullopt;
                    }
                    spec.box = BLBox(cx - rx, cy - ry, cx + rx, cy + ry);
                    spec.type = "ellipse";
                    spec.params = {{"cx", float(cx)}, {"cy", float(cy)}, {"rx", float(rx)}, {"ry", float(ry)}};
                    return spec;
                }
                if (name == "line") {
                    spec.type = "line";
                    spec.params = {{"x1", float(length(node, "x1", viewportWidth_))}, {"y1", float(length(node, "y1", viewportHeight_))},
                                   {"x2", float(length(node, "x2", viewportWidth_))}, {"y2", float(length(node, "y2", viewportHeight_))}};
                    spec.box = BLBox((std::min)(spec.params["x1"], spec.params["x2"]), (std::min)(spec.params["y1"], spec.params["y2"]),
                                     (std::max)(spec.params["x1"], spec.params["x2"]), (std::max)(spec.params["y1"], spec.params["y2"]));
                    return spec;
                }
                BLPath path;
                if (name == "polyline" || name == "polygon") {
                    const std::vector<double> v = svg::numberList(ownProperty(node, "points"));
                    if (v.size() < 4) {
                        return std::nullopt;
                    }
                    path.move_to(v[0], v[1]);
                    for (std::size_t i = 2; i + 1 < v.size(); i += 2) {
                        path.line_to(v[i], v[i + 1]);
                    }
                    if (name == "polygon") {
                        path.close();
                    }
                } else {
                    const std::string* d = node.attr("d");
                    if (d == nullptr || !svg::parsePathData(*d, path)) {
                        if (d != nullptr && !svg::trim(*d).empty()) {
                            tally_.add("path");
                        }
                    }
                }
                spec.subpaths = subpathsOf(path);
                if (spec.subpaths.empty()) {
                    return std::nullopt;
                }
                path.get_bounding_box(&spec.box);
                return spec;
            }

            // The live shape's numbers in points (positions through the units matrix, sizes scaled).
            std::map<std::string, float> paramsInPoints(const ShapeSpec& spec) const {
                std::map<std::string, float> params = spec.params;
                const auto place = [&](const char* xName, const char* yName) {
                    const BLPoint p = toPoints(params[xName], params[yName]);
                    params[xName] = float(p.x);
                    params[yName] = float(p.y);
                };
                const auto size = [&](const char* name) {
                    params[name] = float(toPoints(params[name]));
                };
                if (spec.type == "rect") {
                    place("x", "y");
                    size("width");
                    size("height");
                    size("radius");
                } else if (spec.type == "ellipse") {
                    place("cx", "cy");
                    size("rx");
                    size("ry");
                } else if (spec.type == "line") {
                    place("x1", "y1");
                    place("x2", "y2");
                }
                return params;
            }

            // What a clip path that is one upright rectangle, in the user space of the element it clips, leaves of it; nothing for any other.
            std::optional<BLBox> clipBoxOf(const Style& style) const {
                const std::string* clip = style.get("clip-path");
                const std::size_t from = clip != nullptr ? clip->find('#') : std::string::npos;
                const std::size_t to = from != std::string::npos ? clip->find_first_of("\"')", from) : std::string::npos;
                const auto found = to != std::string::npos ? byId_.find(clip->substr(from + 1, to - from - 1)) : byId_.end();
                if (found == byId_.end() || found->second->name != "clipPath" || found->second->children.size() != 1 || found->second->attr("transform") ||
                    found->second->attr("clip-path") || ownProperty(*found->second, "clipPathUnits") == "objectBoundingBox") {
                    return std::nullopt;
                }
                const XmlNode& rect = *found->second->children.front();
                const double x = length(rect, "x", viewportWidth_), y = length(rect, "y", viewportHeight_);
                const double w = length(rect, "width", viewportWidth_), h = length(rect, "height", viewportHeight_);
                if (rect.name != "rect" || rect.attr("transform") || rect.attr("rx") || rect.attr("ry") || rect.attr("clip-path") || !(w > 0.0) || !(h > 0.0)) {
                    return std::nullopt;
                }
                return BLBox(x, y, x + w, y + h);
            }

            void readImage(const XmlNode& node, Target& target, const Style& style, const Matrix2D& own) {
                const std::optional<BLBox> clip = clipBoxOf(style);
                if (!clip) {
                    noteOwnEffects(style);
                }
                const std::string* href = hrefOf(node);
                NewImage image;
                if (href != nullptr) {
                    const std::string link = svg::trim(*href);
                    if (std::optional<std::string> bytes = svg::dataOf(link)) {
                        image.picture = pictures::add(std::move(*bytes), nameOf(node, "image"));
                    } else if (const std::optional<std::string> file = svg::linkedFile(link, folder_); file && pictures::isPictureFile(*file)) {
                        image.file = *file;
                        image.picture = pictures::link(*file);
                        tally_.add("missing", image.picture == nullptr ? 1 : 0);
                    }
                }
                if (image.picture == nullptr && image.file.empty()) {
                    tally_.add("image");
                    return;
                }

                const double x = length(node, "x", viewportWidth_), y = length(node, "y", viewportHeight_);
                double w = length(node, "width", viewportWidth_, -1.0), h = length(node, "height", viewportHeight_, -1.0);
                const double across = image.picture != nullptr ? image.picture->width() : (w > 0.0 ? w : 100.0);
                const double down = image.picture != nullptr ? image.picture->height() : (h > 0.0 ? h : 100.0);
                if (w < 0.0) {
                    w = h < 0.0 ? across : h * across / down;
                }
                if (h < 0.0) {
                    h = w * down / across;
                }
                jitnodes::TransformValues values;
                if (!(w > 0.0) || !(h > 0.0)) {
                    return;
                }
                if (!jitnodes::decomposeTransform(objectMatrix(own), 0.0, 0.0, 0.0, values)) {
                    tally_.add("flat");
                    return;
                }
                const Matrix2D fitted = fittedInto(node, across, down, w, h).then(Matrix2D::translation(x, y));
                const BLBox box(fitted.e, fitted.f, fitted.e + across * fitted.a, fitted.f + down * fitted.d);
                BLBox left((std::max)(x, box.x0), (std::max)(y, box.y0), (std::min)(x + w, box.x1), (std::min)(y + h, box.y1));
                if (clip) {
                    left = BLBox((std::max)(left.x0, clip->x0), (std::max)(left.y0, clip->y0), (std::min)(left.x1, clip->x1), (std::min)(left.y1, clip->y1));
                }
                if (!(left.x1 > left.x0) || !(left.y1 > left.y0)) {
                    return;
                }
                const auto share = [](double value, double from, double to) {
                    const double part = (value - from) / (to - from);
                    return part < 1e-6 ? 0.0 : (part > 1.0 - 1e-6 ? 1.0 : part);
                };
                image.part = BLBox(share(left.x0, box.x0, box.x1), share(left.y0, box.y0, box.y1), share(left.x1, box.x0, box.x1), share(left.y1, box.y0, box.y1));
                const BLPoint first = toPoints(box.x0, box.y0), last = toPoints(box.x1, box.y1);
                image.box = BLRect(first.x, first.y, last.x - first.x, last.y - first.y);
                if (const std::string* rendering = style.get("image-rendering")) {
                    image.smooth = *rendering != "pixelated" && *rendering != "crisp-edges" && *rendering != "optimizeSpeed";
                }

                Target& into = open(target);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, nameOf(node, "image"));
                queueWire(*into.net, into.merge, holder.id());
                writeTransform(holder, values);
                addImageNode(holder.network(), objecttree::geometryNameOf(holder), image);
                applyObjectSettings(holder, node, style);
            }

            // A shape object made for an element, and the matrix from that element's own user space to the page.
            struct Made {
                Network* net = nullptr;   // null when it draws nothing
                NodeId object = jitnodes::invalidNodeId;
                Matrix2D ctm;
                NodeId symbol = jitnodes::invalidNodeId;
            };

            Made readShape(const XmlNode& node, Target& target, const Style& style, const Matrix2D& own) {
                Made made;
                const std::optional<ShapeSpec> spec = specOf(node);
                if (!spec) {
                    return made;
                }
                jitnodes::TransformValues values;
                if (!jitnodes::decomposeTransform(objectMatrix(own), 0.0, 0.0, 0.0, values)) {
                    tally_.add("flat");
                    return made;
                }
                Target& into = open(target);
                made.ctm = own.then(into.ctm);
                made.symbol = into.symbol;
                const std::string fallback = spec->type.empty() ? node.name : (node.name == "circle" ? std::string("circle") : spec->type);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, nameOf(node, fallback));
                queueWire(*into.net, into.merge, holder.id());
                writeTransform(holder, values);
                Network& net = holder.network();
                NodeId first = jitnodes::invalidNodeId;
                if (!spec->type.empty()) {
                    first = net.addNode(spec->type, objecttree::geometryNameOf(holder));
                    for (const auto& [param, value] : paramsInPoints(*spec)) {
                        net.node(first).setFloat(param, value);
                    }
                } else {
                    std::vector<Subpath> subpaths = spec->subpaths;
                    for (Subpath& subpath : subpaths) {
                        for (BLPoint& point : subpath.points) {
                            point = toPoints(point.x, point.y);
                        }
                    }
                    first = net.addNode("geometry", objecttree::geometryNameOf(holder));
                    net.node(first).setGeometryParam("geometry", geometryOf(subpaths, net.keyPrefix() + net.node(first).uidText()));
                }

                const SketchDocument::PathLook look = lookOf(style, uniformScale(made.ctm), node.name != "line", [&spec] { return std::optional<BLBox>(spec->box); });
                for (const char* marker : {"marker", "marker-start", "marker-mid", "marker-end"}) {
                    if (style.given(marker)) {
                        tally_.add("marker");
                        break;
                    }
                }
                const NodeId last = SketchDocument::appendLook(net, first, look);
                if (const std::string* rule = style.get("fill-rule"); rule != nullptr && *rule == "evenodd") {
                    for (const NodeId id : net.nodeIds()) {
                        if (net.node(id).typeName() == fillNodeType) {
                            net.node(id).setFloat("evenOdd", 1.0f);
                        }
                    }
                }
                net.setDisplayNode(last);
                applyObjectSettings(holder, node, style);
                made.net = into.net;
                made.object = holder.id();
                made_.emplace(&node, made);
                return made;
            }

            // The fill and stroke a style asks for; `scale` turns its stroke width into points.
            SketchDocument::PathLook lookOf(const Style& style, double scale, bool filled, const BoxOf& boxOf) {
                SketchDocument::PathLook look;
                const std::optional<Paint> fill = filled ? paintOf(style, "fill", "fill-opacity", true, boxOf) : std::nullopt;
                look.hasFill = fill.has_value();
                if (fill) {
                    look.fill = fill->color;
                    look.fillGradient = fill->gradient;
                }
                const std::optional<Paint> stroke = paintOf(style, "stroke", "stroke-opacity", false, boxOf);
                double strokeWidth = 1.0;
                if (const std::string* width = style.get("stroke-width")) {
                    if (!svg::parseLength(*width, strokeWidth, std::hypot(viewportWidth_, viewportHeight_) / std::sqrt(2.0))) {
                        strokeWidth = 1.0;
                    }
                }
                look.hasStroke = stroke.has_value() && strokeWidth > 0.0;
                if (look.hasStroke) {
                    look.stroke = stroke->color;
                    look.strokeGradient = stroke->gradient;
                    look.strokeWidth = float(strokeWidth * scale);
                    if (style.given("stroke-dasharray")) {
                        tally_.add("dash");
                    }
                    const std::string* cap = style.get("stroke-linecap");
                    const std::string* join = style.get("stroke-linejoin");
                    if ((cap != nullptr && *cap != "butt") || (join != nullptr && *join != "miter")) {
                        tally_.add("capjoin");
                    }
                }
                return look;
            }

            // ---- Text (docs/text-plan.md, TX-16) ----

            // The <textPath> a run of characters is in.
            struct TextPath {
                const XmlNode* node = nullptr;
                const XmlNode* curve = nullptr;
            };

            // The characters of one <text>, in order.
            struct TextContent {
                std::vector<svg::TextCharacter> characters;
                std::vector<svg::TextFormat> formats;
                std::vector<Style> styles;               // of each format
                std::map<std::string, std::size_t> known;
                std::vector<TextPath> paths;
                bool turned = false;
            };

            // A text whose curve is found or made once every element has been read: it may come after the text.
            struct Follower {
                Network* net = nullptr;
                NodeId text = jitnodes::invalidNodeId;
                TextPath path;
                double along = 0.0;      // from where the path's text starts, in the file's units
                double size = 0.0;
                Target target;           // what the text is in
                Matrix2D own;            // from the text's user space into that
            };

            static std::size_t formatOf(const Style& style, TextContent& content) {
                std::string key;
                for (const auto& [name, value] : style.props) {
                    if (std::find(std::begin(notInherited), std::end(notInherited), name) == std::end(notInherited) || name == "alignment-baseline" ||
                        name == "baseline-shift") {
                        key += name + ":" + value + ";";
                    }
                }
                const auto [found, added] = content.known.emplace(key, content.formats.size());
                if (added) {
                    content.formats.push_back(svg::formatFrom(style.props));
                    content.styles.push_back(style);
                }
                return found->second;
            }

            static void addCharacters(const std::string& text, const Style& style, int path, TextContent& content) {
                if (text.empty()) {
                    return;
                }
                const std::size_t format = formatOf(style, content);
                const bool preserve = content.formats[format].preserve;
                const std::string* space = style.get("white-space");
                const bool lines = preserve && space != nullptr && *space != "pre-xml";
                for (std::size_t i = 0; i < text.size();) {
                    std::size_t end = i + 1;
                    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
                        ++end;
                    }
                    svg::TextCharacter character;
                    character.bytes = text.substr(i, end - i);
                    character.format = format;
                    character.path = path;
                    i = end;
                    if (character.bytes == "\r") {
                        continue;
                    }
                    const bool white = character.bytes == " " || character.bytes == "\t" || character.bytes == "\n";
                    if (white && !(lines && character.bytes == "\n")) {
                        character.bytes = " ";
                        if (!preserve && (content.characters.empty() || content.characters.back().bytes == " ")) {
                            continue;
                        }
                    }
                    content.characters.push_back(std::move(character));
                }
            }

            void collectText(const XmlNode& node, const Style& style, int path, TextContent& content) {
                const std::size_t first = content.characters.size();
                std::size_t done = 0;
                for (std::size_t i = 0; i < node.children.size(); ++i) {
                    addCharacters(node.text.substr(done, node.childAt[i] - done), style, path, content);
                    done = node.childAt[i];
                    const XmlNode& child = *node.children[i];
                    const bool svgOwn = child.prefix.empty() || child.prefix == "svg";
                    if (!svgOwn || (child.name != "tspan" && child.name != "a" && child.name != "textPath")) {
                        continue;
                    }
                    const Style inner = styleFor(child, style);
                    const std::string* display = inner.get("display");
                    const std::string* visibility = inner.get("visibility");
                    if ((display != nullptr && *display == "none") || (visibility != nullptr && (*visibility == "hidden" || *visibility == "collapse"))) {
                        continue;
                    }
                    if (child.name != "textPath") {
                        collectText(child, inner, path, content);
                        continue;
                    }
                    if (const XmlNode* curve = curveFor(child)) {
                        content.paths.push_back(TextPath{&child, curve});
                        collectText(child, inner, int(content.paths.size()) - 1, content);
                    } else {
                        tally_.add("textpath");
                    }
                }
                addCharacters(node.text.substr(done), style, path, content);
                placeCharacters(node, style, first, content);
            }

            // The shape a <textPath> names, or one made of its own path data.
            const XmlNode* curveFor(const XmlNode& node) {
                static const std::set<std::string> shapes = {"path", "rect", "circle", "ellipse", "line", "polyline", "polygon"};
                if (const std::string* data = node.attr("path")) {
                    auto curve = std::make_unique<XmlNode>();
                    curve->name = "path";
                    curve->attrs["d"] = *data;
                    curves_.push_back(std::move(curve));
                    return curves_.back().get();
                }
                const std::string* href = hrefOf(node);
                const auto found = href != nullptr && href->size() > 1 && (*href)[0] == '#' ? byId_.find(href->substr(1)) : byId_.end();
                return found != byId_.end() && shapes.count(found->second->name) != 0 ? found->second : nullptr;
            }

            // The element's x, y, dx and dy, a value per character; those of the elements inside it come first.
            void placeCharacters(const XmlNode& node, const Style& style, std::size_t first, TextContent& content) {
                using Place = std::optional<double> svg::TextCharacter::*;
                const std::tuple<const char*, Place, double> lists[] = {{"x", &svg::TextCharacter::x, viewportWidth_},
                                                                        {"y", &svg::TextCharacter::y, viewportHeight_},
                                                                        {"dx", &svg::TextCharacter::dx, viewportWidth_},
                                                                        {"dy", &svg::TextCharacter::dy, viewportHeight_}};
                for (const auto& [name, place, base] : lists) {
                    const std::string* list = node.name != "textPath" ? node.attr(name) : nullptr;
                    if (list == nullptr) {
                        continue;
                    }
                    std::string words = *list;
                    std::replace(words.begin(), words.end(), ',', ' ');
                    std::istringstream in(words);
                    std::string word;
                    for (std::size_t i = first; i < content.characters.size() && in >> word; ++i) {
                        double value = 0.0;
                        std::optional<double>& at = content.characters[i].*place;
                        if (!at && svg::lengthInFont(word, number(style.get("font-size"), 16.0), value, base)) {
                            at = value;
                        }
                    }
                }
                if (const std::string* turns = node.attr("rotate")) {
                    const std::vector<double> angles = svg::numberList(*turns);
                    content.turned = content.turned || std::any_of(angles.begin(), angles.end(), [](double angle) { return angle != 0.0; });
                }
            }

            // Each run of one look becomes a text; more than one go into a group that has the element's transform and settings.
            void readText(const XmlNode& node, Target& target, const Style& style, const Matrix2D& own) {
                TextContent content;
                collectText(node, style, -1, content);
                std::vector<svg::TextBlock> blocks = svg::textBlocks(content.characters, content.formats);
                if (blocks.empty()) {
                    return;
                }
                if (content.turned) {
                    tally_.add("turned");
                }
                if (const std::string* mode = style.get("writing-mode"); mode != nullptr && (mode->rfind("tb", 0) == 0 || mode->rfind("vertical", 0) == 0)) {
                    tally_.add("vertical");
                }
                fitLength(node, blocks, content);
                if (blocks.size() == 1) {
                    jitnodes::TransformValues values;
                    if (!jitnodes::decomposeTransform(objectMatrix(own), 0.0, 0.0, 0.0, values)) {
                        tally_.add("flat");
                        return;
                    }
                    ObjectNode& holder = addTextBlock(blocks.front(), blocks, content, open(target), nameOf(node, "text"), own);
                    writeTransform(holder, values);
                    applyObjectSettings(holder, node, style);
                    return;
                }
                if (std::optional<Target> group = addContainer(target, node, groupTag, own, style)) {
                    for (const svg::TextBlock& block : blocks) {
                        addTextBlock(block, blocks, content, *group, "text", Matrix2D());
                    }
                }
            }

            // textLength: the letters are spaced so that the line is as long as the file says.
            static void fitLength(const XmlNode& node, const std::vector<svg::TextBlock>& blocks, TextContent& content) {
                const std::string* wanted = node.attr("textLength");
                if (wanted == nullptr || blocks.size() != 1 || blocks.front().text.find('\n') != std::string::npos) {
                    return;
                }
                const svg::TextBlock& block = blocks.front();
                TextStyle& style = content.formats[block.format].style;
                const std::size_t letters = std::size_t(std::count_if(block.text.begin(), block.text.end(),
                                                                      [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
                double length = 0.0;
                if (letters < 2 || !svg::lengthInFont(*wanted, style.size, length) || !(length > 0.0)) {
                    return;
                }
                const double now = advanceOf(block.text, style) - style.tracking / 1000.0 * style.size;
                style.tracking += (length - now) / double(letters - 1) / style.size * 1000.0;
            }

            // The box of a whole <text> as SVG has it: the lines at the height of their fonts. Nothing when some of it is on a curve.
            static std::optional<BLBox> boxOfText(const std::vector<svg::TextBlock>& blocks, const TextContent& content) {
                std::optional<BLBox> box;
                for (const svg::TextBlock& block : blocks) {
                    if (block.path >= 0) {
                        return std::nullopt;
                    }
                    TextStyle style = content.formats[block.format].style;
                    style.align = block.align;
                    style.leading = block.leading;
                    const TextLayout layout = layoutText(block.text, style, block.kerning);
                    for (const LaidLine& line : layout.lines) {
                        const double left = block.x - block.align * line.width, y = block.y + line.baseline;
                        const BLBox own(left, y - layout.ascent, left + line.width, y + layout.descent);
                        box = !box ? own : BLBox((std::min)(box->x0, own.x0), (std::min)(box->y0, own.y0), (std::max)(box->x1, own.x1), (std::max)(box->y1, own.y1));
                    }
                }
                return box;
            }

            ObjectNode& addTextBlock(const svg::TextBlock& block, const std::vector<svg::TextBlock>& blocks, const TextContent& content, Target& into, const std::string& name,
                                     const Matrix2D& own) {
                const svg::TextFormat& format = content.formats[block.format];
                const Style& style = content.styles[block.format];
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, name);
                queueWire(*into.net, into.merge, holder.id());
                Network& net = holder.network();
                NewText text;
                text.text = block.text;
                text.style = format.style;
                text.style.size = toPoints(format.style.size);
                text.style.align = block.align;
                text.style.leading = block.leading;
                text.kerning = block.kerning;
                if (block.path < 0) {
                    const BLPoint at = toPoints(block.x, block.y);
                    text.x = at.x;
                    text.y = at.y;
                } else {
                    text.style.baseline = -toPoints(block.y);
                }
                const std::string inner = objecttree::geometryNameOf(holder);
                const NodeId glyphs = addTextNodes(net, inner, text);
                net.setDisplayNode(SketchDocument::appendLook(net, glyphs, lookOf(style, uniformScale(own.then(into.ctm)), true, [&] { return boxOfText(blocks, content); })));
                if (!textfonts::available(format.style.font)) {
                    tally_.add("font");
                }
                if (style.given("text-decoration")) {
                    tally_.add("decoration");
                }
                if (block.path >= 0) {
                    Follower follower;
                    follower.net = &net;
                    follower.text = net.findNode(inner);
                    follower.path = content.paths[std::size_t(block.path)];
                    follower.along = block.x;
                    follower.size = format.style.size;
                    follower.target = into;
                    follower.own = own;
                    followers_.push_back(std::move(follower));
                }
                return holder;
            }

            // Puts the texts of <textPath>s on their curves: the shape drawn for the path where that is in the same place, else one of its own
            // that shows nothing.
            void followCurves() {
                for (Follower& follower : followers_) {
                    progress_.check();
                    const XmlNode& curve = *follower.path.curve;
                    const Matrix2D turned = curve.attr("transform") ? svg::parseTransform(*curve.attr("transform")) : Matrix2D();
                    const Matrix2D wanted = turned.then(follower.own).then(follower.target.ctm);
                    const auto [from, to] = made_.equal_range(&curve);
                    const auto drawn = std::find_if(from, to, [&](const auto& each) {
                        return each.second.symbol == follower.target.symbol && sameMatrix(each.second.ctm, wanted);
                    });
                    Made made;
                    if (drawn != to) {
                        made = drawn->second;
                    } else {
                        Style unseen;
                        unseen.props["fill"] = "none";
                        made = readShape(curve, follower.target, unseen, turned.then(follower.own));
                        if (made.net != nullptr) {
                            made.net->node(made.object).setBypassed(false);
                        }
                    }
                    if (made.net == nullptr) {
                        tally_.add("textpath");
                        continue;
                    }
                    startAlong(follower, made);
                }
                followers_.clear();
            }

            void startAlong(const Follower& follower, const Made& made) {
                const XmlNode& path = *follower.path.node;
                jitnodes::Node& text = follower.net->node(follower.text);
                textpaths::follow(*follower.net, follower.text, *made.net, made.object);
                if (ownProperty(path, "side") == "right") {
                    text.setFloat("reverse", 1.0f);
                }
                const std::optional<TextBend> bend = textpaths::bendOf(*follower.net, follower.text, 0.0, 0.0);
                if (!bend) {
                    return;
                }
                const double length = bend->curve.length();
                const std::string start = ownProperty(path, "startOffset");
                double offset = 0.0;
                if (!start.empty() && start.back() == '%') {
                    offset = number(&start, 0.0) * length;
                } else if (svg::lengthInFont(start, follower.size, offset)) {
                    offset = toPoints(offset);
                }
                text.setFloat("pathOffset", float((offset + toPoints(follower.along)) / length * 100.0));
            }

            static bool sameMatrix(const Matrix2D& a, const Matrix2D& b) {
                const auto same = [](double x, double y, double tolerance) { return std::fabs(x - y) < tolerance; };
                return same(a.a, b.a, 1e-6) && same(a.b, b.b, 1e-6) && same(a.c, b.c, 1e-6) && same(a.d, b.d, 1e-6) && same(a.e, b.e, 1e-3) &&
                       same(a.f, b.f, 1e-3);
            }

            SketchDocument& document_;
            std::string folder_;
            TaskProgress& progress_;
            Tally tally_;
            std::map<std::string, const XmlNode*> byId_;
            std::size_t elements_ = 0;
            std::size_t seen_ = 0;
            Matrix2D root_;
            std::optional<Matrix2D> units_;   // root_ when it only scales evenly and moves: converted into the numbers, not on the layers
            Matrix2D unitsInverse_;
            double viewportWidth_ = 816.0;
            double viewportHeight_ = 1056.0;
            NodeId rootMerge_ = jitnodes::invalidNodeId;
            std::map<std::pair<Network*, NodeId>, std::vector<NodeId>> wires_;
            std::vector<Symbol> symbols_;
            std::multimap<const XmlNode*, std::size_t> symbolsOf_;   // indices in symbols_, by what they show
            std::set<std::string> symbolLabels_;
            std::multimap<const XmlNode*, Made> made_;   // the shapes, by their elements; one shown by <use>s may be made more than once
            std::vector<std::unique_ptr<XmlNode>> curves_;
            std::vector<Follower> followers_;
        };

    }

    bool SvgFormat::recognises(std::string_view head) const {
        return head.find("<svg") != std::string_view::npos || head.find(":svg") != std::string_view::npos;
    }

    IoResult SvgFormat::read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) {
        return SvgReader(document, options.folder(), progress).read(data);
    }

}
