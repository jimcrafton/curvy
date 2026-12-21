#include "curvy/io/svg/svgformat.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/svg/svgsyntax.h"
#include "curvy/io/svg/svgxml.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>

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
                    {"text", "text element", "text elements", "skipped (curvy has no text yet)"},
                    {"image", "image", "images", "skipped"},
                    {"gradient", "gradient", "gradients", "drawn as a flat average colour"},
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

        Style styleFor(const XmlNode& node, const Style& inherited) {
            static const char* const keys[] = {"fill", "fill-rule", "fill-opacity", "stroke", "stroke-width", "stroke-opacity", "stroke-linecap",
                                               "stroke-linejoin", "stroke-dasharray", "opacity", "display", "visibility", "mix-blend-mode",
                                               "color", "marker", "marker-start", "marker-mid", "marker-end", "clip-path", "mask", "filter"};
            static const char* const notInherited[] = {"opacity", "display", "mix-blend-mode", "clip-path", "mask", "filter"};
            Style style = inherited;
            for (const char* key : notInherited) {
                style.props.erase(key);
            }
            for (const char* key : keys) {
                if (const std::string* value = node.attr(key)) {
                    style.props[key] = svg::trim(*value);
                }
            }
            for (const auto& [key, value] : declarations(node)) {
                style.props[key] = value;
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

        // A viewport `width` x `height` showing its viewBox, placed by preserveAspectRatio (xMidYMid meet by default). Identity without a
        // usable viewBox.
        Matrix2D viewportMatrix(const XmlNode& node, double width, double height) {
            const std::string* box = node.attr("viewBox");
            if (box == nullptr) {
                return Matrix2D();
            }
            const std::vector<double> v = svg::numberList(*box);
            if (v.size() != 4 || !(v[2] > 0.0) || !(v[3] > 0.0) || !(width > 0.0) || !(height > 0.0)) {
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
            double sx = width / v[2], sy = height / v[3];
            if (align != "none") {
                const double s = slice ? (std::max)(sx, sy) : (std::min)(sx, sy);
                sx = s;
                sy = s;
            }
            const double slackX = width - v[2] * sx, slackY = height - v[3] * sy;
            double fx = 0.0, fy = 0.0;
            if (align != "none") {
                fx = align.find("xMin") == 0 ? 0.0 : (align.find("xMax") == 0 ? 1.0 : 0.5);
                fy = align.find("YMin") != std::string::npos ? 0.0 : (align.find("YMax") != std::string::npos ? 1.0 : 0.5);
            }
            return Matrix2D{sx, 0.0, 0.0, sy, slackX * fx - v[0] * sx, slackY * fy - v[1] * sy};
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

        // The average colour of a gradient's stops over its length (stops from the gradient it refers to when it has none of its own).
        std::optional<newui::Color> averageOfStops(const XmlNode& gradient, const std::map<std::string, const XmlNode*>& byId, int depth) {
            struct Stop {
                double offset;
                newui::Color color;
            };
            std::vector<Stop> stops;
            for (const auto& child : gradient.children) {
                if (child->name != "stop") {
                    continue;
                }
                const std::string offsetText = ownProperty(*child, "offset");
                double offset = std::clamp(number(&offsetText, 0.0), 0.0, 1.0);
                if (!stops.empty()) {
                    offset = (std::max)(offset, stops.back().offset);
                }
                const std::string colorText = ownProperty(*child, "stop-color");
                newui::Color color = svg::parseColor(colorText).value_or(newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
                const std::string opacityText = ownProperty(*child, "stop-opacity");
                color.a *= float(unitNumber(opacityText.empty() ? nullptr : &opacityText, 1.0));
                stops.push_back(Stop{offset, color});
            }
            if (stops.empty()) {
                const std::string* href = hrefOf(gradient);
                if (href != nullptr && href->size() > 1 && (*href)[0] == '#' && depth < 8) {
                    const auto found = byId.find(href->substr(1));
                    if (found != byId.end()) {
                        return averageOfStops(*found->second, byId, depth + 1);
                    }
                }
                return std::nullopt;
            }
            double sum[4] = {0.0, 0.0, 0.0, 0.0};
            const auto add = [&sum](const newui::Color& c, double weight) {
                sum[0] += c.r * weight;
                sum[1] += c.g * weight;
                sum[2] += c.b * weight;
                sum[3] += c.a * weight;
            };
            add(stops.front().color, stops.front().offset);
            for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
                const double width = stops[i + 1].offset - stops[i].offset;
                add(stops[i].color, width / 2.0);
                add(stops[i + 1].color, width / 2.0);
            }
            add(stops.back().color, 1.0 - stops.back().offset);
            return newui::Color(float(sum[0]), float(sum[1]), float(sum[2]), float(sum[3]));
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
            SvgReader(SketchDocument& document, TaskProgress& progress) : document_(document), progress_(progress) {}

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
                    wireAll();
                } catch (...) {
                    document_.restoreGraph(before);
                    throw;
                }
                document_.commitGraphEdit(before, "Import SVG");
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
                static const std::set<std::string> texts = {"text", "tspan", "textPath", "flowRoot"};
                const std::string& name = node.name;
                if (definitions.count(name) != 0) {
                    return;
                }
                if (texts.count(name) != 0) {
                    tally_.add("text");
                    return;
                }
                if (name == "image") {
                    tally_.add("image");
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
                tally_.add("unknown");
            }

            // <use>: what it names, placed at (x, y) under the use's transform; a <symbol> or <svg> in a viewport of the use's size.
            void readUse(const XmlNode& node, Target& target, const Style& style, const Matrix2D& own) {
                const std::string* href = hrefOf(node);
                const auto found = href != nullptr && href->size() > 1 && (*href)[0] == '#' ? byId_.find(href->substr(1)) : byId_.end();
                if (found == byId_.end() || useDepth_ >= 16) {
                    tally_.add("use");
                    return;
                }
                const XmlNode& shown = *found->second;
                double x = 0.0, y = 0.0;
                svg::parseLength(ownProperty(node, "x"), x, viewportWidth_);
                svg::parseLength(ownProperty(node, "y"), y, viewportHeight_);
                const Matrix2D at = Matrix2D::translation(x, y).then(own);
                ++useDepth_;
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
                    const Style inner = styleFor(shown, style);
                    noteOwnEffects(style);
                    if (std::optional<Target> group = addContainer(target, node, groupTag, viewportMatrix(shown, w, h).then(at), inner)) {
                        readChildren(shown, *group, inner);
                    }
                } else {
                    noteOwnEffects(style);
                    readElement(shown, target, style, at);
                }
                --useDepth_;
            }

            // A paint ("none", a colour, currentColor, url(#gradient) with an optional fallback); nothing for none.
            std::optional<newui::Color> paintOf(const Style& style, const char* property, const char* opacityProperty, bool fillByDefault) {
                const std::string* value = style.get(property);
                std::optional<newui::Color> color;
                if (value == nullptr) {
                    if (fillByDefault) {
                        color = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
                    }
                } else if (*value == "none" || value->empty()) {
                    return std::nullopt;
                } else if (*value == "currentColor") {
                    const std::string* current = style.get("color");
                    color = current != nullptr ? svg::parseColor(*current) : std::nullopt;
                    if (!color) {
                        color = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
                    }
                } else if (value->compare(0, 4, "url(") == 0) {
                    const auto found = byId_.find(urlId(*value));
                    const std::size_t close = value->find(')');
                    const std::string fallback = close == std::string::npos ? std::string() : svg::trim(value->substr(close + 1));
                    if (found != byId_.end() && (found->second->name == "linearGradient" || found->second->name == "radialGradient")) {
                        tally_.add("gradient");
                        color = averageOfStops(*found->second, byId_, 0);
                    } else {
                        if (found != byId_.end() && found->second->name == "pattern") {
                            tally_.add("pattern");
                        }
                        if (!fallback.empty() && fallback != "none") {
                            color = svg::parseColor(fallback);
                        }
                    }
                } else {
                    color = svg::parseColor(*value);
                    if (!color) {
                        tally_.add("colour");
                    }
                }
                if (color) {
                    color->a *= float(unitNumber(style.get(opacityProperty), 1.0));
                }
                return color;
            }

            struct ShapeSpec {
                std::string type;                      // a generator; empty for a path
                std::map<std::string, float> params;
                std::vector<svg::Subpath> subpaths;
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
                    rx = std::clamp(rx, 0.0, w / 2.0);
                    ry = std::clamp(ry, 0.0, h / 2.0);
                    if (std::fabs(rx - ry) > 1e-9) {
                        BLPath path;
                        path.add_round_rect(BLRoundRect(x, y, w, h, rx, ry));
                        spec.subpaths = svg::subpathsOf(path);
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
                    spec.type = "ellipse";
                    spec.params = {{"cx", float(cx)}, {"cy", float(cy)}, {"rx", float(rx)}, {"ry", float(ry)}};
                    return spec;
                }
                if (name == "line") {
                    spec.type = "line";
                    spec.params = {{"x1", float(length(node, "x1", viewportWidth_))}, {"y1", float(length(node, "y1", viewportHeight_))},
                                   {"x2", float(length(node, "x2", viewportWidth_))}, {"y2", float(length(node, "y2", viewportHeight_))}};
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
                spec.subpaths = svg::subpathsOf(path);
                if (spec.subpaths.empty()) {
                    return std::nullopt;
                }
                return spec;
            }

            static jitnodes::GeometryHandle geometryOf(const std::vector<svg::Subpath>& subpaths, const std::string& key) {
                auto geometry = std::make_shared<jitnodes::Geometry>();
                std::size_t total = 0;
                for (const svg::Subpath& subpath : subpaths) {
                    total += subpath.points.size();
                }
                geometry->resizePoints(total);
                float* x = geometry->x();
                float* y = geometry->y();
                std::uint32_t start = 0;
                for (const svg::Subpath& subpath : subpaths) {
                    for (std::size_t i = 0; i < subpath.points.size(); ++i) {
                        x[start + i] = float(subpath.points[i].x);
                        y[start + i] = float(subpath.points[i].y);
                    }
                    jitnodes::Primitive prim;
                    prim.start = start;
                    prim.count = std::uint32_t(subpath.points.size());
                    prim.closed = subpath.closed;
                    prim.kind = subpath.cubic ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline;
                    geometry->addShapePrimitive(prim, key);
                    start += prim.count;
                }
                return geometry;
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

            void readShape(const XmlNode& node, Target& target, const Style& style, const Matrix2D& own) {
                const std::optional<ShapeSpec> spec = specOf(node);
                if (!spec) {
                    return;
                }
                jitnodes::TransformValues values;
                if (!jitnodes::decomposeTransform(objectMatrix(own), 0.0, 0.0, 0.0, values)) {
                    tally_.add("flat");
                    return;
                }
                Target& into = open(target);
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
                    std::vector<svg::Subpath> subpaths = spec->subpaths;
                    for (svg::Subpath& subpath : subpaths) {
                        for (BLPoint& point : subpath.points) {
                            point = toPoints(point.x, point.y);
                        }
                    }
                    first = net.addNode("geometry", objecttree::geometryNameOf(holder));
                    net.node(first).setGeometryParam("geometry", geometryOf(subpaths, net.keyPrefix() + net.node(first).uidText()));
                }

                SketchDocument::PathLook look;
                const std::optional<newui::Color> fill = node.name == "line" ? std::nullopt : paintOf(style, "fill", "fill-opacity", true);
                look.hasFill = fill.has_value();
                if (fill) {
                    look.fill = *fill;
                }
                const std::optional<newui::Color> stroke = paintOf(style, "stroke", "stroke-opacity", false);
                double strokeWidth = 1.0;
                if (const std::string* width = style.get("stroke-width")) {
                    if (!svg::parseLength(*width, strokeWidth, std::hypot(viewportWidth_, viewportHeight_) / std::sqrt(2.0))) {
                        strokeWidth = 1.0;
                    }
                }
                look.hasStroke = stroke.has_value() && strokeWidth > 0.0;
                if (look.hasStroke) {
                    look.stroke = *stroke;
                    look.strokeWidth = float(strokeWidth * uniformScale(own.then(into.ctm)));
                    if (style.given("stroke-dasharray")) {
                        tally_.add("dash");
                    }
                    const std::string* cap = style.get("stroke-linecap");
                    const std::string* join = style.get("stroke-linejoin");
                    if ((cap != nullptr && *cap != "butt") || (join != nullptr && *join != "miter")) {
                        tally_.add("capjoin");
                    }
                }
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
            }

            SketchDocument& document_;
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
            int useDepth_ = 0;
        };

    }

    bool SvgFormat::recognises(std::string_view head) const {
        return head.find("<svg") != std::string_view::npos || head.find(":svg") != std::string_view::npos;
    }

    IoResult SvgFormat::read(std::string_view data, SketchDocument& document, const FormatOptions&, TaskProgress& progress) {
        return SvgReader(document, progress).read(data);
    }

}
