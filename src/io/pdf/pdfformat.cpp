#include "curvy/io/pdf/pdfformat.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/artboardnode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/pathgeometry.h"
#include "curvy/io/pdf/pdfcolor.h"
#include "curvy/io/pdf/pdffont.h"
#include "curvy/io/pdf/pdfobjects.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>

namespace curvy {

    namespace {

        using jitnodes::Matrix2D;
        using jitnodes::Network;
        using jitnodes::NodeId;
        using pdf::Object;

        constexpr std::size_t kMaxPages = 500;
        constexpr double kPageGap = 40.0;   // between the pages, in points
        constexpr std::size_t kMaxOperations = 20000000;
        constexpr int kMaxFormDepth = 12;

        // What was approximated or left out, counted per kind and reported as one warning line each (in this order).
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
                };
                static const Line lines[] = {
                    {"pages", "page after the first 500 left out", "pages after the first 500 left out"},
                    {"hidden", "layer the file hides, drawn as if shown", "layers the file hides, drawn as if shown"},
                    {"font", "run of text in a font the file does not embed, left out", "runs of text in fonts the file does not embed, left out"},
                    {"type3", "run of text in a Type 3 font, left out", "runs of text in Type 3 fonts, left out"},
                    {"glyph", "character missing from its embedded font", "characters missing from their embedded fonts"},
                    {"image", "image left out", "images left out"},
                    {"gradient", "gradient drawn as a flat average colour", "gradients drawn as a flat average colour"},
                    {"mesh", "gradient of a kind curvy cannot read, left out", "gradients of a kind curvy cannot read, left out"},
                    {"pattern", "tiling pattern left out", "tiling patterns left out"},
                    {"dash", "dashed stroke drawn solid", "dashed strokes drawn solid"},
                    {"capjoin", "stroke with round or square caps or joins drawn with butt caps and miter joins",
                     "strokes with round or square caps or joins drawn with butt caps and miter joins"},
                    {"clip", "shape cut by a clip path, drawn whole", "shapes cut by a clip path, drawn whole"},
                    {"textclip", "run of text used as a clip path, which cuts nothing", "runs of text used as a clip path, which cut nothing"},
                    {"mask", "soft mask dropped", "soft masks dropped"},
                    {"blend", "blend mode curvy does not have, drawn as Normal", "blend modes curvy does not have, drawn as Normal"},
                    {"outside", "shape outside its page left out", "shapes outside their page left out"},
                    {"stream", "part of the drawing that could not be decoded, left out", "parts of the drawing that could not be decoded, left out"},
                };
                std::vector<std::string> out;
                for (const Line& line : lines) {
                    const auto found = counts_.find(line.kind);
                    if (found != counts_.end()) {
                        out.push_back(std::to_string(found->second) + " " + (found->second == 1 ? line.one : line.many));
                    }
                }
                return out;
            }

        private:
            std::map<std::string, std::size_t> counts_;
        };

        // An operator name (at most four characters) as one number, so execute() can switch on it; 0 for a longer one, which none is.
        constexpr std::uint32_t opcode(std::string_view name) {
            std::uint32_t code = 0;
            for (const char c : name) {
                code = (code << 8) | std::uint8_t(c);
            }
            return name.size() > 4 ? 0u : code;
        }

        struct Page {
            BLBox box{0.0, 0.0, 612.0, 792.0};
            int rotate = 0;
            const Object* resources = nullptr;
            std::vector<Object> contents;   // references
            int number = 0;

            bool turned() const { return rotate == 90 || rotate == 270; }
            double width() const { return (std::max)(1.0, turned() ? box.y1 - box.y0 : box.x1 - box.x0); }
            double height() const { return (std::max)(1.0, turned() ? box.x1 - box.x0 : box.y1 - box.y0); }

            // From the page's space (y up) to the document's (y down, the page's upper left corner at 0, 0).
            Matrix2D toDocument() const {
                switch (rotate) {
                    case 90:
                        return Matrix2D{0.0, 1.0, 1.0, 0.0, -box.y0, -box.x0};
                    case 180:
                        return Matrix2D{-1.0, 0.0, 0.0, 1.0, box.x1, -box.y0};
                    case 270:
                        return Matrix2D{0.0, -1.0, -1.0, 0.0, box.y1, box.x1};
                    default:
                        return Matrix2D{1.0, 0.0, 0.0, -1.0, -box.x0, box.y1};
                }
            }
        };

        void collectPages(const pdf::File& file, const Object& node, Page inherited, std::vector<Page>& pages, std::set<const Object*>& seen, int depth) {
            const Object& entry = file.resolve(node);
            if (entry.type != Object::Dict || depth > 40 || !seen.insert(&entry).second) {
                return;
            }
            const Object& resources = file.get(entry, "Resources");
            if (resources.type == Object::Dict) {
                inherited.resources = &resources;
            }
            const Object& crop = file.get(entry, "CropBox");
            const Object& box = crop.a.size() >= 4 ? crop : file.get(entry, "MediaBox");
            if (box.a.size() >= 4) {
                double v[4];
                for (std::size_t i = 0; i < 4; ++i) {
                    v[i] = pdf::numberOf(&file.resolve(box.a[i]), 0.0);
                }
                if (v[0] != v[2] && v[1] != v[3]) {
                    inherited.box = BLBox((std::min)(v[0], v[2]), (std::min)(v[1], v[3]), (std::max)(v[0], v[2]), (std::max)(v[1], v[3]));
                }
            }
            const Object& rotate = file.get(entry, "Rotate");
            if (rotate.isNum()) {
                inherited.rotate = int(std::fmod(std::fmod(rotate.n, 360.0) + 360.0, 360.0));
            }
            const Object& kids = file.get(entry, "Kids");
            if (kids.type == Object::Arr) {
                for (const Object& kid : kids.a) {
                    collectPages(file, kid, inherited, pages, seen, depth + 1);
                }
                return;
            }
            if (const Object* contents = entry.find("Contents")) {
                const Object& target = file.resolve(*contents);
                if (target.type == Object::Arr) {
                    inherited.contents = target.a;
                } else {
                    inherited.contents.push_back(*contents);
                }
            }
            inherited.number = int(pages.size()) + 1;
            pages.push_back(std::move(inherited));
        }

        std::vector<Page> pagesOf(const pdf::File& file) {
            std::vector<Page> pages;
            std::set<const Object*> seen;
            collectPages(file, file.get(file.trailerEntry("Root"), "Pages"), Page(), pages, seen, 0);
            const auto ofType = [&](const char* name) {
                std::vector<const Object*> found;
                for (const auto& [number, object] : file.objects()) {
                    if (file.get(object, "Type").isName(name)) {
                        found.push_back(&object);
                    }
                }
                return found;
            };
            if (pages.empty()) {   // a damaged trailer: the catalog itself, else every page object
                for (const Object* catalog : ofType("Catalog")) {
                    collectPages(file, file.get(*catalog, "Pages"), Page(), pages, seen, 0);
                }
            }
            if (pages.empty()) {
                for (const Object* page : ofType("Page")) {
                    collectPages(file, *page, Page(), pages, seen, 0);
                }
            }
            return pages;
        }

        std::string trimmed(const std::string& text) {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            const std::size_t last = text.find_last_not_of(" \t\r\n");
            return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
        }

        std::vector<std::string> split(const std::string& text, const char* separators) {
            std::vector<std::string> parts;
            std::size_t at = 0;
            while (at <= text.size()) {
                const std::size_t end = (std::min)(text.find_first_of(separators, at), text.size());
                const std::string part = trimmed(text.substr(at, end - at));
                if (!part.empty()) {
                    parts.push_back(part);
                }
                at = end + 1;
            }
            return parts;
        }

        DocumentMetadata metadataOf(const pdf::File& file) {
            const Object& info = file.trailerEntry("Info");
            const auto text = [&](const char* key) { return trimmed(pdf::textOf(file.get(info, key).s)); };
            DocumentMetadata meta;
            meta.title = text("Title");
            meta.description = text("Subject");
            meta.authors = split(text("Author"), ";");
            meta.keywords = split(text("Keywords"), ",;");
            const std::string date = text("CreationDate");   // D:YYYYMMDD...
            if (date.size() >= 10 && date.compare(0, 2, "D:") == 0) {
                const std::string day = date.substr(2, 4) + "-" + date.substr(6, 2) + "-" + date.substr(8, 2);
                meta.created = normalisedFieldValue(MetadataFieldType::Date, day).value_or(std::string());
            }
            return meta;
        }

        BLPath closedSubpaths(const BLPath& source) {
            BLPath closed;
            const BLPathView view = source.view();
            bool opened = false;
            std::size_t i = 0;
            while (i < view.size) {
                const BLPoint* v = view.vertex_data + i;
                const std::uint8_t command = view.command_data[i];
                if (command == BL_PATH_CMD_MOVE) {
                    if (opened) {
                        closed.close();
                    }
                    closed.move_to(v[0]);
                    opened = true;
                } else if (command == BL_PATH_CMD_ON) {
                    closed.line_to(v[0]);
                } else if (command == BL_PATH_CMD_QUAD && i + 1 < view.size) {
                    closed.quad_to(v[0], v[1]);
                    ++i;
                } else if (command == BL_PATH_CMD_CUBIC && i + 2 < view.size) {
                    closed.cubic_to(v[0], v[1], v[2]);
                    i += 2;
                } else if (command == BL_PATH_CMD_CLOSE) {
                    closed.close();
                    opened = false;
                }
                ++i;
            }
            if (opened) {
                closed.close();
            }
            return closed;
        }

        bool contains(const BLBox& outer, const BLBox& inner, double slack) {
            return inner.x0 >= outer.x0 - slack && inner.y0 >= outer.y0 - slack && inner.x1 <= outer.x1 + slack && inner.y1 <= outer.y1 + slack;
        }

        bool apart(const BLBox& a, const BLBox& b) {
            return a.x1 < b.x0 || b.x1 < a.x0 || a.y1 < b.y0 || b.y1 < a.y0;
        }

        BLBox overlap(const BLBox& a, const BLBox& b) {
            return BLBox((std::max)(a.x0, b.x0), (std::max)(a.y0, b.y0), (std::min)(a.x1, b.x1), (std::min)(a.y1, b.y1));
        }

        bool boxOf(const BLPath& path, BLBox& box) {
            return path.get_bounding_box(&box) == BL_SUCCESS && std::isfinite(box.x0) && std::isfinite(box.y0) && std::isfinite(box.x1) && std::isfinite(box.y1);
        }

        // True when every point of `path` is on its bounding box: an upright rectangle.
        bool isRectangle(const BLPath& path, const BLBox& box) {
            const BLPathView view = path.view();
            std::size_t moves = 0;
            for (std::size_t i = 0; i < view.size; ++i) {
                const std::uint8_t command = view.command_data[i];
                if (command == BL_PATH_CMD_CLOSE) {
                    continue;
                }
                const BLPoint& v = view.vertex_data[i];
                const bool onX = std::fabs(v.x - box.x0) < 0.01 || std::fabs(v.x - box.x1) < 0.01;
                const bool onY = std::fabs(v.y - box.y0) < 0.01 || std::fabs(v.y - box.y1) < 0.01;
                moves += command == BL_PATH_CMD_MOVE ? 1 : 0;
                if (command > BL_PATH_CMD_ON || !onX || !onY || moves > 1) {
                    return false;
                }
            }
            return true;
        }

        // A layer or group objects go into. A group is made when the first object does.
        struct Container {
            std::shared_ptr<Container> parent;
            double opacity = 1.0;
            std::size_t blend = 0;
            Network* net = nullptr;
            NodeId merge = jitnodes::invalidNodeId;
        };

        struct Paint {
            pdf::ColorSpace space;
            newui::Color color{0.0f, 0.0f, 0.0f, 1.0f};
            const Object* pattern = nullptr;
        };

        struct State {
            Matrix2D ctm;
            std::shared_ptr<Container> container;
            Paint fill;
            Paint stroke;
            double fillAlpha = 1.0;
            double strokeAlpha = 1.0;
            std::size_t blend = 0;
            double lineWidth = 1.0;
            int cap = 0;
            int join = 0;
            bool dashed = false;
            bool clipped = false;
            bool clipIsBox = true;      // the clip is exactly clipBox; else clipPath, within clipBox
            BLBox clipBox{0.0, 0.0, 0.0, 0.0};
            BLPath clipPath;
            pdf::Font* font = nullptr;
            double fontSize = 0.0;
            double charSpace = 0.0;
            double wordSpace = 0.0;
            double horizontalScale = 1.0;
            double leading = 0.0;
            double rise = 0.0;
            int render = 0;
        };

        // One PDF import: what it needs while reading, made per call.
        class PdfReader {
        public:
            PdfReader(SketchDocument& document, TaskProgress& progress) : document_(document), progress_(progress), colors_(file_) {}

            IoResult read(std::string_view data, std::vector<int> chosen) {
                IoResult result;
                progress_.set(0.0f);
                if (!file_.load(std::string(data), progress_)) {
                    result.problem = file_.problem().empty() ? "not a PDF file curvy can read (it holds no objects)" : file_.problem();
                    return result;
                }
                std::vector<Page> pages = pagesOf(file_);
                if (pages.empty()) {
                    result.problem = "not a PDF file curvy can read (it has no pages)";
                    return result;
                }
                if (!chosen.empty()) {
                    const std::size_t count = pages.size();
                    pages.erase(std::remove_if(pages.begin(), pages.end(),
                                               [&](const Page& page) { return std::find(chosen.begin(), chosen.end(), page.number) == chosen.end(); }),
                                pages.end());
                    if (pages.empty()) {
                        result.problem = "it has none of the chosen pages (it has " + std::to_string(count) + (count == 1 ? " page)" : " pages)");
                        return result;
                    }
                }
                if (pages.size() > kMaxPages) {
                    tally_.add("pages", pages.size() - kMaxPages);
                    pages.resize(kMaxPages);
                }
                tally_.add("hidden", file_.get(file_.get(file_.get(file_.trailerEntry("Root"), "OCProperties"), "D"), "OFF").a.size());
                progress_.check();
                progress_.set(0.1f);

                const jitnodes::GraphSnapshot before = document_.snapshotGraph();
                try {
                    const NodeId rootMerge = objecttree::ensureRootMerge(document_.network());
                    double left = 0.0;
                    for (std::size_t i = 0; i < pages.size(); ++i) {
                        progressStart_ = 0.1 + 0.85 * double(i) / double(pages.size());
                        progressShare_ = 0.85 / double(pages.size());
                        readPage(pages[i], left, rootMerge);
                        left += pages[i].width() + kPageGap;
                    }
                    wireAll();
                    makeArtboards(pages);
                } catch (...) {
                    document_.restoreGraph(before);
                    throw;
                }
                document_.commitGraphEdit(before, "Import PDF");
                document_.installMetadata(metadataOf(file_));
                document_.undoStack().clear();
                progress_.set(1.0f);
                result.ok = true;
                result.warnings = tally_.warnings();
                return result;
            }

        private:
            // ---- what is made in the document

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

            static std::string labelOf(const Page& page) { return "Page " + std::to_string(page.number); }

            // An artboard per page, where readPage put its artwork; the document's own artboard is the first page's.
            void makeArtboards(const std::vector<Page>& pages) {
                Network& root = document_.network();
                const std::vector<NodeId> own = artboards::idsOf(root);
                double left = 0.0;
                for (std::size_t i = 0; i < pages.size(); ++i) {
                    const BLRect rect(left, 0.0, pages[i].width(), pages[i].height());
                    NodeId id = own.empty() ? jitnodes::invalidNodeId : own.front();
                    if (i == 0 && id != jitnodes::invalidNodeId) {
                        jitnodes::Node& artboard = root.node(id);
                        artboard.setFloat("x", float(rect.x));
                        artboard.setFloat("y", float(rect.y));
                        artboard.setFloat("width", float(rect.w));
                        artboard.setFloat("height", float(rect.h));
                        artboards::setLabel(root, id, labelOf(pages[i]));
                    } else {
                        id = artboards::add(root, rect, newui::Color(1.0f, 1.0f, 1.0f, 1.0f), labelOf(pages[i]));
                    }
                    root.renameNode(id, root.uniqueName("Artboard_" + std::to_string(i + 1)));   // the layers are the nodes Page_N
                    left += rect.w + kPageGap;
                }
            }

            static void setLabel(ObjectNode& object, const std::string& label) {
                if (!label.empty() && label != object.name()) {
                    object.addTag(std::string(labelTagKey) + ":" + label);
                }
            }

            // `left` is where the page's left edge goes in the document.
            void readPage(const Page& page, double left, NodeId rootMerge) {
                progress_.check();
                Network& root = document_.network();
                const std::string label = labelOf(page);
                const NodeId id = objecttree::makeObject(root, layerTag, identifierOf(label));
                queueWire(root, rootMerge, id);
                ObjectNode& layer = *objecttree::asContainer(root.node(id));
                setLabel(layer, label);

                std::string content;
                for (const Object& ref : page.contents) {
                    std::string part, rest;
                    if (file_.streamOf(ref, part, rest) && rest.empty()) {
                        content += part;
                        content += '\n';
                    } else {
                        tally_.add("stream");
                    }
                }
                state_ = State();
                state_.ctm = page.toDocument();
                state_.ctm.e += left;
                state_.container = std::make_shared<Container>();
                state_.container->net = &layer.network();
                state_.container->merge = layer.mergeId();
                stack_.clear();
                path_.reset();
                pendingClip_ = false;
                pageBox_ = BLBox(left, 0.0, left + page.width(), page.height());
                run(content, page.resources != nullptr ? *page.resources : nothing_);
            }

            Container& open(Container& container) {
                if (container.net == nullptr) {
                    Container& parent = open(*container.parent);
                    const NodeId id = objecttree::makeObject(*parent.net, groupTag, "");
                    queueWire(*parent.net, parent.merge, id);
                    ObjectNode& group = *objecttree::asContainer(parent.net->node(id));
                    if (container.opacity < 1.0) {
                        group.setFloat("opacity", float(container.opacity));
                    }
                    if (container.blend != 0) {
                        group.setFloat("blend", float(container.blend));
                    }
                    container.net = &group.network();
                    container.merge = group.mergeId();
                }
                return container;
            }

            // Whether any of `path` (its stroke reaching `reach` further) shows; counts one that a clip path would cut.
            bool visible(const BLPath& path, double reach) {
                BLBox box;
                if (!boxOf(path, box)) {
                    return false;
                }
                box = BLBox(box.x0 - reach, box.y0 - reach, box.x1 + reach, box.y1 + reach);
                if (apart(box, pageBox_)) {
                    tally_.add("outside");
                    return false;
                }
                if (state_.clipped) {
                    if (apart(box, state_.clipBox)) {
                        return false;
                    }
                    if (!state_.clipIsBox || !contains(state_.clipBox, overlap(box, pageBox_), 0.5)) {
                        tally_.add("clip");
                    }
                }
                return true;
            }

            void addPath(const BLPath& path, const std::optional<newui::Color>& fill, const std::optional<newui::Color>& stroke, bool evenOdd,
                         const std::string& label) {
                SketchDocument::PathLook look;
                look.hasFill = fill.has_value();
                look.fill = fill.value_or(look.fill);
                look.hasStroke = stroke.has_value();
                look.stroke = stroke.value_or(look.stroke);
                look.strokeWidth = float((std::max)(0.05, state_.lineWidth * std::sqrt(std::fabs(state_.ctm.determinant()))));
                if ((!look.hasFill && !look.hasStroke) || !visible(path, look.hasStroke ? look.strokeWidth / 2.0 : 0.0)) {
                    return;
                }
                const std::vector<Subpath> subpaths = subpathsOf(path);
                if (subpaths.empty()) {
                    return;
                }
                if (look.hasStroke) {
                    tally_.add("dash", state_.dashed ? 1 : 0);
                    tally_.add("capjoin", state_.cap != 0 || state_.join != 0 ? 1 : 0);
                }
                Container& into = open(*state_.container);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, label.empty() ? std::string("path") : identifierOf(label).substr(0, 40));
                queueWire(*into.net, into.merge, holder.id());
                setLabel(holder, label);
                if (state_.blend != 0) {
                    holder.setFloat("blend", float(state_.blend));
                }
                Network& net = holder.network();
                const NodeId first = net.addNode("geometry", objecttree::geometryNameOf(holder));
                net.node(first).setGeometryParam("geometry", geometryOf(subpaths, net.keyPrefix() + net.node(first).uidText()));
                const NodeId last = SketchDocument::appendLook(net, first, look);
                if (evenOdd) {
                    for (const NodeId id : net.nodeIds()) {
                        if (net.node(id).typeName() == fillNodeType) {
                            net.node(id).setFloat("evenOdd", 1.0f);
                        }
                    }
                }
                net.setDisplayNode(last);
            }

            // ---- paints

            std::optional<newui::Color> colorFor(const Paint& paint, double alpha) {
                newui::Color color = paint.color;
                if (paint.space.kind == pdf::ColorSpace::Pattern) {
                    if (paint.pattern == nullptr) {
                        return std::nullopt;
                    }
                    if (pdf::numberOf(&file_.get(*paint.pattern, "PatternType"), 0.0) != 2.0) {
                        tally_.add("pattern");
                        return std::nullopt;
                    }
                    const std::optional<newui::Color> average = gradientColor(file_.get(*paint.pattern, "Shading"));
                    if (!average) {
                        return std::nullopt;
                    }
                    color = *average;
                }
                color.a = float(alpha);
                return color;
            }

            std::optional<newui::Color> gradientColor(const Object& shading) {
                const std::optional<newui::Color> average = colors_.averageOf(shading, *resources_);
                tally_.add(average ? "gradient" : "mesh");
                return average;
            }

            void setSpace(Paint& paint, const pdf::ColorSpace& space) {
                paint.space = space;
                paint.pattern = nullptr;
                paint.color = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
            }

            void setColor(Paint& paint, const std::vector<Object>& operands) {
                std::vector<double> components;
                for (const Object& operand : operands) {
                    if (operand.isNum()) {
                        components.push_back(operand.n);
                    } else if (operand.type == Object::Name) {
                        const Object& pattern = file_.get(file_.get(*resources_, "Pattern"), operand.s);
                        paint.pattern = pattern.type == Object::Dict ? &pattern : nullptr;
                    }
                }
                if (paint.space.kind != pdf::ColorSpace::Pattern && !components.empty()) {
                    paint.color = colors_.colorOf(paint.space, components);
                }
            }

            void setDeviceColor(Paint& paint, const char* space, const std::vector<Object>& operands) {
                Object name;
                name.type = Object::Name;
                name.s = space;
                setSpace(paint, colors_.spaceOf(name, *resources_));
                setColor(paint, operands);
            }

            // ---- paths and clips

            BLPoint point(double x, double y) const {
                const auto [px, py] = state_.ctm.apply(x, y);
                return BLPoint(px, py);
            }

            void rectangle(double x, double y, double w, double h) {
                path_.move_to(point(x, y));
                path_.line_to(point(x + w, y));
                path_.line_to(point(x + w, y + h));
                path_.line_to(point(x, y + h));
                path_.close();
            }

            void curveTo(const BLPoint& a, const BLPoint& b, const BLPoint& c) {
                if (path_.is_empty()) {
                    path_.move_to(a);
                }
                path_.cubic_to(a, b, c);
            }

            void paint(bool fill, bool stroke, bool close, bool evenOdd = false) {
                if (!path_.is_empty() && close) {
                    path_.close();
                }
                if (!path_.is_empty() && (fill || stroke)) {
                    const std::optional<newui::Color> fillColor = fill ? colorFor(state_.fill, state_.fillAlpha) : std::nullopt;
                    const std::optional<newui::Color> strokeColor = stroke ? colorFor(state_.stroke, state_.strokeAlpha) : std::nullopt;
                    // A fill closes every subpath; under a stroke they stay as drawn.
                    addPath(stroke ? path_ : closedSubpaths(path_), fillColor, strokeColor, evenOdd, std::string());
                }
                if (pendingClip_) {
                    pendingClip_ = false;
                    clipTo(closedSubpaths(path_));
                }
                path_.reset();
            }

            void clipTo(const BLPath& path) {
                BLBox box;
                if (path.is_empty() || !boxOf(path, box) || !(box.x1 - box.x0 > 1e-6) || !(box.y1 - box.y0 > 1e-6)) {
                    return;
                }
                const bool rectangular = isRectangle(path, box);
                if (rectangular && contains(box, pageBox_, 0.01)) {
                    return;
                }
                state_.clipIsBox = rectangular && (!state_.clipped || state_.clipIsBox);
                state_.clipBox = state_.clipped ? overlap(state_.clipBox, box) : box;
                state_.clipped = true;
                if (!rectangular) {
                    state_.clipPath = path;
                }
            }

            // The sh operator: the gradient over everything the clip leaves.
            void fillShading(const Object& shading) {
                if (shading.type != Object::Dict) {
                    return;
                }
                BLPath area;
                bool wholeClip = false;
                if (state_.clipped && !state_.clipIsBox) {
                    area = state_.clipPath;
                    wholeClip = true;
                } else {
                    const BLBox box = state_.clipped ? overlap(state_.clipBox, pageBox_) : pageBox_;
                    if (!(box.x1 > box.x0) || !(box.y1 > box.y0)) {
                        return;
                    }
                    area.add_box(box);
                }
                std::optional<newui::Color> color = gradientColor(shading);
                if (!color) {
                    return;
                }
                color->a = float(state_.fillAlpha);
                const bool clipped = state_.clipped;
                state_.clipped = clipped && !wholeClip;   // the area is the clip itself: nothing is left to cut
                addPath(area, color, std::nullopt, false, std::string());
                state_.clipped = clipped;
            }

            // ---- graphics state

            std::size_t blendOf(const Object& mode) {
                const Object& name = mode.a.empty() ? mode : file_.resolve(mode.a[0]);
                if (name.isName("Compatible")) {
                    return 0;
                }
                const std::vector<std::string>& names = blendmodes::names();
                const auto found = std::find(names.begin(), names.end(), name.s);
                if (found == names.end()) {
                    tally_.add("blend");
                    return 0;
                }
                return std::size_t(found - names.begin());
            }

            void setDash(const Object& array) {
                double period = 0.0;
                for (const Object& length : array.a) {
                    period += pdf::numberOf(&file_.resolve(length), 0.0);
                }
                state_.dashed = period > 1e-9;
            }

            void applyState(const Object& dict) {
                const auto number = [&](const char* key, double current) { return pdf::numberOf(&file_.get(dict, key), current); };
                state_.lineWidth = number("LW", state_.lineWidth);
                state_.cap = int(number("LC", state_.cap));
                state_.join = int(number("LJ", state_.join));
                state_.fillAlpha = std::clamp(number("ca", state_.fillAlpha), 0.0, 1.0);
                state_.strokeAlpha = std::clamp(number("CA", state_.strokeAlpha), 0.0, 1.0);
                const Object& blend = file_.get(dict, "BM");
                if (blend.type != Object::Null) {
                    state_.blend = blendOf(blend);
                }
                if (file_.get(dict, "SMask").type == Object::Dict) {
                    tally_.add("mask");
                }
                const Object& dash = file_.get(dict, "D");
                if (!dash.a.empty()) {
                    setDash(file_.resolve(dash.a[0]));
                }
                const Object& font = file_.get(dict, "Font");
                if (font.a.size() >= 2) {
                    state_.font = fontOf(file_.resolve(font.a[0]));
                    state_.fontSize = pdf::numberOf(&file_.resolve(font.a[1]), state_.fontSize);
                }
            }

            // ---- forms and images

            void drawXObject(const Object& reference) {
                const Object& object = file_.resolve(reference);
                const Object& subtype = file_.get(object, "Subtype");
                if (subtype.isName("Image")) {
                    tally_.add("image");
                } else if (subtype.isName("Form") && reference.type == Object::Ref && depth_ < kMaxFormDepth) {
                    drawForm(int(reference.n), reference, object);
                }
            }

            void drawForm(int number, const Object& reference, const Object& form) {
                auto content = forms_.find(number);
                if (content == forms_.end()) {
                    std::string data, rest;
                    if (!file_.streamOf(reference, data, rest) || !rest.empty()) {
                        tally_.add("stream");
                        data.clear();
                    }
                    content = forms_.emplace(number, std::move(data)).first;
                }
                const State savedState = state_;
                const std::vector<State> savedStack = std::move(stack_);
                const BLPath savedPath = path_;
                const Object* const savedResources = resources_;
                const Matrix2D savedText = textMatrix_, savedLine = lineMatrix_;
                stack_.clear();
                path_.reset();

                const std::vector<Object>& m = file_.get(form, "Matrix").a;
                if (m.size() >= 6) {
                    state_.ctm = matrixOf(m).then(state_.ctm);
                }
                const std::vector<Object>& box = file_.get(form, "BBox").a;
                if (box.size() >= 4) {
                    double v[4];
                    for (std::size_t i = 0; i < 4; ++i) {
                        v[i] = pdf::numberOf(&file_.resolve(box[i]), 0.0);
                    }
                    rectangle(v[0], v[1], v[2] - v[0], v[3] - v[1]);
                    clipTo(path_);
                    path_.reset();
                }
                // The opacity and blend mode a transparency group is drawn with are the whole group's; inside they start over.
                if (file_.get(file_.get(form, "Group"), "S").isName("Transparency") && (state_.fillAlpha < 1.0 || state_.blend != 0)) {
                    auto group = std::make_shared<Container>();
                    group->parent = state_.container;
                    group->opacity = state_.fillAlpha;
                    group->blend = state_.blend;
                    state_.container = group;
                    state_.fillAlpha = 1.0;
                    state_.strokeAlpha = 1.0;
                    state_.blend = 0;
                }
                const Object& own = file_.get(form, "Resources");
                ++depth_;
                run(content->second, own.type == Object::Dict ? own : *resources_);
                --depth_;
                resources_ = savedResources;
                textMatrix_ = savedText;
                lineMatrix_ = savedLine;
                path_ = savedPath;
                stack_ = savedStack;
                state_ = savedState;
            }

            Matrix2D matrixOf(const std::vector<Object>& values, std::size_t first = 0) const {
                double v[6];
                for (std::size_t i = 0; i < 6; ++i) {
                    v[i] = pdf::numberOf(&file_.resolve(values[first + i]), 0.0);
                }
                return Matrix2D{v[0], v[1], v[2], v[3], v[4], v[5]};
            }

            // ---- text

            pdf::Font* fontOf(const Object& dict) {
                if (dict.type != Object::Dict) {
                    return nullptr;
                }
                std::unique_ptr<pdf::Font>& font = fonts_[&dict];
                if (!font) {
                    font = std::make_unique<pdf::Font>(file_, dict);
                }
                return font.get();
            }

            void moveText(double x, double y) {
                lineMatrix_ = Matrix2D::translation(x, y).then(lineMatrix_);
                textMatrix_ = lineMatrix_;
            }

            void showLast(const std::vector<Object>& operands) {
                if (!operands.empty()) {
                    showText({operands.back()});
                }
            }

            // One show operation:the glyphs' outlines as one path object, labelled with the text where the font tells it.
            void showText(const std::vector<Object>& items) {
                if (state_.font == nullptr) {
                    return;
                }
                pdf::Font& font = *state_.font;
                const Matrix2D glyphMatrix{state_.fontSize * state_.horizontalScale, 0.0, 0.0, state_.fontSize, 0.0, state_.rise};
                BLPath outlines;
                std::string text;
                bool inked = false;
                std::size_t missing = 0;
                for (const Object& item : items) {
                    if (item.isNum()) {
                        const double gap = -item.n / 1000.0;
                        if (gap > 0.25 && !text.empty() && text.back() != ' ') {
                            text += ' ';   // a kern this wide stands for a space
                        }
                        textMatrix_ = Matrix2D::translation(gap * state_.fontSize * state_.horizontalScale, 0.0).then(textMatrix_);
                        continue;
                    }
                    const std::size_t step = font.wide() ? 2 : 1;
                    for (std::size_t i = 0; i + step <= item.s.size(); i += step) {
                        unsigned code = (unsigned char)item.s[i];
                        if (step == 2) {
                            code = (code << 8) | (unsigned char)item.s[i + 1];
                        }
                        const std::string character = font.character(code);
                        const bool blank = character.empty() ? code == 0 || code == 32 : character.find_first_not_of(" \t\r\n\xC2\xA0") == std::string::npos;
                        inked = inked || !blank;
                        for (const char c : character) {
                            if ((unsigned char)c >= 32) {
                                text += c;
                            }
                        }
                        if (const BLPath* glyph = font.glyph(code)) {
                            const Matrix2D m = glyphMatrix.then(textMatrix_).then(state_.ctm);
                            outlines.add_path(*glyph, BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f));
                        } else if (!blank) {
                            ++missing;
                        }
                        const double spacing = state_.charSpace + (step == 1 && code == 32 ? state_.wordSpace : 0.0);
                        const double advance = (font.width(code) / 1000.0 * state_.fontSize + spacing) * state_.horizontalScale;
                        textMatrix_ = Matrix2D::translation(advance, 0.0).then(textMatrix_);
                    }
                }
                const int mode = state_.render & 3;
                if (state_.render >= 4 && inked) {
                    tally_.add("textclip");
                }
                if (mode == 3 || !inked) {   // invisible text (under a scan) and spaces
                    return;
                }
                if (font.type3() || !font.embedded()) {
                    tally_.add(font.type3() ? "type3" : "font");
                    return;
                }
                tally_.add("glyph", missing);
                if (outlines.is_empty()) {
                    return;
                }
                const std::optional<newui::Color> fill = mode != 1 ? colorFor(state_.fill, state_.fillAlpha) : std::nullopt;
                const std::optional<newui::Color> stroke = mode != 0 ? colorFor(state_.stroke, state_.strokeAlpha) : std::nullopt;
                addPath(closedSubpaths(outlines), fill, stroke, false, trimmed(text));
            }

            // ---- the content stream

            void run(const std::string& content, const Object& resources) {
                resources_ = &resources;
                pdf::Lexer lexer(content);
                std::vector<Object> operands;
                while (!lexer.atEnd()) {
                    Object object = lexer.parse(false);
                    if (object.type != Object::Op) {
                        if (operands.size() < 64) {
                            operands.push_back(std::move(object));
                        }
                        continue;
                    }
                    if (object.s.empty()) {
                        continue;
                    }
                    if (++operations_ > kMaxOperations) {
                        throw std::runtime_error("the drawing is too large (more than 20 million operations)");
                    }
                    if (operations_ % 64 == 0) {
                        progress_.check();
                        if (depth_ == 0) {
                            progress_.set(float(progressStart_ + progressShare_ * double(lexer.pos()) / double(content.size())));
                        }
                    }
                    if (object.s == "BI") {
                        tally_.add("image");
                        if (!skipInlineImage(content, lexer)) {
                            return;
                        }
                    } else {
                        execute(object.s, operands);
                    }
                    operands.clear();
                }
            }

            // Past the "EI" that ends the image's data; false when there is none.
            static bool skipInlineImage(const std::string& content, pdf::Lexer& lexer) {
                std::size_t at = content.find("ID", lexer.pos());
                while (at != std::string::npos) {
                    at = content.find("EI", at + 2);
                    if (at != std::string::npos && pdf::isSpace(content[at - 1]) && (at + 2 >= content.size() || pdf::isSpace(content[at + 2]))) {
                        lexer.seek(at + 2);
                        return true;
                    }
                }
                return false;
            }

            void execute(const std::string& name, const std::vector<Object>& operands) {
                const std::size_t count = operands.size();
                // The operand `back` places before the end (1 is the last).
                const auto number = [&](std::size_t back) { return back <= count ? pdf::numberOf(&operands[count - back], 0.0) : 0.0; };
                const auto named = [&](const char* kind) -> const Object& {
                    return count > 0 ? file_.get(file_.get(*resources_, kind), operands[0].s) : nothing_;
                };
                switch (opcode(name)) {
                    case opcode("q"):
                        if (stack_.size() < 256) {
                            stack_.push_back(state_);
                        }
                        break;
                    case opcode("Q"):
                        if (!stack_.empty()) {
                            state_ = std::move(stack_.back());
                            stack_.pop_back();
                        }
                        break;
                    case opcode("cm"):
                        if (count >= 6) {
                            state_.ctm = matrixOf(operands, count - 6).then(state_.ctm);
                        }
                        break;
                    case opcode("w"):
                        state_.lineWidth = number(1);
                        break;
                    case opcode("J"):
                        state_.cap = int(number(1));
                        break;
                    case opcode("j"):
                        state_.join = int(number(1));
                        break;
                    case opcode("d"):
                        if (count > 0) {
                            setDash(operands[0]);
                        }
                        break;
                    case opcode("gs"):
                        applyState(named("ExtGState"));
                        break;

                    case opcode("m"):
                        if (count >= 2) {
                            path_.move_to(point(number(2), number(1)));
                        }
                        break;
                    case opcode("l"):
                        if (count >= 2) {
                            if (path_.is_empty()) {
                                path_.move_to(point(number(2), number(1)));
                            } else {
                                path_.line_to(point(number(2), number(1)));
                            }
                        }
                        break;
                    case opcode("c"):
                        if (count >= 6) {
                            curveTo(point(number(6), number(5)), point(number(4), number(3)), point(number(2), number(1)));
                        }
                        break;
                    case opcode("v"):
                        if (count >= 4) {
                            BLPoint from = point(number(4), number(3));
                            path_.get_last_vertex(&from);
                            curveTo(from, point(number(4), number(3)), point(number(2), number(1)));
                        }
                        break;
                    case opcode("y"):
                        if (count >= 4) {
                            curveTo(point(number(4), number(3)), point(number(2), number(1)), point(number(2), number(1)));
                        }
                        break;
                    case opcode("h"):
                        if (!path_.is_empty()) {
                            path_.close();
                        }
                        break;
                    case opcode("re"):
                        if (count >= 4) {
                            rectangle(number(4), number(3), number(2), number(1));
                        }
                        break;

                    case opcode("S"):
                        paint(false, true, false);
                        break;
                    case opcode("s"):
                        paint(false, true, true);
                        break;
                    case opcode("f"):
                    case opcode("F"):
                        paint(true, false, false);
                        break;
                    case opcode("f*"):
                        paint(true, false, false, true);
                        break;
                    case opcode("B"):
                        paint(true, true, false);
                        break;
                    case opcode("B*"):
                        paint(true, true, false, true);
                        break;
                    case opcode("b"):
                        paint(true, true, true);
                        break;
                    case opcode("b*"):
                        paint(true, true, true, true);
                        break;
                    case opcode("n"):
                        paint(false, false, false);
                        break;
                    case opcode("W"):
                    case opcode("W*"):
                        pendingClip_ = true;
                        break;
                    case opcode("sh"):
                        fillShading(named("Shading"));
                        break;

                    case opcode("g"):
                        setDeviceColor(state_.fill, "DeviceGray", operands);
                        break;
                    case opcode("rg"):
                        setDeviceColor(state_.fill, "DeviceRGB", operands);
                        break;
                    case opcode("k"):
                        setDeviceColor(state_.fill, "DeviceCMYK", operands);
                        break;
                    case opcode("G"):
                        setDeviceColor(state_.stroke, "DeviceGray", operands);
                        break;
                    case opcode("RG"):
                        setDeviceColor(state_.stroke, "DeviceRGB", operands);
                        break;
                    case opcode("K"):
                        setDeviceColor(state_.stroke, "DeviceCMYK", operands);
                        break;
                    case opcode("cs"):
                        if (count > 0) {
                            setSpace(state_.fill, colors_.spaceOf(operands[0], *resources_));
                        }
                        break;
                    case opcode("CS"):
                        if (count > 0) {
                            setSpace(state_.stroke, colors_.spaceOf(operands[0], *resources_));
                        }
                        break;
                    case opcode("sc"):
                    case opcode("scn"):
                        setColor(state_.fill, operands);
                        break;
                    case opcode("SC"):
                    case opcode("SCN"):
                        setColor(state_.stroke, operands);
                        break;

                    case opcode("Do"):
                        if (count > 0) {
                            if (const Object* reference = file_.get(*resources_, "XObject").find(operands[0].s)) {
                                drawXObject(*reference);
                            }
                        }
                        break;

                    case opcode("BT"):
                        textMatrix_ = Matrix2D();
                        lineMatrix_ = Matrix2D();
                        break;
                    case opcode("Tf"):
                        if (count >= 2) {
                            state_.font = fontOf(file_.get(file_.get(*resources_, "Font"), operands[count - 2].s));
                            state_.fontSize = number(1);
                        }
                        break;
                    case opcode("Tc"):
                        state_.charSpace = number(1);
                        break;
                    case opcode("Tw"):
                        state_.wordSpace = number(1);
                        break;
                    case opcode("Tz"):
                        state_.horizontalScale = number(1) / 100.0;
                        break;
                    case opcode("TL"):
                        state_.leading = number(1);
                        break;
                    case opcode("Ts"):
                        state_.rise = number(1);
                        break;
                    case opcode("Tr"):
                        state_.render = int(number(1));
                        break;
                    case opcode("Td"):
                        moveText(number(2), number(1));
                        break;
                    case opcode("TD"):
                        state_.leading = -number(1);
                        moveText(number(2), number(1));
                        break;
                    case opcode("T*"):
                        moveText(0.0, -state_.leading);
                        break;
                    case opcode("Tm"):
                        if (count >= 6) {
                            lineMatrix_ = matrixOf(operands, count - 6);
                            textMatrix_ = lineMatrix_;
                        }
                        break;
                    case opcode("\""):
                        state_.wordSpace = number(3);
                        state_.charSpace = number(2);
                        moveText(0.0, -state_.leading);
                        showLast(operands);
                        break;
                    case opcode("'"):
                        moveText(0.0, -state_.leading);
                        showLast(operands);
                        break;
                    case opcode("Tj"):
                        showLast(operands);
                        break;
                    case opcode("TJ"):
                        if (count > 0) {
                            showText(operands[count - 1].a);
                        }
                        break;
                    default:   // marked content, and what does not change the drawing
                        break;
                }
            }

            SketchDocument& document_;
            TaskProgress& progress_;
            pdf::File file_;
            pdf::ColorReader colors_;
            Tally tally_;
            const Object nothing_{};
            std::map<const Object*, std::unique_ptr<pdf::Font>> fonts_;   // for the whole file, so a font is read once
            std::map<int, std::string> forms_;                            // decoded form contents
            std::map<std::pair<Network*, NodeId>, std::vector<NodeId>> wires_;

            BLBox pageBox_{0.0, 0.0, 0.0, 0.0};
            State state_;
            std::vector<State> stack_;
            BLPath path_;
            bool pendingClip_ = false;
            Matrix2D textMatrix_;
            Matrix2D lineMatrix_;
            const Object* resources_ = &nothing_;
            int depth_ = 0;
            std::size_t operations_ = 0;
            double progressStart_ = 0.0;
            double progressShare_ = 0.0;
        };

    }

    bool PdfFormat::recognises(std::string_view head) const {
        return head.substr(0, 1024).find("%PDF-") != std::string_view::npos;
    }

    std::vector<FormatOption> PdfFormat::importOptions() const {
        return {FormatOption{"pages", "Pages", "The pages to read, such as 1,3-5. Empty: every page.", std::vector<int>(), {}, {}}};
    }

    std::size_t PdfFormat::pageCount(std::string_view data, TaskProgress& progress) const {
        pdf::File file;
        return recognises(data) && file.load(std::string(data), progress) ? pagesOf(file).size() : 0;
    }

    IoResult PdfFormat::read(std::string_view data, SketchDocument& document, const FormatOptions& options, TaskProgress& progress) {
        if (!recognises(data)) {
            IoResult result;
            result.problem = "not a PDF file (an Illustrator file must be saved with \"Create PDF Compatible File\")";
            return result;
        }
        return PdfReader(document, progress).read(data, options.get<std::vector<int>>("pages", {}));
    }

}
