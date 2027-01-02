#include "curvy/io/svg/svgformat.h"

#include "curvy/base/base64.h"
#include "curvy/base/units.h"
#include "curvy/document/artboardnode.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/paintcolumns.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/io/instanceshapes.h"
#include "curvy/io/svg/svgimage.h"
#include "curvy/io/svg/svgsyntax.h"
#include "curvy/io/svg/svgtext.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/subnet.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace curvy {

    namespace {

        using jitnodes::Matrix2D;

        struct PageUnit {
            const char* suffix;
            double pointsPerUnit;
        };

        // The page's unit as SVG writes it (CSS units: 96 px and 72 pt to the inch); a unit SVG has no name for becomes its nearest one.
        PageUnit svgUnitOf(LengthUnit unit) {
            switch (unit) {
                case LengthUnit::Pixels:
                    return {"px", svg::kPointsPerPixel};
                case LengthUnit::Millimeters:
                case LengthUnit::Meters:
                    return {"mm", 72.0 / 25.4};
                case LengthUnit::Centimeters:
                    return {"cm", 72.0 / 2.54};
                case LengthUnit::Inches:
                case LengthUnit::Feet:
                    return {"in", 72.0};
                case LengthUnit::Picas:
                    return {"pc", 12.0};
                default:
                    return {"pt", 1.0};
            }
        }

        bool isSimilarity(const Matrix2D& m) {
            const double scale = std::sqrt(std::fabs(m.determinant()));
            const double tolerance = 1e-6 * (std::max)(scale, 1.0);
            const bool rotation = std::fabs(m.a - m.d) < tolerance && std::fabs(m.b + m.c) < tolerance;
            const bool reflection = std::fabs(m.a + m.d) < tolerance && std::fabs(m.b - m.c) < tolerance;
            return rotation || reflection;
        }

        BLMatrix2D toBl(const Matrix2D& m) {
            return BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f);
        }
        Matrix2D fromBl(const BLMatrix2D& m) {
            return Matrix2D{m.m00, m.m01, m.m10, m.m11, m.m20, m.m21};
        }

        bool isBlank(const BLImage& image) {
            BLImageData data;
            if (image.get_data(&data) != BL_SUCCESS) {
                return false;
            }
            for (int y = 0; y < data.size.h; ++y) {
                const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
                if (std::any_of(row, row + data.size.w, [](std::uint32_t pixel) { return (pixel >> 24) != 0; })) {
                    return false;
                }
            }
            return true;
        }

        // One write: the options, the copy of the page at the frame, and what is written so far.
        class SvgWriter {
        public:
            SvgWriter(const SketchDocument& document, const FormatOptions& options, TaskProgress& progress)
                : document_(document), progress_(progress) {
                frame_ = options.get<int>("frame", -1);
                layers_ = options.get<std::string>("structure", "layers") != "flat";
                splatsAsImage_ = options.get<std::string>("effects", "image") != "omit";
                metadata_ = options.get<bool>("metadata", true);
                location_ = options.get<bool>("includeLocation", false);
                liveText_ = options.get<std::string>("text", "outlines") == "live";
                useSymbols_ = layers_ && options.get<std::string>("symbols", "expand") == "use";
                linkPictures_ = options.get<std::string>("images", "embed") == "link";
                folder_ = options.folder();
                decimals_ = std::clamp(options.get<int>("precision", 3), 0, 8);
                pixelsPerPoint_ = std::clamp(options.get<int>(Exporter::kPictureResolution, Exporter::kDefaultResolution), Exporter::kLeastResolution,
                                             Exporter::kMostResolution) / 72.0;
            }

            // The active artboard, or `each` one in page order, a text each.
            IoResult write(std::vector<std::string>& out, bool each) {
                progress_.set(0.0f);
                long long frame = frame_;
                if (frame < 0) {
                    frame = std::llround(document_.network().time() * document_.frameRate());
                }
                PageCopy copy(document_);
                const CookedPage page = copy.cookAt(frame);
                progress_.check();
                root_ = &copy.network();
                leaveOutOutside_ = page.artboards.size() > 1;

                symbolFrame_ = double(page.frame);
                const std::vector<Artboard> written = each ? page.artboards : std::vector<Artboard>{page.artboard};
                std::vector<std::string> texts;
                for (std::size_t i = 0; i < written.size(); ++i) {
                    progress_.check();
                    progressStart_ = 0.1f + 0.8f * float(i) / float(written.size());
                    progressShare_ = 0.8f / float(written.size());
                    texts.push_back(textOf(page, written[i]));
                }

                IoResult result;
                result.ok = true;
                if (stretchedStrokes_ > 0) {
                    result.warnings.push_back(std::to_string(stretchedStrokes_) +
                                              " strokes on stretched objects written at their average width");
                }
                if (!expanded_.empty()) {
                    result.warnings.push_back(std::to_string(expanded_.size()) +
                                              (expanded_.size() == 1 ? " instance with values of its own written as a copy" : " instances with values of their own written as copies"));
                }
                if (strokesInPieces_ > 0) {
                    result.warnings.push_back(std::to_string(strokesInPieces_) + (strokesInPieces_ == 1 ? " gradient" : " gradients") +
                                              " along a stroke written as short pieces of one colour");
                }
                result.pictures = asPictures_;
                for (const std::string& line : asPictures_.warnings()) {
                    result.warnings.push_back(line);
                }
                if (flattenedEffects_) {
                    result.warnings.push_back("opacity and blend of layers and groups put on each shape (flat structure)");
                }
                if (splatsLeftOut_) {
                    result.warnings.push_back("splats left out");
                }
                if (!outlinedTexts_.empty()) {
                    result.warnings.push_back(std::to_string(outlinedTexts_.size()) + (outlinedTexts_.size() == 1 ? " text" : " texts") +
                                              " with letters changed one by one written as outlines");
                }
                if (!missingPictures_.empty()) {
                    result.warnings.push_back(std::to_string(missingPictures_.size()) +
                                              (missingPictures_.size() == 1 ? " image whose picture is missing left out" : " images whose pictures are missing left out"));
                }
                if (meshes_ > 0) {
                    result.warnings.push_back(std::to_string(meshes_) + (meshes_ == 1 ? " mesh left out" : " meshes left out"));
                }
                out = std::move(texts);
                progress_.set(1.0f);
                return result;
            }

        private:
            struct OpenGroup {
                const jitnodes::Node* node;
            };

            std::string textOf(const CookedPage& page, const Artboard& artboard) {
                ids_.clear();
                sheet_ = artboard.withBleed();
                const PageUnit unit = svgUnitOf(document_.units().length);
                std::string text;
                text += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
                text += "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\"";
                text += " xmlns:inkscape=\"http://www.inkscape.org/namespaces/inkscape\"";
                const std::string metadataText = metadata_ ? metadataBlock() : std::string();
                if (!metadataText.empty()) {
                    text += " xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\" xmlns:cc=\"http://creativecommons.org/ns#\"";
                    text += " xmlns:dc=\"http://purl.org/dc/elements/1.1/\"";
                    if (location_ && document_.metadata().location) {
                        text += " xmlns:geo=\"http://www.w3.org/2003/01/geo/wgs84_pos#\"";
                    }
                }
                const BLRect& sheet = sheet_;
                text += " width=\"" + svg::formatNumber(sheet.w / unit.pointsPerUnit, 4) + unit.suffix + "\"";
                text += " height=\"" + svg::formatNumber(sheet.h / unit.pointsPerUnit, 4) + unit.suffix + "\"";
                text += " viewBox=\"" + svg::formatNumber(sheet.x, decimals_) + " " + svg::formatNumber(sheet.y, decimals_) + " " +
                        svg::formatNumber(sheet.w, decimals_) + " " + svg::formatNumber(sheet.h, decimals_) + "\">\n";
                text += metadataText;

                if (page.geometry) {
                    instances_.emplace(*root_, *page.geometry);
                    symbolIds_.clear();
                    symbols_.clear();
                    gradients_.clear();
                    gradientIds_.clear();
                    std::string shapes;
                    writeShapes(*page.geometry, page.effects, 0, instances_->shapes().size(), 0, symbolFrame_, shapes);
                    closeGroups(0, shapes);
                    if (!symbols_.empty() || !gradients_.empty()) {
                        text += "  <defs>\n" + gradients_ + symbols_ + "  </defs>\n";
                    }
                    text += shapes;
                    writeSplats(*page.geometry, sheet, text);
                }
                text += "</svg>\n";
                return text;
            }

            // Whether the shape, with its stroke, reaches the artboard being written.
            bool onSheet(const BLPath& path, double strokeWidth) const {
                BLBox box;
                if (path.get_bounding_box(&box) != BL_SUCCESS) {
                    return false;
                }
                const double by = strokeWidth * 2.0;   // as far as a miter reaches
                return box.x1 + by >= sheet_.x && box.x0 - by <= sheet_.x + sheet_.w && box.y1 + by >= sheet_.y && box.y0 - by <= sheet_.y + sheet_.h;
            }

            static Matrix2D matrixOf(const jitnodes::Node* node) {
                const auto* subnet = dynamic_cast<const jitnodes::SubnetNode*>(node);
                return subnet != nullptr ? subnet->objectMatrix() : Matrix2D();
            }

            std::string uniqueId(const std::string& name) {
                std::string base = name.empty() ? std::string("shape") : name;
                std::string id = base;
                int n = 2;
                while (ids_.count(id) != 0) {
                    id = base + "_" + std::to_string(n++);
                }
                ids_.insert(id);
                return id;
            }

            void closeGroups(std::size_t keep, std::string& text) {
                while (open_.size() > keep) {
                    open_.pop_back();
                    text += std::string(open_.size() * 2 + 2, ' ') + "</g>\n";
                }
            }

            // `css`: declarations for its style="", each with its semicolon.
            static std::string effectAttributes(float opacity, int blend, std::string css = {}) {
                std::string text;
                if (opacity < 1.0f) {
                    text += " opacity=\"" + svg::formatNumber(opacity, 3) + "\"";
                }
                const std::vector<std::string>& blends = svg::cssBlendModes();
                if (blend > 0 && std::size_t(blend) < blends.size()) {
                    css += "mix-blend-mode:" + blends[std::size_t(blend)];
                }
                if (!css.empty()) {
                    text += " style=\"" + css + "\"";
                }
                return text;
            }

            // A text whose first glyph is this shape, to be written as a <text>.
            std::optional<svg::LiveText> liveText(const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& shapes, std::size_t s,
                                                  jitnodes::Network*& network) {
                const std::string key(shapes[s].key);
                const std::vector<jitnodes::Node*> nodes = instances_->nodesOf(key);
                jitnodes::Node* const glyphs = nodes.empty() ? nullptr : nodes.back();
                const std::string whole = key.substr(0, key.find('#'));
                if (glyphs == nullptr || glyphs->typeName() != glyphsNodeType || outlinedTexts_.count(whole) != 0) {
                    return std::nullopt;
                }
                network = nodes.size() > 1 ? nodes[nodes.size() - 2]->childNetwork() : root_;
                std::optional<svg::LiveText> live = svg::liveTextAt(*network, glyphs->id(), geo, shapes, s);
                if (!live) {
                    outlinedTexts_.insert(whole);
                }
                return live;
            }

            // The <symbol> of an instance's picture, written when it is the first with it; its id.
            std::string symbolOf(const InstanceShapes::Place& place, const jitnodes::Geometry& geo, const ArtworkPainter::EffectMap& effects) {
                const auto known = symbolIds_.find(place.drawing);
                if (known != symbolIds_.end()) {
                    return known->second;
                }
                const std::string id = uniqueId(place.symbol->name());
                symbolIds_[place.drawing] = id;
                std::vector<OpenGroup> around;
                around.swap(open_);
                const bool leaveOut = std::exchange(leaveOutOutside_, false);
                open_.push_back(OpenGroup{place.symbol});
                std::string inside;
                writeShapes(geo, effects, place.first, place.last, place.depth + 1, place.frame, inside);
                closeGroups(1, inside);
                open_.swap(around);
                leaveOutOutside_ = leaveOut;
                const std::string label = objectLabel(*place.symbol);
                symbols_ += "    <symbol id=\"" + svg::escapeXml(id) + "\"" +
                            (label != id ? " inkscape:label=\"" + svg::escapeXml(label) + "\"" : std::string()) + " overflow=\"visible\">\n" + inside + "    </symbol>\n";
                return id;
            }

            bool reachesSheet(const InstanceShapes::Place& place, const ShapeGeometry& paths, const float* strokeWidth) const {
                for (std::size_t s = place.first; s < place.last; ++s) {
                    const jitnodes::ShapeRange& shape = instances_->shapes()[s];
                    if (onSheet(paths.path(shape, 0.0, 0.0, 1.0), strokeWidth != nullptr ? double(strokeWidth[shape.first]) : 0.0)) {
                        return true;
                    }
                }
                return false;
            }

            // Shapes [begin, end); those of a symbol are in the space inside node `base` of their keys, and `frame` is the symbol's.
            void writeShapes(const jitnodes::Geometry& geo, const ArtworkPainter::EffectMap& effects, std::size_t begin, std::size_t end, std::size_t base,
                             double frame, std::string& text) {
                if (geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
                    return;
                }
                const auto column = [&](const char* name) -> const float* {
                    const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
                    return a != nullptr ? a->floats().data() : nullptr;
                };
                const float* fillR = column("fill.r");
                const float* fillG = column("fill.g");
                const float* fillB = column("fill.b");
                const float* fillA = column("fill.a");
                const float* strokeR = column("stroke.r");
                const float* strokeG = column("stroke.g");
                const float* strokeB = column("stroke.b");
                const float* strokeA = column("stroke.a");
                const float* strokeW = column("stroke.width");
                const float* evenOdd = column("fill.evenOdd");
                const float* fillStops = column("fill.intensity");
                const float* strokeStops = column("stroke.intensity");
                const auto hexAt = [](const float* r, const float* g, const float* b, const float* stops, std::size_t at) {
                    const auto channel = [&](const float* from) { return ArtworkPainter::brightened(from[at], stops != nullptr ? stops[at] : 0.0f); };
                    return svg::hexColor(channel(r), channel(g), channel(b));
                };

                const std::vector<jitnodes::ShapeRange>& shapes = instances_->shapes();
                const ShapeGeometry shapeGeometry(geo);
                const PictureColumns pictures(geo);
                PaintColumns fillPaints(geo, "fill"), strokePaints(geo, "stroke");
                const auto stopsAt = [](const float* stops, std::size_t at) { return stops != nullptr ? stops[at] : 0.0f; };
                const std::size_t outerGroups = open_.size();   // the symbol being written, which no shape opened
                for (std::size_t s = begin; s < end; ++s) {
                    if (s % 256 == 0) {
                        progress_.check();
                        progress_.set(progressStart_ + progressShare_ * float(s) / float(shapes.size()));
                    }
                    const jitnodes::ShapeRange& shape = shapes[s];
                    const std::uint32_t i = shape.first;

                    std::vector<const jitnodes::Node*> chain;
                    bool hidden = false;
                    if (!shape.key.empty()) {
                        const std::vector<jitnodes::Node*> nodes = instances_->nodesOf(std::string(shape.key));
                        for (std::size_t k = 0; k + 1 < nodes.size(); ++k) {
                            const jitnodes::Node* node = nodes[k];
                            if (node != nullptr && node->bypassed()) {
                                hidden = true;
                            }
                            chain.push_back(node);
                        }
                    }
                    if (hidden) {
                        continue;
                    }
                    if (lights::isLight(geo, shape)) {
                        continue;
                    }
                    std::optional<InstanceShapes::Place> place = useSymbols_ ? instances_->placeAt(s, end, base, frame) : std::nullopt;
                    while (place && place->ownValues) {
                        expanded_.insert(place->instance);
                        place = instances_->placeAt(s, end, place->depth + 1, place->frame);   // an instance inside it may be one of a symbol as it is
                    }
                    if (place) {
                        chain.resize(place->depth + 1);
                        s = place->last - 1;
                        if (leaveOutOutside_ && !reachesSheet(*place, shapeGeometry, strokeW)) {
                            continue;
                        }
                    }
                    BLPath path = place ? BLPath() : shapeGeometry.path(shape, 0.0, 0.0, 1.0);
                    jitnodes::Network* textNetwork = nullptr;
                    const bool along = !place && strokePaints.on(i) && strokeA != nullptr && strokeA[i] > 0.0f && strokeW != nullptr && strokeW[i] > 0.0f &&
                                       strokePaints.at(shape).gradient.alongStroke;
                    // A <text> has one box for a gradient, its letters none of their own.
                    const bool byLetter = !place && ((fillPaints.on(i) && fillPaints.at(shape).gradient.perLetter) ||
                                                     (strokePaints.on(i) && strokePaints.at(shape).gradient.perLetter));
                    const std::optional<svg::LiveText> live = liveText_ && !place && !along && !byLetter ? liveText(geo, shapes, s, textNetwork) : std::nullopt;
                    if (live) {
                        for (std::size_t glyph = s + 1; glyph < s + live->shapes; ++glyph) {
                            path.add_path(shapeGeometry.path(shapes[glyph], 0.0, 0.0, 1.0));
                        }
                        s += live->shapes - 1;
                    }
                    if (!place && shapeGeometry.hasMesh(shape)) {
                        ++meshes_;
                        if (path.is_empty()) {
                            continue;
                        }
                    }
                    if (!place && leaveOutOutside_ && !onSheet(path, strokeW != nullptr ? double(strokeW[i]) : 0.0)) {
                        continue;
                    }

                    // The containers (layers and groups) of the chain, each with the matrices of the subnets between it and the one around it.
                    std::vector<std::size_t> containers;
                    for (std::size_t k = base; k < chain.size(); ++k) {
                        if (chain[k] != nullptr && objecttree::asContainer(*chain[k]) != nullptr) {
                            containers.push_back(k);
                        }
                    }
                    Matrix2D total;
                    for (std::size_t k = chain.size(); k > 0; --k) {
                        total = total.then(matrixOf(chain[k - 1]));
                    }

                    float opacity = 1.0f;
                    int blend = 0;
                    const std::size_t pathFrom = layers_ && !containers.empty() ? containers.back() + 1 : base;
                    std::vector<std::uint64_t> places;
                    for (const jitnodes::Node* node : chain) {
                        places.push_back(ArtworkPainter::placeIn(places.empty() ? ArtworkPainter::kRootPlace : places.back(), node != nullptr ? node->uid() : 0));
                    }
                    const auto effectOf = [&](std::size_t k) -> const ArtworkPainter::Effect* {
                        const auto found = effects.find(places[k]);
                        return found != effects.end() ? &found->second : nullptr;
                    };
                    for (std::size_t k = pathFrom; k < chain.size(); ++k) {
                        if (const ArtworkPainter::Effect* effect = effectOf(k)) {
                            opacity *= effect->opacity;
                            if (effect->blend != 0) {
                                blend = effect->blend;
                            }
                            if (!layers_ && objecttree::asContainer(*chain[k]) != nullptr) {
                                flattenedEffects_ = true;
                            }
                        }
                    }

                    Matrix2D pathMatrix;
                    std::size_t depth = 0;   // how many of its containers are open
                    if (layers_) {
                        if (!total.invertible()) {
                            continue;
                        }
                        // Keep the groups already open that this shape lies in, close the rest, open its own.
                        while (depth + outerGroups < open_.size() && depth < containers.size() && chain[containers[depth]] == open_[depth + outerGroups].node) {
                            ++depth;
                        }
                        closeGroups(depth + outerGroups, text);
                        for (std::size_t g = depth; g < containers.size(); ++g) {
                            const std::size_t at = containers[g];
                            const std::size_t from = g == 0 ? base : containers[g - 1] + 1;
                            Matrix2D own;
                            for (std::size_t k = at + 1; k > from; --k) {
                                own = own.then(matrixOf(chain[k - 1]));
                            }
                            const jitnodes::Node& node = *chain[at];
                            text += std::string(open_.size() * 2 + 2, ' ') + "<g id=\"" + svg::escapeXml(uniqueId(node.name())) + "\"";
                            text += " inkscape:label=\"" + svg::escapeXml(objectLabel(node)) + "\"";
                            if (node.hasTag(layerTag)) {
                                text += " inkscape:groupmode=\"layer\"";
                            }
                            const std::string transform = svg::transformText(own, decimals_);
                            if (!transform.empty()) {
                                text += " transform=\"" + transform + "\"";
                            }
                            float groupOpacity = 1.0f;
                            int groupBlend = 0;
                            for (std::size_t k = from; k <= at; ++k) {   // an instance's are above its symbol's group
                                if (const ArtworkPainter::Effect* effect = effectOf(k)) {
                                    groupOpacity *= effect->opacity;
                                    groupBlend = effect->blend != 0 ? effect->blend : groupBlend;
                                }
                            }
                            text += effectAttributes(groupOpacity, groupBlend);
                            text += ">\n";
                            open_.push_back(OpenGroup{&node});
                        }
                        for (std::size_t k = chain.size(); k > pathFrom; --k) {
                            pathMatrix = pathMatrix.then(matrixOf(chain[k - 1]));
                        }
                    }

                    if (place) {
                        const std::string transform = svg::transformText(pathMatrix, decimals_);
                        const jitnodes::Node* object = place->depth > 0 ? chain[place->depth - 1] : nullptr;
                        const std::string id = symbolOf(*place, geo, effects);
                        text += std::string(open_.size() * 2 + 2, ' ') + "<use" + identityOf(object) + (transform.empty() ? std::string() : " transform=\"" + transform + "\"") +
                                effectAttributes(opacity, blend) + " xlink:href=\"#" + svg::escapeXml(id) + "\"/>\n";
                        continue;
                    }
                    if (path.is_empty()) {
                        continue;
                    }
                    double strokeScale = 1.0;
                    if (layers_) {
                        path.transform(toBl(total.inverse()));
                        strokeScale = std::sqrt(std::fabs(total.determinant()));
                    }

                    const jitnodes::Node* holder = nullptr;
                    for (std::size_t k = chain.size(); k > 0; --k) {
                        if (chain[k - 1] != nullptr && objecttree::asShapeObject(*chain[k - 1]) != nullptr) {
                            holder = chain[k - 1];
                            break;
                        }
                    }
                    const std::string indent(open_.size() * 2 + 2, ' ');
                    const bool filled = fillA != nullptr && fillA[i] > 0.0f && fillR != nullptr && fillG != nullptr && fillB != nullptr;
                    const bool stroked = strokeA != nullptr && strokeA[i] > 0.0f && strokeW != nullptr && strokeW[i] > 0.0f && strokeR != nullptr &&
                                         strokeG != nullptr && strokeB != nullptr;
                    std::string image;
                    if (pictures.on(i)) {
                        const bool alone = !filled && !stroked;
                        const std::string attributes = alone ? identityOf(holder) : std::string();
                        image = imageText(pictures, i, layers_ ? total.inverse() : Matrix2D(), alone ? pathMatrix : Matrix2D(), alone ? opacity : 1.0f,
                                          alone ? blend : 0, attributes, alone ? indent : indent + "  ");
                        if (image.empty()) {
                            missingPictures_.insert(std::string(shape.key));
                        }
                        if (alone) {
                            text += image;
                            continue;
                        }
                    }
                    // A picture is between its box's fill and stroke: a group of them, which has the name and the opacity.
                    // So is a stroke in pieces.
                    const bool parted = !image.empty() || along;
                    std::string element = indent + (parted ? "<g" : (live ? "<text" : "<path"));
                    if (live) {
                        pathMatrix = layers_ ? live->page.then(total.inverse()).then(pathMatrix) : live->page;
                        strokeScale = std::sqrt(std::fabs(live->page.determinant()));
                    }
                    element += identityOf(holder);
                    const std::string transform = svg::transformText(pathMatrix, decimals_);
                    if (!transform.empty()) {
                        element += " transform=\"" + transform + "\"";
                    }
                    if (parted) {
                        element += effectAttributes(opacity, blend) + ">\n";
                        opacity = 1.0f;
                        blend = 0;
                    }
                    std::string css, content;
                    std::string fillText, strokeText;
                    if (live) {
                        element += svg::fontAttributes(textNetwork->node(live->text), decimals_, css) + " xml:space=\"preserve\"";
                        std::string curve;
                        const std::string curveId = isPathKind(textNetwork->node(live->text)) ? uniqueId("textPath") : std::string();
                        content = svg::textContent(*textNetwork, live->text, decimals_, curveId, curve);
                        if (!curve.empty()) {
                            text += indent + "<defs><path id=\"" + curveId + "\" d=\"" + curve + "\"/></defs>\n";
                        }
                    } else if (!parted) {
                        element += " d=\"" + svg::pathText(path, decimals_) + "\"";
                    }
                    const Matrix2D toElement = live ? live->page.inverse() : layers_ ? total.inverse() : Matrix2D();
                    if (filled) {
                        fillText += " fill=\"" + (fillPaints.on(i) ? gradientOf(shape, fillPaints.at(shape), toElement, stopsAt(fillStops, i), !live, std::nullopt)
                                                                  : hexAt(fillR, fillG, fillB, fillStops, i)) + "\"";
                        if (fillA[i] < 1.0f) {
                            fillText += " fill-opacity=\"" + svg::formatNumber(fillA[i], 3) + "\"";
                        }
                        if (evenOdd != nullptr && evenOdd[i] != 0.0f) {
                            fillText += " fill-rule=\"evenodd\"";
                        }
                    } else {
                        fillText += " fill=\"none\"";
                    }
                    if (stroked) {
                        strokeText += " stroke=\"" + (strokePaints.on(i) && !along ? gradientOf(shape, strokePaints.at(shape), toElement, stopsAt(strokeStops, i), !live, double(strokeW[i]))
                                                                                 : hexAt(strokeR, strokeG, strokeB, strokeStops, i)) + "\"";
                        if (strokeA[i] < 1.0f) {
                            strokeText += " stroke-opacity=\"" + svg::formatNumber(strokeA[i], 3) + "\"";
                        }
                        const double width = strokeScale > 0.0 ? double(strokeW[i]) / strokeScale : double(strokeW[i]);
                        strokeText += " stroke-width=\"" + svg::formatNumber(width, (std::max)(decimals_, 3)) + "\"";
                        if (live ? !isSimilarity(live->page) : layers_ && !isSimilarity(total)) {
                            ++stretchedStrokes_;
                        }
                    }
                    if (parted) {
                        const std::string part = indent + "  <path d=\"" + svg::pathText(path, decimals_) + "\"";
                        text += element + (filled ? part + fillText + "/>\n" : std::string()) + image +
                                (along     ? piecesText(strokePaints.at(shape).gradient, path, strokeScale > 0.0 ? double(strokeW[i]) / strokeScale : double(strokeW[i]),
                                                        strokeA[i], stopsAt(strokeStops, i), indent + "  ")
                                 : stroked ? part + " fill=\"none\"" + strokeText + "/>\n"
                                           : std::string()) + indent + "</g>\n";
                        continue;
                    }
                    element += fillText + strokeText + effectAttributes(opacity, blend, css);
                    element += live ? ">" + content + "</text>\n" : std::string("/>\n");
                    text += element;
                }
            }

            // What a fill or stroke with this gradient says: url(#id), its definition written when it is the first like it. `toElement` leads from
            // the page to the element's own space; `boxed` when the element's box is the shape's; `width` is a stroke's, on the page; a fill has none.
            std::string gradientOf(const jitnodes::ShapeRange& shape, const PaintColumns::Placed& placed, const Matrix2D& toElement, float intensity, bool boxed,
                                   const std::optional<double>& width) {
                const Gradient& gradient = placed.gradient;
                const Gradient::Stops stops = gradient.drawnStops(intensity);
                if (placed.flat) {
                    return svg::hexColor(stops.back().r, stops.back().g, stops.back().b);
                }
                if (gradient.kind == Gradient::Kind::Points || gradient.kind == Gradient::Kind::Conic || gradient.kind == Gradient::Kind::Function) {
                    return pictureOf(shape, placed, toElement, intensity, width);
                }
                constexpr int kFine = 6;
                const int fine = (std::max)(decimals_, kFine);
                const Matrix2D toOwn = fromBl(placed.toPage).then(toElement);
                const double w = placed.box.x1 - placed.box.x0, h = placed.box.y1 - placed.box.y0, size = (std::max)(w, h);
                const double slack = 1e-5 * (std::fabs(toOwn.a) + std::fabs(toOwn.d));
                const bool byBox = boxed && !placed.ofText && gradient.axis != Gradient::Axis::User && w > 1e-6 && h > 1e-6 && toOwn.a > 0.0 && toOwn.d > 0.0 &&
                                   std::fabs(toOwn.b) <= slack && std::fabs(toOwn.c) <= slack;
                BLPoint start = placed.start, end = placed.end, focus = placed.focus();
                Matrix2D transform = fromBl(placed.lean);
                if (byBox) {
                    const double dx = std::fabs(end.x - start.x), dy = std::fabs(end.y - start.y);
                    const bool straight = gradient.kind == Gradient::Kind::Linear && gradient.skew == 0.0 && (std::min)(dx, dy) < 1e-9 * size;
                    const BLPoint unit = straight ? BLPoint(w, h) : BLPoint(size, size);
                    const auto share = [&](const BLPoint& p) { return BLPoint((p.x - placed.box.x0) / unit.x, (p.y - placed.box.y0) / unit.y); };
                    start = share(start);
                    end = share(end);
                    focus = share(focus);
                    // In shares of the longer side, as a box that is not square would lean what lies across the axis.
                    transform = straight ? Matrix2D()
                                         : Matrix2D{unit.x, 0.0, 0.0, unit.y, placed.box.x0, placed.box.y0}.then(transform).then(
                                               Matrix2D{w, 0.0, 0.0, h, placed.box.x0, placed.box.y0}.inverse());
                } else {
                    transform = transform.then(toOwn);
                }
                const auto number = [fine](const char* name, double value) { return std::string(" ") + name + "=\"" + svg::formatNumber(value, fine) + "\""; };
                std::string text;
                const bool radial = gradient.kind == Gradient::Kind::Radial;
                if (radial) {
                    text += number("cx", start.x) + number("cy", start.y) + number("r", std::hypot(end.x - start.x, end.y - start.y));
                    text += gradient.focusX != 0.0 || gradient.focusY != 0.0 ? number("fx", focus.x) + number("fy", focus.y) : std::string();
                } else {
                    text += number("x1", start.x) + number("y1", start.y) + number("x2", end.x) + number("y2", end.y);
                }
                text += byBox ? " gradientUnits=\"objectBoundingBox\"" : " gradientUnits=\"userSpaceOnUse\"";
                const double off = std::fabs(transform.a - 1.0) + std::fabs(transform.b) + std::fabs(transform.c) + std::fabs(transform.d - 1.0);
                if (off > 1e-7 || std::fabs(transform.e) + std::fabs(transform.f) > 1e-7) {
                    std::string matrix;
                    for (const double value : {transform.a, transform.b, transform.c, transform.d, transform.e, transform.f}) {
                        matrix += (matrix.empty() ? "" : " ") + svg::formatNumber(value, fine);
                    }
                    text += " gradientTransform=\"matrix(" + matrix + ")\"";
                }
                if (gradient.spread != Gradient::Spread::Pad) {
                    text += gradient.spread == Gradient::Spread::Repeat ? " spreadMethod=\"repeat\"" : " spreadMethod=\"reflect\"";
                }
                text += ">\n";
                for (const GradientStop& stop : stops) {
                    text += "      <stop offset=\"" + svg::formatNumber(stop.offset, 5) + "\" stop-color=\"" + svg::hexColor(stop.r, stop.g, stop.b) + "\"" +
                            (stop.a < 1.0f ? " stop-opacity=\"" + svg::formatNumber(stop.a, 3) + "\"" : std::string()) + "/>\n";
                }
                const std::string element = radial ? "radialGradient" : "linearGradient";
                std::string& id = gradientIds_[element + text];
                if (id.empty()) {
                    id = uniqueId("gradient");
                    gradients_ += "    <" + element + " id=\"" + id + "\"" + text + "    </" + element + ">\n";
                }
                return "url(#" + id + ")";
            }

            // A point or conic gradient or a function paint, which SVG has nothing for: a pattern of one tile, larger than what it paints, with the gradient drawn into it. The
            // mean of its colours is for programs that draw no patterns.
            std::string pictureOf(const jitnodes::ShapeRange& shape, const PaintColumns::Placed& placed, const Matrix2D& toElement, float intensity,
                                  const std::optional<double>& width) {
                const double scale = placed.pageScale();
                const Gradient::DrawnPicture drawn =
                    placed.gradient.drawnPicture(placed.box, placed.marginFor(width.value_or(0.0)), pixelsPerPoint_ * scale, true, intensity, BL_FORMAT_PRGB32);
                const auto number = [this](double value) { return svg::formatNumber(value, (std::max)(decimals_, 6)); };
                const Matrix2D toOwn = fromBl(placed.toPage).then(toElement);
                // What is in a tile goes by the tile's corner.
                const std::string size = " width=\"" + number(drawn.area.x1 - drawn.area.x0) + "\" height=\"" + number(drawn.area.y1 - drawn.area.y0) + "\"";
                const std::string place = " x=\"" + number(drawn.area.x0) + "\" y=\"" + number(drawn.area.y0) + "\"" + size;
                std::string matrix;
                for (const double value : {toOwn.a, toOwn.b, toOwn.c, toOwn.d, toOwn.e, toOwn.f}) {
                    matrix += (matrix.empty() ? "" : " ") + number(value);
                }
                float mean[3] = {0.0f, 0.0f, 0.0f};
                for (const GradientStop& stop : placed.gradient.stops) {
                    const float channels[3] = {stop.r, stop.g, stop.b};
                    for (int c = 0; c < 3; ++c) {
                        mean[c] += ArtworkPainter::brightened(channels[c], intensity) / float(placed.gradient.stops.size());
                    }
                }
                if (placed.gradient.kind == Gradient::Kind::Function) {
                    const GradientStop all = drawn.mean();
                    mean[0] = all.r;
                    mean[1] = all.g;
                    mean[2] = all.b;
                }
                const std::string fallback = svg::hexColor(mean[0], mean[1], mean[2]);
                const std::string key = "pattern" + place + matrix + " " + std::to_string(intensity) + " " + placed.gradient.text();
                std::string& id = gradientIds_[key];
                if (id.empty()) {
                    progress_.check();
                    const std::string png = encodePng(drawn.image);
                    if (png.empty()) {
                        return fallback;
                    }
                    id = uniqueId(placed.gradient.kind == Gradient::Kind::Conic ? "conic" : placed.gradient.kind == Gradient::Kind::Function ? "function" : "points");
                    gradients_ += "    <pattern id=\"" + id + "\" patternUnits=\"userSpaceOnUse\"" + place + " patternTransform=\"matrix(" + matrix + ")\">\n      <image" + size +
                                  " preserveAspectRatio=\"none\" xlink:href=\"data:image/png;base64," + encodeBase64(png) + "\"/>\n    </pattern>\n";
                }
                const std::string shapeKey(shape.key);
                asPictures_.add(placed.gradient.kind == Gradient::Kind::Conic      ? DrawnPictures::Kind::ConicGradient
                                : placed.gradient.kind == Gradient::Kind::Function ? DrawnPictures::Kind::FunctionPaint
                                                                                   : DrawnPictures::Kind::PointGradient,
                                   width ? DrawnPictures::Part::Stroke : DrawnPictures::Part::Fill, instances_->nodesOf(shapeKey), shapeKey);
                return "url(#" + id + ") " + fallback;
            }

            // A stroke coloured along its length, which SVG has nothing for.
            std::string piecesText(const Gradient& gradient, const BLPath& path, double width, float alpha, float intensity, const std::string& indent) {
                ++strokesInPieces_;
                const bool opaque = alpha >= 1.0f && std::all_of(gradient.stops.begin(), gradient.stops.end(), [](const GradientStop& stop) { return stop.a >= 1.0f; });
                const auto number = [this](double value) { return svg::formatNumber(value, (std::max)(decimals_, 3)); };
                std::string text = indent + "<g fill=\"none\" stroke-width=\"" + number(width) + "\">\n";
                for (const Gradient::Piece& piece : gradient.piecesAlong(path, 0.5, opaque ? 0.35 : 0.0, intensity)) {
                    const std::string color = svg::hexColor(piece.color.r, piece.color.g, piece.color.b);
                    const float clear = piece.color.a * alpha;
                    if (piece.disc) {
                        text += opaque ? indent + "  <circle cx=\"" + number(piece.from.x) + "\" cy=\"" + number(piece.from.y) + "\" r=\"" + number(width * 0.5) +
                                             "\" fill=\"" + color + "\"/>\n"
                                       : std::string();
                        continue;
                    }
                    text += indent + "  <path d=\"M" + number(piece.from.x) + " " + number(piece.from.y) + "L" + number(piece.to.x) + " " + number(piece.to.y) +
                            "\" stroke=\"" + color + "\"" + (clear < 1.0f ? " stroke-opacity=\"" + svg::formatNumber(clear, 3) + "\"" : std::string()) + "/>\n";
                }
                return text + indent + "</g>\n";
            }

            // The id and label attributes of an object's element.
            std::string identityOf(const jitnodes::Node* holder) {
                if (holder == nullptr) {
                    return std::string();
                }
                const std::string label = objectLabel(*holder);
                return " id=\"" + svg::escapeXml(uniqueId(holder->name())) + "\"" +
                       (label != holder->name() ? " inkscape:label=\"" + svg::escapeXml(label) + "\"" : std::string());
            }

            // The <image> of a picture's box, with a clip path before it for a cropped one; empty when the picture is missing. `toOwn` leads
            // from the page to the space the element's `transform` is written on.
            std::string imageText(const PictureColumns& pictures, std::uint32_t primitive, const Matrix2D& toOwn, const Matrix2D& transform, float opacity,
                                  int blend, const std::string& attributes, const std::string& indent) {
                const PictureColumns::Fill fill = pictures.at(primitive);
                const PictureHandle picture = pictures::find(fill.key);
                const std::optional<BLMatrix2D> unit = pictures.placeOf(primitive, 1.0, 1.0);
                if (picture == nullptr || !unit) {
                    return std::string();
                }
                progress_.check();
                const bool linked = linkPictures_ && !picture->path().empty() && svg::shownByBrowsers(picture->extension());
                const std::string href = linked ? svg::linkTo(picture->path(), folder_) : svg::dataUri(*picture);
                if (href.empty()) {
                    return std::string();
                }
                const Matrix2D place = Matrix2D{unit->m00, unit->m01, unit->m10, unit->m11, unit->m20, unit->m21}.then(toOwn);
                const double w = std::hypot(place.a, place.b), h = std::hypot(place.c, place.d);
                const bool upright = place.a > 0.0 && place.d > 0.0 && std::fabs(place.b) < 1e-4 * w && std::fabs(place.c) < 1e-4 * h;
                const BLRect box = upright ? BLRect(place.e, place.f, w, h) : BLRect(0.0, 0.0, w, h);
                const Matrix2D whole = upright ? transform : Matrix2D{place.a / w, place.b / w, place.c / h, place.d / h, place.e, place.f}.then(transform);
                const auto rectangle = [this](const BLRect& r) {
                    return " x=\"" + svg::formatNumber(r.x, decimals_) + "\" y=\"" + svg::formatNumber(r.y, decimals_) + "\" width=\"" +
                           svg::formatNumber(r.w, decimals_) + "\" height=\"" + svg::formatNumber(r.h, decimals_) + "\"";
                };
                std::string text;
                std::string element = indent + "<image" + attributes;
                const BLBox& part = fill.part;
                if (part.x0 > 0.0 || part.y0 > 0.0 || part.x1 < 1.0 || part.y1 < 1.0) {
                    const std::string id = uniqueId("crop");
                    text = indent + "<clipPath id=\"" + id + "\"><rect" +
                           rectangle(BLRect(box.x + part.x0 * w, box.y + part.y0 * h, (part.x1 - part.x0) * w, (part.y1 - part.y0) * h)) + "/></clipPath>\n";
                    element += " clip-path=\"url(#" + id + ")\"";
                }
                const std::string matrix = svg::transformText(whole, decimals_);
                if (!matrix.empty()) {
                    element += " transform=\"" + matrix + "\"";
                }
                element += rectangle(box) + " preserveAspectRatio=\"none\"";
                if (!fill.smooth) {
                    element += " image-rendering=\"pixelated\"";
                }
                return text + element + effectAttributes(opacity * float(fill.opacity), blend) + " xlink:href=\"" + svg::escapeXml(href) + "\"/>\n";
            }

            void writeSplats(const jitnodes::Geometry& geo, const BLRect& sheet, std::string& text) {
                if (!ArtworkPainter::hasSplats(geo)) {
                    return;
                }
                if (!splatsAsImage_) {
                    splatsLeftOut_ = true;
                    return;
                }
                progress_.check();
                // At most 4096 pixels a side.
                const double scale = (std::min)(pixelsPerPoint_, 4096.0 / (std::max)({sheet.w, sheet.h, 1.0}));
                const int w = (std::max)(1, int(std::ceil(sheet.w * scale)));
                const int h = (std::max)(1, int(std::ceil(sheet.h * scale)));
                BLImage image(w, h, BL_FORMAT_PRGB32);
                {
                    BLContext ctx(image);
                    ctx.clear_all();
                    ArtworkPainter::paintSplats(ctx, geo, sheet, -sheet.x * scale, -sheet.y * scale, scale);
                    ctx.end();
                }
                if (leaveOutOutside_ && isBlank(image)) {
                    return;
                }
                const std::string png = encodePng(image);
                if (png.empty()) {
                    splatsLeftOut_ = true;
                    return;
                }
                text += "  <image id=\"" + uniqueId("splats") + "\" x=\"" + svg::formatNumber(sheet.x, decimals_) + "\" y=\"" + svg::formatNumber(sheet.y, decimals_) +
                        "\" width=\"" + svg::formatNumber(sheet.w, decimals_) + "\" height=\"" + svg::formatNumber(sheet.h, decimals_) + "\" preserveAspectRatio=\"none\" xlink:href=\"data:image/png;base64," +
                        encodeBase64(png) + "\"/>\n";
                asPictures_.addSplats();
            }

            std::string metadataBlock() const {
                const DocumentMetadata& meta = document_.metadata();
                const bool withLocation = location_ && meta.location.has_value();
                const bool any = !meta.title.empty() || !meta.authors.empty() || !meta.description.empty() || !meta.keywords.empty() ||
                                 !meta.copyright.empty() || !meta.licence.empty() || !meta.created.empty() || withLocation;
                if (!any) {
                    return std::string();
                }
                std::string text;
                if (!meta.title.empty()) {
                    text += "  <title>" + svg::escapeXml(meta.title) + "</title>\n";
                }
                if (!meta.description.empty()) {
                    text += "  <desc>" + svg::escapeXml(meta.description) + "</desc>\n";
                }
                text += "  <metadata>\n    <rdf:RDF>\n      <cc:Work rdf:about=\"\">\n";
                const std::string in = "        ";
                text += in + "<dc:format>image/svg+xml</dc:format>\n";
                text += in + "<dc:type rdf:resource=\"http://purl.org/dc/dcmitype/StillImage\"/>\n";
                if (!meta.title.empty()) {
                    text += in + "<dc:title>" + svg::escapeXml(meta.title) + "</dc:title>\n";
                }
                if (!meta.description.empty()) {
                    text += in + "<dc:description>" + svg::escapeXml(meta.description) + "</dc:description>\n";
                }
                for (const std::string& author : meta.authors) {
                    text += in + "<dc:creator><cc:Agent><dc:title>" + svg::escapeXml(author) + "</dc:title></cc:Agent></dc:creator>\n";
                }
                if (!meta.keywords.empty()) {
                    text += in + "<dc:subject><rdf:Bag>";
                    for (const std::string& keyword : meta.keywords) {
                        text += "<rdf:li>" + svg::escapeXml(keyword) + "</rdf:li>";
                    }
                    text += "</rdf:Bag></dc:subject>\n";
                }
                if (!meta.copyright.empty()) {
                    text += in + "<dc:rights><cc:Agent><dc:title>" + svg::escapeXml(meta.copyright) + "</dc:title></cc:Agent></dc:rights>\n";
                }
                if (!meta.licence.empty()) {
                    const bool link = meta.licence.find("://") != std::string::npos && meta.licence.find(' ') == std::string::npos;
                    if (link) {
                        text += in + "<cc:license rdf:resource=\"" + svg::escapeXml(meta.licence) + "\"/>\n";
                    } else {
                        text += in + "<cc:license>" + svg::escapeXml(meta.licence) + "</cc:license>\n";
                    }
                }
                if (!meta.created.empty()) {
                    text += in + "<dc:date>" + svg::escapeXml(meta.created) + "</dc:date>\n";
                }
                if (withLocation) {
                    const GeoLocation& location = *meta.location;
                    if (!location.placeName.empty()) {
                        text += in + "<dc:coverage>" + svg::escapeXml(location.placeName) + "</dc:coverage>\n";
                    }
                    text += in + "<geo:Point><geo:lat>" + svg::formatNumber(location.latitude, 7) + "</geo:lat><geo:long>" +
                            svg::formatNumber(location.longitude, 7) + "</geo:long>";
                    if (location.altitude) {
                        text += "<geo:alt>" + svg::formatNumber(*location.altitude, 3) + "</geo:alt>";
                    }
                    text += "</geo:Point>\n";
                }
                text += "      </cc:Work>\n    </rdf:RDF>\n  </metadata>\n";
                return text;
            }

            const SketchDocument& document_;
            TaskProgress& progress_;
            int frame_ = -1;
            bool layers_ = true;
            bool splatsAsImage_ = true;
            bool liveText_ = false;
            bool metadata_ = true;
            bool location_ = false;
            int decimals_ = 3;
            BLRect sheet_{0.0, 0.0, 0.0, 0.0};   // the artboard being written, with its bleed
            bool leaveOutOutside_ = false;       // several artboards: a file has only the shapes that reach its own
            float progressStart_ = 0.1f;
            float progressShare_ = 0.8f;
            jitnodes::Network* root_ = nullptr;
            std::optional<InstanceShapes> instances_;   // of the page being written
            bool useSymbols_ = false;
            double symbolFrame_ = 0.0;
            std::map<std::size_t, std::string> symbolIds_;   // by InstanceShapes::Place::drawing
            std::string symbols_;                            // the <symbol>s written so far
            std::string gradients_;                          // and the gradients
            std::map<std::string, std::string> gradientIds_; // by what they say
            int strokesInPieces_ = 0;
            DrawnPictures asPictures_;
            double pixelsPerPoint_ = 2.0;            // of what is drawn as a picture
            std::set<const jitnodes::Node*> expanded_;       // the instances with values of their own
            std::set<std::string> outlinedTexts_;   // shape keys of texts a <text> cannot say
            std::set<std::string> ids_;
            std::vector<OpenGroup> open_;
            int stretchedStrokes_ = 0;
            std::set<std::string> missingPictures_;   // their shapes
            bool linkPictures_ = false;
            std::string folder_;                     // of the file written
            bool flattenedEffects_ = false;
            bool splatsLeftOut_ = false;
            std::size_t meshes_ = 0;   // left out
        };

    }

    std::vector<FormatOption> SvgFormat::exportOptions() const {
        return {
            {"frame", "Frame", "The frame to write, -1 for the current one.", OptionValue(-1), {}},
            {"artboard", "Artboard", "active: the active artboard; each: a file for every artboard, named by fileName.",
             OptionValue(std::string("active")), {"active", "each"}, {"The active artboard", "Each artboard, a file each"}},
            {"fileName", "File names", "The files' names with artboard=each: {doc} is the name exported to, {artboard} the artboard's.",
             OptionValue(std::string("{doc}-{artboard}")), {}, {}},
            {"structure", "Structure", "layers: a group per layer and group with its transform; flat: every shape on the page.",
             OptionValue(std::string("layers")), {"layers", "flat"}, {"Keep layers and groups", "Flatten"}},
            {"effects", "Splats", "image: splats drawn into a picture over the shapes; omit: left out.", OptionValue(std::string("image")),
             {"image", "omit"}, {"Draw splats as a picture", "Leave splats out"}},
            {Exporter::kPictureResolution, "Picture resolution", "Pixels to the inch of what is drawn as a picture as SVG has nothing for it (36 to 1200).",
             OptionValue(Exporter::kDefaultResolution), {}},
            {"images", "Images", "embed: every picture is in the file; link: images linked to a file stay links to it.", OptionValue(std::string("embed")),
             {"embed", "link"}, {"Put pictures in the file", "Keep links to picture files"}},
            {"text", "Text", "outlines: the letters as paths, the same everywhere; live: <text>, drawn in the viewer's own copy of the font.",
             OptionValue(std::string("outlines")), {"outlines", "live"}, {"Convert text to outlines", "Keep text as text"}},
            {"symbols", "Symbols", "expand: every instance as a copy of its shapes; use: <symbol> and <use>, with an instance that has values of its own as a copy "
             "(with structure=layers).", OptionValue(std::string("expand")), {"expand", "use"}, {"Copy each instance's shapes", "Write symbols and uses"}},
            {"metadata", "Metadata", "Write the title, description and Dublin Core metadata.", OptionValue(true), {}},
            {"includeLocation", "Include location", "Write the document's location with the metadata.", OptionValue(false), {}},
            {"precision", "Precision", "Decimals of the coordinates (0 to 8).", OptionValue(3), {}},
        };
    }

    IoResult SvgFormat::write(const SketchDocument& document, const FormatOptions& options, std::string& out, TaskProgress& progress) {
        std::vector<std::string> texts;
        IoResult result = SvgWriter(document, options, progress).write(texts, false);
        if (result.ok) {
            out = std::move(texts.front());
        }
        return result;
    }

    std::vector<std::string> SvgFormat::parts(const SketchDocument& document, const FormatOptions& options) const {
        std::vector<std::string> names;
        if (options.get<std::string>("artboard", "active") == "each") {
            for (const jitnodes::NodeId id : artboards::idsOf(document.network())) {
                names.push_back(objectLabel(document.network().node(id)));
            }
        }
        return names;
    }

    IoResult SvgFormat::writeParts(const SketchDocument& document, const FormatOptions& options, std::vector<std::string>& out, TaskProgress& progress) {
        return SvgWriter(document, options, progress).write(out, true);
    }

}
