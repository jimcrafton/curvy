#include "curvy/io/pdf/pdfformat.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/artboardnode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/gradient.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/imageobject.h"
#include "curvy/io/pathgeometry.h"
#include "curvy/io/pdf/pdfcolor.h"
#include "curvy/io/pdf/pdffont.h"
#include "curvy/io/pdf/pdfimage.h"
#include "curvy/io/pdf/pdfobjects.h"
#include "curvy/io/pdf/pdfshading.h"
#include "curvy/io/textobject.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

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
        constexpr double kSpaceGap = 0.2;       // times the size: room for a space between two letters of a line
        constexpr double kWordSlack = 2.0;      // thousandths of the size a word, and a letter in one, may be off before it is kerned
        constexpr double kLetterSlack = 25.0;
        constexpr double kLeastTracking = 5.0;
        constexpr double kSameTracking = 1.0;
        constexpr double kLeastStep = 0.7;      // times the size: from one line of a paragraph to the next
        constexpr double kMostStep = 2.0;
        constexpr double kStepSlack = 0.02;     // times the size: how far lines of one paragraph may be off
        constexpr double kEdgeSlack = 0.05;
        constexpr double kJustifiedSlack = 0.1;
        constexpr double kCoarsePixel = 2.0;    // points: pixels larger than this stay squares when the file wants no interpolation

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
                    {"untold", "run of text whose characters the file does not tell, left out", "runs of text whose characters the file does not tell, left out"},
                    {"substitute", "line of text in a font that is not installed, shown in a substitute",
                     "lines of text in fonts that are not installed, shown in a substitute"},
                    {"kept", "run of text kept as outlines, as its font is not installed or its characters are not told",
                     "runs of text kept as outlines, as their fonts are not installed or their characters are not told"},
                    {"type3", "run of text in a Type 3 font, left out", "runs of text in Type 3 fonts, left out"},
                    {"glyph", "character missing from its embedded font", "characters missing from their embedded fonts"},
                    {"image", "image left out", "images left out"},
                    {"gradient", "gradient between two circles that do not hold each other, drawn nearly the same",
                     "gradients between two circles that do not hold each other, drawn nearly the same"},
                    {"picture", "gradient by a function or a mesh, drawn as a picture", "gradients by a function or a mesh, drawn as pictures"},
                    {"stencil", "stencil picture painted with a gradient, drawn in one colour", "stencil pictures painted with a gradient, drawn in one colour"},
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

        // True when `path` is one upright rectangle: every point on its bounding box, every side along it.
        bool isRectangle(const BLPath& path, const BLBox& box) {
            const BLPathView view = path.view();
            std::size_t moves = 0;
            BLPoint first, last;
            const auto along = [](const BLPoint& a, const BLPoint& b) { return std::fabs(a.x - b.x) < 0.01 || std::fabs(a.y - b.y) < 0.01; };
            for (std::size_t i = 0; i < view.size; ++i) {
                std::uint8_t command = view.command_data[i];
                if (command == BL_PATH_CMD_CLOSE) {
                    continue;
                }
                if (command == BL_PATH_CMD_CUBIC && i + 2 < view.size) {   // a side may be written as a straight curve
                    const BLPoint& end = view.vertex_data[i + 2];
                    for (std::size_t c = i; c < i + 2; ++c) {
                        const BLPoint& p = view.vertex_data[c];
                        if (p.x < (std::min)(last.x, end.x) - 0.01 || p.x > (std::max)(last.x, end.x) + 0.01 || p.y < (std::min)(last.y, end.y) - 0.01 ||
                            p.y > (std::max)(last.y, end.y) + 0.01) {
                            return false;
                        }
                    }
                    i += 2;
                    command = BL_PATH_CMD_ON;
                }
                const BLPoint& v = view.vertex_data[i];
                const bool onX = std::fabs(v.x - box.x0) < 0.01 || std::fabs(v.x - box.x1) < 0.01;
                const bool onY = std::fabs(v.y - box.y0) < 0.01 || std::fabs(v.y - box.y1) < 0.01;
                moves += command == BL_PATH_CMD_MOVE ? 1 : 0;
                if (command > BL_PATH_CMD_ON || !onX || !onY || moves > 1 || (command == BL_PATH_CMD_ON && !along(last, v))) {
                    return false;
                }
                first = command == BL_PATH_CMD_MOVE ? v : first;
                last = v;
            }
            return along(last, first);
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
            Matrix2D base;   // from the space patterns are in to the page
        };

        // What something is painted with: a colour, a gradient (the colour's alpha is then its opacity), or a shading curvy draws as a picture.
        struct Ink {
            newui::Color color{0.0f, 0.0f, 0.0f, 1.0f};
            std::optional<Gradient> gradient;
            pdf::Shading picture;
            pdf::Shading function;   // what a function paint was made of
        };

        // A soft mask that is one gradient and nothing else.
        struct GradientMask {
            const Object* shading = nullptr;
            const Object* resources = nullptr;
            BLMatrix2D toPage = BLMatrix2D::make_identity();
        };

        // The box of a form drawn turned, and the way back from the page into it.
        struct TurnedBox {
            Matrix2D back;
            BLBox box;
        };

        struct State {
            Matrix2D ctm;
            std::shared_ptr<Container> container;
            Paint fill;
            Paint stroke;
            double fillAlpha = 1.0;
            double strokeAlpha = 1.0;
            std::size_t blend = 0;
            std::shared_ptr<const GradientMask> mask;
            double lineWidth = 1.0;
            int cap = 0;
            int join = 0;
            bool dashed = false;
            bool clipped = false;
            bool clipIsBox = true;      // the clip is exactly clipBox; else clipPath, within clipBox
            BLBox clipBox{0.0, 0.0, 0.0, 0.0};
            BLPath clipPath;
            bool clipIsBoxes = true;    // the clip is clipBox and `turned` together
            std::vector<TurnedBox> turned;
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
            PdfReader(SketchDocument& document, TaskProgress& progress, bool liveText, bool paragraphs)
                : document_(document), progress_(progress), colors_(file_), shadings_(file_, colors_), images_(file_), liveText_(liveText), paragraphs_(paragraphs) {}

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
                    double start = 0.1;
                    if (const std::map<int, pdf::ImageSource> used = imagesOf(pages); !used.empty()) {
                        pictures_ = pdf::readImages(file_, used, progress_, 0.1f, 0.4f);
                        start = 0.4;
                    }
                    double left = 0.0;
                    for (std::size_t i = 0; i < pages.size(); ++i) {
                        progressShare_ = (0.95 - start) / double(pages.size());
                        progressStart_ = start + progressShare_ * double(i);
                        readPage(pages[i], left, rootMerge);
                        left += pages[i].width() + kPageGap;
                    }
                    wireAll();
                    makeArtboards(pages);
                } catch (...) {
                    document_.restoreGraph(before);
                    throw;
                }
                document_.graphReplaced();
                document_.snapshotGraph();   // goes along with the graph (adoptImport), so the first edit does not have to make it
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
                patternBase_ = state_.ctm;
                state_.container = std::make_shared<Container>();
                state_.container->net = &layer.network();
                state_.container->merge = layer.mergeId();
                stack_.clear();
                path_.reset();
                pendingClip_ = false;
                pageBox_ = BLBox(left, 0.0, left + page.width(), page.height());
                run(content, page.resources != nullptr ? *page.resources : nothing_);
                finishText();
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
                    if (!state_.clipIsBoxes || !contains(state_.clipBox, overlap(box, pageBox_), 0.5) || !withinTurned(path, reach)) {
                        tally_.add("clip");
                    }
                }
                return true;
            }

            bool withinTurned(const BLPath& path, double reach) const {
                return std::all_of(state_.turned.begin(), state_.turned.end(), [&](const TurnedBox& turned) {
                    const Matrix2D& m = turned.back;
                    BLPath inside = path;
                    inside.transform(BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f));
                    const double scale = std::sqrt(std::fabs(m.a * m.d - m.b * m.c));
                    BLBox box;
                    return !boxOf(inside, box) || contains(turned.box, box, (0.5 - reach) * scale);
                });
            }

            void addPath(const BLPath& path, std::optional<Ink> fill, std::optional<Ink> stroke, bool evenOdd, const std::string& label) {
                finishText();
                if (fill && fill->picture) {
                    addShadingPicture(path, *fill, evenOdd);
                    fill.reset();
                }
                if (stroke && stroke->picture) {
                    BLPath drawn;
                    BLStrokeOptions options;
                    options.width = strokeWidth();
                    drawn.add_stroked_path(path, options, bl_default_approximation_options);
                    addShadingPicture(drawn, *stroke, false);
                    stroke.reset();
                }
                const SketchDocument::PathLook look = lookOf(fill, stroke);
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

            static BLMatrix2D blOf(const Matrix2D& m) { return BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f); }

            double strokeWidth() const { return (std::max)(0.05, state_.lineWidth * std::sqrt(std::fabs(state_.ctm.determinant()))); }

            // `reach` is the box of what is painted, on the page.
            std::optional<Ink> inkOf(const Paint& paint, double alpha, const BLBox& reach) {
                Ink ink;
                ink.color = paint.color;
                if (paint.space.kind == pdf::ColorSpace::Pattern) {
                    if (paint.pattern == nullptr) {
                        return std::nullopt;
                    }
                    if (pdf::numberOf(&file_.get(*paint.pattern, "PatternType"), 0.0) != 2.0) {
                        tally_.add("pattern");
                        return std::nullopt;
                    }
                    const std::vector<Object>& m = file_.get(*paint.pattern, "Matrix").a;
                    pdf::Shading shading;
                    shading.reference = paint.pattern->find("Shading");
                    shading.resources = resources_;
                    shading.toPage = blOf(m.size() >= 6 ? matrixOf(m).then(paint.base) : paint.base);
                    shading.pattern = true;
                    return shadingInk(shading, alpha, reach);
                }
                ink.color.a = float(alpha);
                return masked(ink, reach);
            }

            std::optional<Ink> shadingInk(const pdf::Shading& shading, double alpha, const BLBox& reach) {
                if (!shading || file_.resolve(*shading.reference).type != Object::Dict) {
                    return std::nullopt;
                }
                Ink ink;
                const int type = shadings_.typeOf(shading);
                if (type == 1) {
                    ink.gradient = shadings_.functionOf(&shading, ink.color, nullptr, reach);
                    if (ink.gradient) {
                        const GradientStop& first = ink.gradient->stops.front();
                        ink.color = newui::Color(first.r, first.g, first.b, float(alpha));
                        ink.function = shading;
                        return masked(ink, reach);
                    }
                }
                if (type == 1 || (type >= 4 && type <= 7)) {
                    ink.color.a = float(alpha);
                    ink.picture = shading;
                    return masked(ink, reach);
                }
                bool exact = true;
                ink.gradient = shadings_.gradientOf(shading, reach, exact);
                if (!ink.gradient) {
                    tally_.add("mesh");
                    return std::nullopt;
                }
                tally_.add("gradient", exact ? 0 : 1);
                const GradientStop& first = ink.gradient->stops.front();
                ink.color = newui::Color(first.r, first.g, first.b, float(alpha));
                return masked(ink, reach);
            }

            // Puts the soft mask into the stops: of a colour, or of a gradient along the same axis, which is how see-through gradients are written.
            Ink masked(Ink ink, const BLBox& reach) {
                if (state_.mask == nullptr) {
                    return ink;
                }
                pdf::Shading shading;
                shading.reference = state_.mask->shading;
                shading.resources = state_.mask->resources;
                shading.toPage = state_.mask->toPage;
                bool exact = true;
                if (!ink.picture && (!ink.gradient || ink.function) && shadings_.typeOf(shading) == 1) {
                    if (const std::optional<Gradient> both = shadings_.functionOf(ink.function ? &ink.function : nullptr, ink.color, &shading, reach)) {
                        ink.gradient = both;
                        return ink;
                    }
                }
                std::optional<Gradient> clear = ink.picture || ink.function ? std::nullopt : shadings_.gradientOf(shading, reach, exact);
                if (!clear || !exact || (ink.gradient && !sameAxis(*ink.gradient, *clear))) {
                    tally_.add("mask");
                    return ink;
                }
                for (GradientStop& stop : clear->stops) {
                    stop.a *= 0.3f * stop.r + 0.59f * stop.g + 0.11f * stop.b;
                    stop.r = ink.color.r;
                    stop.g = ink.color.g;
                    stop.b = ink.color.b;
                }
                if (!ink.gradient) {
                    ink.gradient = clear;
                    return ink;
                }
                // Each list's places, with what the other has there; where one jumps, both sides of it.
                const auto sides = [](const Gradient::Stops& stops, double offset) {
                    const auto same = [offset](const GradientStop& stop) { return std::fabs(stop.offset - offset) < 1e-7; };
                    const auto first = std::find_if(stops.begin(), stops.end(), same);
                    if (first == stops.end()) {
                        const GradientStop between = Gradient::colorAt(stops, offset, Gradient::Blend::Srgb);
                        return std::make_pair(between, between);
                    }
                    return std::make_pair(*first, *std::find_if(stops.rbegin(), stops.rend(), same));
                };
                std::vector<double> places;
                for (const Gradient::Stops* stops : {&ink.gradient->stops, &clear->stops}) {
                    for (const GradientStop& stop : *stops) {
                        places.push_back(stop.offset);
                    }
                }
                std::sort(places.begin(), places.end());
                places.erase(std::unique(places.begin(), places.end(), [](double a, double b) { return std::fabs(a - b) < 1e-7; }), places.end());
                Gradient::Stops both;
                for (const double place : places) {
                    auto [before, after] = sides(ink.gradient->stops, place);
                    const auto [clearBefore, clearAfter] = sides(clear->stops, place);
                    before.a *= clearBefore.a;
                    after.a *= clearAfter.a;
                    before.offset = after.offset = place;
                    both.push_back(before);
                    if (!(before == after)) {
                        both.push_back(after);
                    }
                }
                ink.gradient->stops = both;
                return ink;
            }

            static bool sameAxis(const Gradient& a, const Gradient& b) {
                const double length = std::hypot(a.endX - a.startX, a.endY - a.startY), slack = 2e-3 * length;
                const auto near = [](double x, double y, double by) { return std::fabs(x - y) <= by; };
                return a.kind == b.kind && near(a.startX, b.startX, slack) && near(a.startY, b.startY, slack) && near(a.endX, b.endX, slack) && near(a.endY, b.endY, slack) &&
                       near(a.aspect, b.aspect, 2e-3) && near(a.skew, b.skew, 2e-3) && near(a.focusX, b.focusX, 2e-3) && near(a.focusY, b.focusY, 2e-3);
            }

            // The gradient a luminosity mask consists of: its form draws one shading and nothing else. Null for any other mask.
            std::shared_ptr<const GradientMask> gradientMaskOf(const Object& dict) {
                const Object* reference = dict.find("G");
                const Object& form = file_.get(dict, "G");
                const Object& transfer = file_.get(dict, "TR");
                std::string content, rest;
                if (!file_.get(dict, "S").isName("Luminosity") || reference == nullptr || form.type != Object::Dict ||
                    (transfer.type != Object::Null && !transfer.isName("Identity")) || !file_.streamOf(*reference, content, rest) || !rest.empty()) {
                    return nullptr;
                }
                const std::vector<Object>& m = file_.get(form, "Matrix").a;
                Matrix2D ctm = m.size() >= 6 ? matrixOf(m).then(state_.ctm) : state_.ctm;
                const Object& own = file_.get(form, "Resources");
                const Object& resources = own.type == Object::Dict ? own : *resources_;
                auto mask = std::make_shared<GradientMask>();
                std::vector<Matrix2D> saved;
                std::vector<Object> operands;
                pdf::Lexer lexer(content);
                while (!lexer.atEnd()) {
                    Object object = lexer.parse(false);
                    if (object.type != Object::Op) {
                        operands.push_back(std::move(object));
                        if (operands.size() > 64) {
                            return nullptr;
                        }
                        continue;
                    }
                    static const std::set<std::string> harmless = {"re", "W", "W*", "n", "gs", "m", "l", "h", "g", "rg", "k", "cs"};
                    if (object.s == "q") {
                        saved.push_back(ctm);
                    } else if (object.s == "Q" && !saved.empty()) {
                        ctm = saved.back();
                        saved.pop_back();
                    } else if (object.s == "cm" && operands.size() >= 6) {
                        ctm = matrixOf(operands, operands.size() - 6).then(ctm);
                    } else if (object.s == "sh" && !operands.empty() && mask->shading == nullptr) {
                        mask->shading = file_.get(resources, "Shading").find(operands.back().s);
                        mask->resources = &resources;
                        mask->toPage = blOf(ctm);
                        if (mask->shading == nullptr) {
                            return nullptr;
                        }
                    } else if (harmless.count(object.s) == 0) {
                        return nullptr;
                    }
                    operands.clear();
                }
                return mask->shading != nullptr ? mask : nullptr;
            }

            // What is left of `area` in a shading without axis, as an Image object.
            void addShadingPicture(const BLPath& area, const Ink& ink, bool evenOdd) {
                BLBox box;
                if (!visible(area, 0.0) || !boxOf(area, box)) {
                    return;
                }
                box = overlap(box, pageBox_);
                constexpr double kPixelsPerPoint = 3.0, kMostPixels = 2000000.0;
                const double size = (box.x1 - box.x0) * (box.y1 - box.y0);
                if (!(size > 0.0)) {
                    return;
                }
                progress_.check();
                const double scale = (std::min)(kPixelsPerPoint, std::sqrt(kMostPixels / size));
                const BLImage drawn = shadings_.drawn(ink.picture, area, evenOdd ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO, box, scale);
                NewImage made;
                made.picture = drawn.is_empty() ? nullptr : pictures::add(encodePng(drawn), "gradient");
                if (made.picture == nullptr) {
                    tally_.add("mesh");
                    return;
                }
                tally_.add("picture");
                made.box = BLRect(box.x0, box.y0, drawn.width() / scale, drawn.height() / scale);
                made.opacity = ink.color.a;
                Container& into = open(*state_.container);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, "gradient");
                queueWire(*into.net, into.merge, holder.id());
                if (state_.blend != 0) {
                    holder.setFloat("blend", float(state_.blend));
                }
                addImageNode(holder.network(), objecttree::geometryNameOf(holder), made);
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
                        paint.base = patternBase_;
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

            BLBox reachOf(const BLPath& path, bool stroked) const {
                BLBox box(0.0, 0.0, 0.0, 0.0);
                boxOf(path, box);
                const double by = stroked ? strokeWidth() / 2.0 : 0.0;
                return BLBox(box.x0 - by, box.y0 - by, box.x1 + by, box.y1 + by);
            }

            void paint(bool fill, bool stroke, bool close, bool evenOdd = false) {
                if (!path_.is_empty() && close) {
                    path_.close();
                }
                if (!path_.is_empty() && (fill || stroke)) {
                    const BLBox reach = reachOf(path_, stroke);
                    const std::optional<Ink> fillInk = fill ? inkOf(state_.fill, state_.fillAlpha, reach) : std::nullopt;
                    const std::optional<Ink> strokeInk = stroke ? inkOf(state_.stroke, state_.strokeAlpha, reach) : std::nullopt;
                    // A fill closes every subpath; under a stroke they stay as drawn.
                    addPath(stroke ? path_ : closedSubpaths(path_), fillInk, strokeInk, evenOdd, std::string());
                }
                if (pendingClip_) {
                    pendingClip_ = false;
                    clipTo(closedSubpaths(path_));
                }
                path_.reset();
            }

            // `turned`: what `path` is when it is the box of a form.
            void clipTo(const BLPath& path, const TurnedBox* turned = nullptr) {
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
                    if (turned != nullptr) {
                        state_.turned.push_back(*turned);
                    } else {
                        state_.clipIsBoxes = false;
                    }
                }
            }

            // The sh operator: the gradient over everything the clip leaves.
            void fillShading(const Object* written) {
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
                pdf::Shading shading;
                shading.reference = written;
                shading.resources = resources_;
                shading.toPage = blOf(state_.ctm);
                const std::optional<Ink> ink = shadingInk(shading, state_.fillAlpha, reachOf(area, false));
                if (!ink) {
                    return;
                }
                const bool clipped = state_.clipped;
                state_.clipped = clipped && !wholeClip;   // the area is the clip itself: nothing is left to cut
                addPath(area, ink, std::nullopt, false, std::string());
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
                if (const Object& mask = file_.get(dict, "SMask"); mask.type != Object::Null) {
                    state_.mask = mask.type == Object::Dict ? gradientMaskOf(mask) : nullptr;
                    tally_.add("mask", mask.type == Object::Dict && state_.mask == nullptr ? 1 : 0);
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

            // The images the pages can show, but for stencils, whose colour is that of the moment they are drawn.
            std::map<int, pdf::ImageSource> imagesOf(const std::vector<Page>& pages) const {
                std::map<int, pdf::ImageSource> found;
                std::set<const Object*> seen;
                const std::function<void(const Object&, int)> walk = [&](const Object& resources, int depth) {
                    if (depth > kMaxFormDepth || !seen.insert(&resources).second) {
                        return;
                    }
                    for (const auto& [name, reference] : file_.get(resources, "XObject").d) {
                        const Object& object = file_.resolve(reference);
                        const Object& subtype = file_.get(object, "Subtype");
                        if (reference.type == Object::Ref && subtype.isName("Image") && file_.get(object, "ImageMask").n == 0.0) {
                            found.emplace(int(reference.n), pdf::ImageSource{&object, &resources});
                        } else if (subtype.isName("Form") && file_.get(object, "Resources").type == Object::Dict) {
                            walk(file_.get(object, "Resources"), depth + 1);
                        }
                    }
                };
                for (const Page& page : pages) {
                    if (page.resources != nullptr) {
                        walk(*page.resources, 0);
                    }
                }
                return found;
            }

            // A picture fills the unit square of the current matrix, its top at y = 1.
            void drawImage(const Object& image, const PictureHandle& picture) {
                finishText();
                if (picture == nullptr) {
                    tally_.add("image");
                    return;
                }
                const Matrix2D& m = state_.ctm;
                const Matrix2D place{m.a, m.b, -m.c, -m.d, m.c + m.e, m.d + m.f};
                const double width = std::hypot(place.a, place.b), height = std::hypot(place.c, place.d);
                if (!(width > 1e-6) || !(height > 1e-6) || !std::isfinite(width + height + place.e + place.f)) {
                    return;
                }
                NewImage made;
                made.picture = picture;
                made.opacity = state_.fillAlpha;
                tally_.add("mask", state_.mask != nullptr ? 1 : 0);
                const Object* interpolate = image.find("Interpolate");
                made.smooth = interpolate == nullptr || file_.resolve(*interpolate).n != 0.0 || width < kCoarsePixel * picture->width();

                // A clip that is a box along the picture's sides is its crop.
                const double slack = 1e-4 * (std::max)(width, height);
                const bool along = (std::fabs(place.b) < slack && std::fabs(place.c) < slack) || (std::fabs(place.a) < slack && std::fabs(place.d) < slack);
                if (along && state_.clipped && state_.clipIsBox && place.invertible()) {
                    const Matrix2D back = place.inverse();
                    const auto [u0, v0] = back.apply(state_.clipBox.x0, state_.clipBox.y0);
                    const auto [u1, v1] = back.apply(state_.clipBox.x1, state_.clipBox.y1);
                    const auto within = [](double value) { return value < 1e-4 ? 0.0 : (value > 1.0 - 1e-4 ? 1.0 : value); };
                    made.part = BLBox(within((std::min)(u0, u1)), within((std::min)(v0, v1)), within((std::max)(u0, u1)), within((std::max)(v0, v1)));
                    if (!(made.part.x1 > made.part.x0) || !(made.part.y1 > made.part.y0)) {
                        return;
                    }
                }
                BLPath outline;
                const BLPoint corners[] = {{made.part.x0, made.part.y0}, {made.part.x1, made.part.y0}, {made.part.x1, made.part.y1}, {made.part.x0, made.part.y1}};
                for (const BLPoint& corner : corners) {
                    const auto [x, y] = place.apply(corner.x, corner.y);
                    if (outline.is_empty()) {
                        outline.move_to(x, y);
                    } else {
                        outline.line_to(x, y);
                    }
                }
                outline.close();
                if (!visible(outline, 0.0)) {
                    return;
                }

                const bool upright = std::fabs(place.b) < slack && std::fabs(place.c) < slack && place.a > 0.0 && place.d > 0.0;
                jitnodes::TransformValues values;
                const Matrix2D turned{place.a / width, place.b / width, place.c / height, place.d / height, place.e, place.f};
                if (!upright && !jitnodes::decomposeTransform(turned, 0.0, 0.0, 0.0, values)) {
                    return;
                }
                made.box = upright ? BLRect(place.e, place.f, width, height) : BLRect(0.0, 0.0, width, height);
                Container& into = open(*state_.container);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, "image");
                queueWire(*into.net, into.merge, holder.id());
                if (state_.blend != 0) {
                    holder.setFloat("blend", float(state_.blend));
                }
                if (!upright) {
                    setTransform(holder, values);
                }
                addImageNode(holder.network(), objecttree::geometryNameOf(holder), made);
            }

            static void setTransform(ObjectNode& holder, const jitnodes::TransformValues& values) {
                const std::pair<const char*, double> parts[] = {{"tx", values.tx}, {"ty", values.ty}, {"rot", values.rot},
                                                                {"sx", values.sx}, {"sy", values.sy}, {"skew", values.skew}};
                for (const auto& [name, value] : parts) {
                    holder.setFloat(name, float(value));
                }
            }

            // What a stencil is painted in; nothing for a pattern curvy cannot draw.
            std::optional<newui::Color> inkFor(const Object& image) {
                if (file_.get(image, "ImageMask").n == 0.0) {
                    return newui::Color();
                }
                const std::shared_ptr<const GradientMask> mask = std::move(state_.mask);   // drawImage counts it
                const std::optional<Ink> ink = inkOf(state_.fill, 1.0, pageBox_);
                state_.mask = mask;
                if (!ink || ink->picture) {
                    tally_.add("mesh", ink ? 1 : 0);
                    return std::nullopt;
                }
                if (!ink->gradient) {
                    return ink->color;
                }
                tally_.add("stencil");
                const GradientStop middle = ink->gradient->colorAt(0.5);
                return newui::Color(middle.r, middle.g, middle.b, 1.0f);
            }

            void drawImageObject(const Object& reference, const Object& image) {
                const auto prepared = pictures_.find(int(reference.n));
                if (reference.type == Object::Ref && prepared != pictures_.end()) {
                    drawImage(image, prepared->second);
                    return;
                }
                const std::optional<newui::Color> ink = inkFor(image);
                if (!ink) {
                    return;
                }
                const auto [stencil, fresh] = stencils_.try_emplace({int(reference.n), ink->r, ink->g, ink->b});
                std::string data, rest;
                if (fresh && file_.streamOf(reference, data, rest)) {
                    stencil->second = images_.read(image, std::move(data), rest, *resources_, *ink, "image" + std::to_string(int(reference.n)));
                }
                drawImage(image, stencil->second);
            }

            // From after a BI to past the EI that ends the image; false when there is none.
            bool drawInlineImage(const std::string& content, pdf::Lexer& lexer) {
                Object brief;
                brief.type = Object::Dict;
                for (;;) {
                    const Object key = lexer.parse(false);
                    if (key.type == Object::Op) {
                        if (key.s != "ID") {
                            tally_.add("image");
                            return false;
                        }
                        break;
                    }
                    if (lexer.atEnd()) {
                        return false;
                    }
                    brief.d.emplace_back(key.s, lexer.parse(false));
                }
                const Object image = pdf::fullNames(brief);
                const std::size_t from = (std::min)(lexer.pos() + 1, content.size());
                std::size_t least = 0;   // how long the data is at least: raw samples can have an "EI" among them
                if (image.find("Filter") == nullptr) {
                    const bool stencil = file_.get(image, "ImageMask").n != 0.0;
                    const Object* space = image.find("ColorSpace");
                    const double components = stencil || space == nullptr ? 1.0 : colors_.spaceOf(*space, *resources_).components;
                    const double bits = stencil ? 1.0 : pdf::numberOf(image.find("BitsPerComponent"), 8.0);
                    const double size = std::ceil(pdf::numberOf(image.find("Width"), 0.0) * components * bits / 8.0) * pdf::numberOf(image.find("Height"), 0.0);
                    least = size > 0.0 && size < double(content.size() - from) ? std::size_t(size) : 0;
                }
                std::size_t end = content.find("EI", from + least);
                while (end != std::string::npos && !((end == from || end == from + least || pdf::isSpace(content[end - 1])) &&
                                                     (end + 2 >= content.size() || pdf::isSpace(content[end + 2])))) {
                    end = content.find("EI", end + 2);
                }
                if (end == std::string::npos) {
                    tally_.add("image");
                    return false;
                }
                lexer.seek(end + 2);
                const std::optional<newui::Color> ink = inkFor(image);
                if (ink) {
                    std::string data, rest;
                    const bool whole = file_.decode(image, content.substr(from, end - from), data, rest);
                    drawImage(image, whole ? images_.read(image, std::move(data), rest, *resources_, *ink, "image") : nullptr);
                }
                return true;
            }

            void drawXObject(const Object& reference) {
                const Object& object = file_.resolve(reference);
                const Object& subtype = file_.get(object, "Subtype");
                if (subtype.isName("Image")) {
                    drawImageObject(reference, object);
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
                const Matrix2D savedText = textMatrix_, savedLine = lineMatrix_, savedBase = patternBase_;
                stack_.clear();
                path_.reset();

                const std::vector<Object>& m = file_.get(form, "Matrix").a;
                if (m.size() >= 6) {
                    state_.ctm = matrixOf(m).then(state_.ctm);
                }
                patternBase_ = state_.ctm;
                const std::vector<Object>& box = file_.get(form, "BBox").a;
                if (box.size() >= 4) {
                    double v[4];
                    for (std::size_t i = 0; i < 4; ++i) {
                        v[i] = pdf::numberOf(&file_.resolve(box[i]), 0.0);
                    }
                    rectangle(v[0], v[1], v[2] - v[0], v[3] - v[1]);
                    const TurnedBox turned{state_.ctm.inverse(), BLBox((std::min)(v[0], v[2]), (std::min)(v[1], v[3]), (std::max)(v[0], v[2]), (std::max)(v[1], v[3]))};
                    clipTo(path_, state_.ctm.invertible() ? &turned : nullptr);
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
                patternBase_ = savedBase;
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

            struct Letter {
                std::string bytes;         // one character
                std::optional<BLPoint> at; // where its glyph starts on the page; none for one of a glyph that stands for several
            };

            // Show operations on one line in one look, which become one text.
            struct Line {
                pdf::Font* font = nullptr;
                Matrix2D em;               // from the font's em (y up) to the page, at the first letter
                double tracking = 0.0;
                std::vector<Letter> letters;
                BLPoint end;               // where the next letter would start
                std::shared_ptr<Container> container;
                std::size_t blend = 0;
                SketchDocument::PathLook look;

                double size() const { return std::hypot(em.c, em.d); }
                // How far along the line a point of the page is, in units its letters are `size` high in, and how far off it.
                BLPoint along(const BLPoint& p) const {
                    const Matrix2D across{em.a / size(), em.b / size(), -em.c / size(), -em.d / size(), em.e, em.f};
                    const auto [x, y] = across.inverse().apply(p.x, p.y);
                    return BLPoint(x, y);
                }
            };

            static bool sameColor(const newui::Color& a, const newui::Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

            // A line as its text has it.
            struct ReadLine {
                Line line;
                std::string text;
                double tracking = 0.0;
                KerningOverrides kerning;   // by the letters of the line
                double width = 0.0;         // kerned
            };

            // Lines of one look below each other, which become one text.
            struct Paragraph {
                std::vector<ReadLine> lines;
                double step = 0.0;                              // from a line to the next
                bool left = true, centre = true, right = true;   // what its lines have in line
            };

            // Where the glyph of each character of a line starts, unkerned.
            struct Places {
                std::map<std::size_t, double> at;
                double width = 0.0;
            };

            static bool sameLook(const Line& line, const Line& next) {
                const double size = line.size();
                for (const auto part : {&Matrix2D::a, &Matrix2D::b, &Matrix2D::c, &Matrix2D::d}) {
                    if (std::fabs(line.em.*part - next.em.*part) > 1e-3 * size) {
                        return false;
                    }
                }
                const SketchDocument::PathLook &a = line.look, &b = next.look;
                return line.font == next.font && line.container == next.container && line.blend == next.blend && a.hasFill == b.hasFill &&
                       a.hasStroke == b.hasStroke && (!a.hasFill || (sameColor(a.fill, b.fill) && a.fillGradient == b.fillGradient)) &&
                       (!a.hasStroke || (sameColor(a.stroke, b.stroke) && a.strokeGradient == b.strokeGradient && a.strokeWidth == b.strokeWidth));
            }

            bool continues(const Line& next) const {
                const Line& line = *line_;
                const double size = line.size();
                if (!sameLook(line, next) || std::fabs(line.tracking - next.tracking) > kSameTracking) {
                    return false;
                }
                const BLPoint start = line.along(BLPoint(next.em.e, next.em.f)), end = line.along(line.end);
                return std::fabs(start.y) < 0.02 * size && start.x - end.x > -0.3 * size && start.x - end.x < size;
            }

            static bool isBlank(const std::string& character) { return character.find_first_not_of(" \t\r\n\xC2\xA0") == std::string::npos; }

            // Letters that are read from right to left are in a PDF as they stand, which is not how a text has them.
            static bool readsLeft(const std::string& character) {
                const unsigned char lead = character.empty() ? 0 : static_cast<unsigned char>(character[0]);
                const unsigned char next = character.size() < 2 ? 0 : static_cast<unsigned char>(character[1]);
                return (lead >= 0xD6 && lead <= 0xDF) || (lead == 0xE0 && next >= 0xA0 && next <= 0xA3) || (lead == 0xEF && next >= 0xAC && next <= 0xBB);
            }

            void addLine(Line&& next) {
                if (line_ && continues(next)) {
                    const double gap = line_->along(next.letters.front().at.value_or(line_->end)).x - line_->along(line_->end).x;
                    if (gap > kSpaceGap * line_->size() && !isBlank(line_->letters.back().bytes) && !isBlank(next.letters.front().bytes)) {
                        line_->letters.push_back(Letter{" ", std::nullopt});
                    }
                    std::move(next.letters.begin(), next.letters.end(), std::back_inserter(line_->letters));
                    line_->end = next.end;
                    return;
                }
                finishLine();
                line_ = std::move(next);
            }

            // Makes the text of the line read so far, its letters where the file has them: by its tracking, and by kerning where that is off.
            void finishLine() {
                if (!line_) {
                    return;
                }
                Line line = std::move(*line_);
                line_.reset();
                while (!line.letters.empty() && isBlank(line.letters.back().bytes)) {
                    line.letters.pop_back();
                }
                const auto first = std::find_if(line.letters.begin(), line.letters.end(), [](const Letter& l) { return l.at && !isBlank(l.bytes); });
                line.letters.erase(line.letters.begin(), first);
                if (line.letters.empty()) {
                    return;
                }
                line.em.e = line.letters.front().at->x;
                line.em.f = line.letters.front().at->y;
                const double size = line.size();

                ReadLine read;
                read.tracking = line.tracking;
                for (const Letter& letter : line.letters) {
                    read.text += letter.bytes;
                }
                read.line = std::move(line);
                const Line& kept = read.line;
                Places natural = placesOf(read, read.tracking);
                if (!kept.font->installed()) {
                    std::size_t last = kept.letters.size() - 1;
                    while (last > 0 && (!kept.letters[last].at || natural.at.count(last) == 0)) {
                        --last;
                    }
                    if (last > 0) {
                        read.tracking += (kept.along(*kept.letters[last].at).x - natural.at[last]) / double(last) / size * 1000.0;
                        natural = placesOf(read, read.tracking);
                    }
                } else if (const double each = commonGap(kept, natural.at); std::fabs(each) >= kLeastTracking) {
                    read.tracking += each;
                    natural = placesOf(read, read.tracking);
                }
                kern(read, natural);
                addToParagraph(std::move(read));
            }

            // Puts the letters of a line where the file has them, which are at `natural` by its tracking alone.
            static void kern(ReadLine& read, const Places& natural) {
                const Line& line = read.line;
                const double size = line.size();
                read.kerning.clear();
                double moved = 0.0;
                for (std::size_t i = 1; i < line.letters.size(); ++i) {
                    const auto place = natural.at.find(i);
                    if (!line.letters[i].at || place == natural.at.end()) {
                        continue;
                    }
                    const double off = (line.along(*line.letters[i].at).x - place->second - moved) / size * 1000.0;
                    const bool wordStart = isBlank(line.letters[i - 1].bytes);
                    if (std::fabs(off) < (wordStart ? kWordSlack : kLetterSlack) || (!wordStart && !line.font->installed())) {
                        continue;
                    }
                    const double amount = std::round(std::clamp(off, -1000.0, 1000.0));
                    read.kerning.emplace_back(i, amount);
                    moved += amount / 1000.0 * size;
                }
                read.width = natural.width + moved;
            }

            void addToParagraph(ReadLine&& next) {
                if (paragraphs_ && joins(next)) {
                    return;
                }
                // A first line that stands apart (a heading, an indent) and only looked like the start of a paragraph.
                std::optional<ReadLine> second;
                if (paragraphs_ && paragraph_.lines.size() == 2 && sameLook(paragraph_.lines[1].line, next.line)) {
                    const Line& last = paragraph_.lines[1].line;
                    const BLPoint start = last.along(BLPoint(next.line.em.e, next.line.em.f));
                    const bool closer = start.y > 0.0 && start.y < paragraph_.step - kStepSlack * last.size();
                    if (closer || (!paragraph_.left && std::fabs(start.x) < kEdgeSlack * last.size())) {
                        second = std::move(paragraph_.lines[1]);
                        paragraph_.lines.pop_back();
                    }
                }
                finishParagraph();
                if (second) {
                    paragraph_.lines.push_back(std::move(*second));
                    if (joins(next)) {
                        return;
                    }
                    finishParagraph();
                }
                paragraph_.lines.push_back(std::move(next));
                if (!paragraphs_) {
                    finishParagraph();
                }
            }

            // Takes the line into the paragraph when it goes on with it: the same look, the same step down, an edge or the middle in line.
            bool joins(ReadLine& next) {
                Paragraph& so = paragraph_;
                if (so.lines.empty() || !sameLook(so.lines.back().line, next.line)) {
                    return false;
                }
                const ReadLine& first = so.lines.front();
                const double size = first.line.size();
                const BLPoint start(next.line.em.e, next.line.em.f);
                const double step = so.lines.back().line.along(start).y, x = first.line.along(start).x;
                if (step < kLeastStep * size || step > kMostStep * size || (so.lines.size() > 1 && std::fabs(step - so.step) > kStepSlack * size)) {
                    return false;
                }
                const double slack = kEdgeSlack * size;
                const bool left = so.left && std::fabs(x) < slack;
                const bool centre = so.centre && std::fabs(x + (next.width - first.width) / 2.0) < slack;
                const bool right = so.right && std::fabs(x + next.width - first.width) < slack;
                if (!left && !centre && !right) {
                    return false;
                }
                so.step = so.lines.size() > 1 ? so.step : step;
                so.left = left;
                so.centre = centre;
                so.right = right;
                so.lines.push_back(std::move(next));
                return true;
            }

            // The paragraph as one text: a line of it for each it was read from, its first baseline at (0, 0).
            static NewText joined(std::vector<ReadLine>& lines, double align) {
                const Line& first = lines.front().line;
                NewText text;
                text.style = first.font->style();
                text.style.size = first.size();
                text.style.tracking = lines.front().tracking;
                text.style.align = align;
                std::size_t before = 0;
                for (ReadLine& read : lines) {
                    if (std::fabs(read.tracking - text.style.tracking) > kSameTracking) {
                        read.tracking = text.style.tracking;
                        kern(read, placesOf(read, read.tracking));
                    }
                    text.text += (before == 0 ? "" : "\n") + read.text;
                    for (const auto& [character, amount] : read.kerning) {
                        text.kerning.emplace_back(before + character, amount);
                    }
                    before += read.line.letters.size() + 1;
                }
                if (lines.size() > 1) {
                    text.style.leading = first.along(BLPoint(lines.back().line.em.e, lines.back().line.em.f)).y / double(lines.size() - 1) / first.size();
                }
                return text;
            }

            // The paragraph in a box that wraps and spreads its lines, when both its edges are straight, its last line is short, and the box
            // puts every letter where the file has it. The top left corner of the box is at (0, -ascent).
            static std::optional<NewText> justified(const std::vector<ReadLine>& lines, const NewText& plain) {
                const ReadLine& first = lines.front();
                const double size = first.line.size();
                if (lines.size() < 3 || lines.back().width > first.width - size) {
                    return std::nullopt;
                }
                NewText text = plain;
                text.style.align = 0.0;
                text.style.justify = true;
                text.style.area = true;
                text.style.width = first.width;
                text.kerning.clear();
                std::vector<BLPoint> wanted;   // by character: where the file has it; NaN where it does not say
                std::vector<std::size_t> starts;
                for (const ReadLine& read : lines) {
                    const bool last = &read == &lines.back();
                    if (!last && std::fabs(read.width - first.width) > kEdgeSlack * size) {
                        return std::nullopt;
                    }
                    starts.push_back(wanted.size());
                    for (const auto& [character, amount] : read.kerning) {
                        if (last || !isBlank(read.line.letters[character - 1].bytes)) {
                            text.kerning.emplace_back(wanted.size() + character, amount);
                        }
                    }
                    for (const Letter& letter : read.line.letters) {
                        wanted.push_back(letter.at ? first.line.along(*letter.at) : BLPoint(std::nan(""), 0.0));
                    }
                    wanted.push_back(BLPoint(std::nan(""), 0.0));
                }
                std::replace(text.text.begin(), text.text.end(), '\n', ' ');
                text.style.height = 1e6;
                const TextLayout layout = layoutText(text.text, text.style, text.kerning);
                if (layout.lines.size() != lines.size()) {
                    return std::nullopt;
                }
                double moved = 0.0;
                std::size_t line = 0;
                for (const LaidGlyph& glyph : layout.glyphs) {
                    moved = (glyph.line == line ? moved : 0.0) + glyph.kern / 1000.0 * size;
                    line = glyph.line;
                    if (layout.lines[line].first != starts[line] || glyph.character >= wanted.size()) {
                        return std::nullopt;
                    }
                    const BLPoint at = wanted[glyph.character];
                    if (!std::isnan(at.x) && std::fabs(glyph.x + moved - at.x) > kJustifiedSlack * size) {
                        return std::nullopt;
                    }
                }
                text.y = -layout.ascent;
                text.style.height = layout.lines.back().baseline + layout.descent + 0.01 * size;
                return text;
            }

            void finishText() {
                finishLine();
                finishParagraph();
            }

            void finishParagraph() {
                Paragraph done = std::move(paragraph_);
                paragraph_ = Paragraph();
                if (done.lines.empty()) {
                    return;
                }
                const double align = done.left ? 0.0 : done.centre ? 0.5 : 1.0;
                NewText text = joined(done.lines, align);
                if (done.left && done.lines.size() > 2) {
                    text = justified(done.lines, text).value_or(text);
                }
                const Line& line = done.lines.front().line;
                const double size = line.size();
                // Written upright and unscaled when it is; otherwise its object has the matrix.
                Matrix2D m{line.em.a / size, line.em.b / size, -line.em.c / size, -line.em.d / size, line.em.e, line.em.f};
                double anchor = 0.0;   // on average, as lines may be a little off
                for (const ReadLine& read : done.lines) {
                    anchor += (line.along(BLPoint(read.line.em.e, read.line.em.f)).x + align * read.width) / double(done.lines.size());
                }
                m.e += m.a * anchor;
                m.f += m.b * anchor;
                const bool upright = std::fabs(m.a - 1.0) < 1e-4 && std::fabs(m.b) < 1e-4 && std::fabs(m.c) < 1e-4 && std::fabs(m.d - 1.0) < 1e-4;
                jitnodes::TransformValues values;
                if (!upright && !jitnodes::decomposeTransform(m, 0.0, 0.0, 0.0, values)) {
                    return;
                }
                SketchDocument::PathLook look = line.look;
                for (std::optional<Gradient>* gradient : {&look.fillGradient, &look.strokeGradient}) {
                    if (*gradient && !upright) {
                        *gradient = (*gradient)->through(blOf(m.inverse()));
                    }
                }
                Container& into = open(*line.container);
                ObjectNode& holder = objecttree::makeShapeObject(*into.net, "text");
                queueWire(*into.net, into.merge, holder.id());
                if (line.blend != 0) {
                    holder.setFloat("blend", float(line.blend));
                }
                if (upright) {
                    text.x += m.e;
                    text.y += m.f;
                } else {
                    setTransform(holder, values);
                }
                Network& net = holder.network();
                net.setDisplayNode(SketchDocument::appendLook(net, addTextNodes(net, objecttree::geometryNameOf(holder), text), look));
                tally_.add("substitute", line.font->installed() ? 0 : done.lines.size());
            }

            // How much further apart than `natural` most letters of the line are, in thousandths of the size: letters a file spaces by placing
            // each one. The median, so that single kerns and justified spaces do not count.
            static double commonGap(const Line& line, const std::map<std::size_t, double>& natural) {
                std::vector<double> gaps;
                std::optional<double> last;
                for (std::size_t i = 0; i < line.letters.size(); ++i) {
                    const auto place = natural.find(i);
                    if (!line.letters[i].at || place == natural.end()) {
                        last.reset();
                        continue;
                    }
                    const double off = line.along(*line.letters[i].at).x - place->second;
                    if (last) {
                        gaps.push_back((off - *last) / line.size() * 1000.0);
                    }
                    last = off;
                }
                if (gaps.size() < 3) {
                    return 0.0;
                }
                std::nth_element(gaps.begin(), gaps.begin() + std::ptrdiff_t(gaps.size() / 2), gaps.end());
                return gaps[gaps.size() / 2];
            }

            static Places placesOf(const ReadLine& read, double tracking) {
                TextStyle style = read.line.font->style();
                style.size = read.line.size();
                style.tracking = tracking;
                const TextLayout layout = layoutText(read.text, style);
                Places places;
                for (const LaidGlyph& glyph : layout.glyphs) {
                    places.at.emplace(glyph.character, glyph.x);
                }
                places.width = layout.lines.empty() ? 0.0 : layout.lines.front().width;
                return places;
            }

            // Starts another letter of a line whose glyph is drawn with `m`, after a space where the file only leaves room for one.
            static void addLetter(Line& line, const Matrix2D& m, bool glyphStart) {
                const BLPoint at(m.e, m.f);
                if (line.letters.empty()) {
                    line.em = m;
                } else if (glyphStart && line.size() > 0.0 && line.em.invertible() && !isBlank(line.letters.back().bytes) &&
                           line.along(at).x - line.along(line.end).x > kSpaceGap * line.size()) {
                    line.letters.push_back(Letter{" ", std::nullopt});
                }
                line.letters.push_back(Letter{std::string(), glyphStart ? std::optional<BLPoint>(at) : std::nullopt});
            }

            // Where a line of text in a font without outlines is, more or less.
            static BLPath boxAround(const Line& line) {
                const BLPoint end = line.end, up(line.em.c, line.em.d);
                BLPath path;
                path.move_to(line.em.e - up.x * 0.2, line.em.f - up.y * 0.2);
                path.line_to(end.x - up.x * 0.2, end.y - up.y * 0.2);
                path.line_to(end.x + up.x * 0.8, end.y + up.y * 0.8);
                path.line_to(line.em.e + up.x * 0.8, line.em.f + up.y * 0.8);
                path.close();
                return path;
            }

            SketchDocument::PathLook lookOf(const std::optional<Ink>& fill, const std::optional<Ink>& stroke) const {
                SketchDocument::PathLook look;
                look.hasFill = fill.has_value();
                if (fill) {
                    look.fill = fill->color;
                    look.fillGradient = fill->gradient;
                }
                look.hasStroke = stroke.has_value();
                if (stroke) {
                    look.stroke = stroke->color;
                    look.strokeGradient = stroke->gradient;
                }
                look.strokeWidth = float(strokeWidth());
                return look;
            }

            // One show operation: part of a live text where its font is installed, or in neither the system nor the file; else the glyphs'
            // outlines as one path object, labelled with the text where the font tells it.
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
                bool told = true;
                Line line;
                const auto pageMatrix = [&]() { return glyphMatrix.then(textMatrix_).then(state_.ctm); };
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
                        const Matrix2D m = pageMatrix();
                        told = told && (blank || (font.tells(code) && !character.empty() && !readsLeft(character)));
                        bool start = true;
                        for (const char c : blank ? std::string(" ") : character) {
                            if ((unsigned char)c < 32) {
                                continue;
                            }
                            if (!blank) {
                                text += c;
                            }
                            if (((unsigned char)c & 0xC0) != 0x80 || line.letters.empty()) {
                                addLetter(line, m, start);
                                start = false;
                            }
                            line.letters.back().bytes += c;
                        }
                        text += blank ? character : std::string();
                        if (const BLPath* glyph = font.glyph(code)) {
                            outlines.add_path(*glyph, BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f));
                        } else if (!blank) {
                            ++missing;
                        }
                        const double spacing = state_.charSpace + (step == 1 && code == 32 ? state_.wordSpace : 0.0);
                        const double advance = (font.width(code) / 1000.0 * state_.fontSize + spacing) * state_.horizontalScale;
                        textMatrix_ = Matrix2D::translation(advance, 0.0).then(textMatrix_);
                        line.end = BLPoint(pageMatrix().e, pageMatrix().f);
                    }
                }
                const int mode = state_.render & 3;
                if (state_.render >= 4 && inked) {
                    tally_.add("textclip");
                }
                if (mode == 3 || !inked) {   // invisible text (under a scan) and spaces
                    return;
                }
                // Letters a shading is drawn over as a picture have to be outlines.
                const auto pictured = [&](const Paint& paint) {
                    const Object* pattern = paint.space.kind == pdf::ColorSpace::Pattern ? paint.pattern : nullptr;
                    const int type = pattern != nullptr ? int(pdf::numberOf(&file_.get(file_.get(*pattern, "Shading"), "ShadingType"), 0.0)) : 0;
                    return type == 1 || type > 3;
                };
                const bool flat = (mode == 1 || !pictured(state_.fill)) && (mode == 0 || !pictured(state_.stroke));
                const bool live = flat && liveText_ && !font.type3() && told && (font.installed() || !font.embedded());
                if (font.type3() || (!font.embedded() && !live)) {
                    tally_.add(font.type3() ? "type3" : (liveText_ ? "untold" : "font"));
                    return;
                }
                const auto paints = [&]() {
                    const BLBox reach = reachOf(outlines.is_empty() ? boxAround(line) : outlines, mode != 0);
                    const std::optional<Ink> fill = mode != 1 ? inkOf(state_.fill, state_.fillAlpha, reach) : std::nullopt;
                    return std::make_pair(fill, mode != 0 ? inkOf(state_.stroke, state_.strokeAlpha, reach) : std::nullopt);
                };
                if (live) {
                    const auto [fill, stroke] = paints();
                    line.look = lookOf(fill, stroke);
                    if ((!line.look.hasFill && !line.look.hasStroke) || !(line.size() > 1e-6) || !line.em.invertible()) {
                        return;
                    }
                    if (outlines.is_empty()) {
                        outlines = boxAround(line);
                    }
                    if (!visible(outlines, line.look.hasStroke ? line.look.strokeWidth / 2.0 : 0.0)) {
                        return;
                    }
                    line.font = &font;
                    line.tracking = state_.fontSize != 0.0 ? state_.charSpace / state_.fontSize * 1000.0 : 0.0;
                    line.container = state_.container;
                    line.blend = state_.blend;
                    addLine(std::move(line));
                    return;
                }
                tally_.add("glyph", missing);
                if (outlines.is_empty()) {
                    return;
                }
                tally_.add("kept", liveText_ ? 1 : 0);
                const auto [fill, stroke] = paints();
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
                        if (!drawInlineImage(content, lexer)) {
                            return;
                        }
                    } else {
                        execute(object.s, operands);
                    }
                    operands.clear();
                }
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
                        fillShading(operands.empty() ? nullptr : file_.get(*resources_, "Shading").find(operands.back().s));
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
            pdf::ShadingReader shadings_;
            pdf::ImageReader images_;
            std::map<int, PictureHandle> pictures_;   // by object number
            std::map<std::tuple<int, float, float, float>, PictureHandle> stencils_;   // and by the colour they are painted in
            Tally tally_;
            const Object nothing_{};
            std::map<const Object*, std::unique_ptr<pdf::Font>> fonts_;   // for the whole file, so a font is read once
            std::map<int, std::string> forms_;                            // decoded form contents
            std::map<std::pair<Network*, NodeId>, std::vector<NodeId>> wires_;

            BLBox pageBox_{0.0, 0.0, 0.0, 0.0};
            Matrix2D patternBase_;   // of the page or form being drawn
            State state_;
            std::vector<State> stack_;
            BLPath path_;
            bool pendingClip_ = false;
            Matrix2D textMatrix_;
            Matrix2D lineMatrix_;
            std::optional<Line> line_;   // the text being put together
            Paragraph paragraph_;
            bool liveText_ = true;
            bool paragraphs_ = true;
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
        return {FormatOption{"pages", "Pages", "The pages to read, such as 1,3-5. Empty: every page.", std::vector<int>(), {}, {}},
                FormatOption{"text", "Text", "live: text that can be edited, where its font is installed; outlines: the letters as paths.",
                             std::string("live"), {"live", "outlines"}, {"Text that can be edited", "Outlines"}},
                FormatOption{"paragraphs", "Paragraphs", "on: lines of live text that belong together become one text; off: a text for each line.",
                             std::string("on"), {"on", "off"}, {"One text for a paragraph", "One text for a line"}}};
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
        return PdfReader(document, progress, options.get<std::string>("text", "live") != "outlines",
                         options.get<std::string>("paragraphs", "on") != "off").read(data, options.get<std::vector<int>>("pages", {}));
    }

}
