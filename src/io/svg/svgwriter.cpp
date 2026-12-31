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
                if (flattenedEffects_) {
                    result.warnings.push_back("opacity and blend of layers and groups put on each shape (flat structure)");
                }
                if (splatsWritten_) {
                    result.warnings.push_back("splats drawn into a picture (<image>)");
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
                    std::string shapes;
                    writeShapes(*page.geometry, page.effects, 0, instances_->shapes().size(), 0, symbolFrame_, shapes);
                    closeGroups(0, shapes);
                    if (!symbols_.empty()) {
                        text += "  <defs>\n" + symbols_ + "  </defs>\n";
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
                    const std::optional<svg::LiveText> live = liveText_ && !place ? liveText(geo, shapes, s, textNetwork) : std::nullopt;
                    if (live) {
                        for (std::size_t glyph = s + 1; glyph < s + live->shapes; ++glyph) {
                            path.add_path(shapeGeometry.path(shapes[glyph], 0.0, 0.0, 1.0));
                        }
                        s += live->shapes - 1;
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
                    const bool parted = !image.empty();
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
                    if (filled) {
                        fillText += " fill=\"" + hexAt(fillR, fillG, fillB, fillStops, i) + "\"";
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
                        strokeText += " stroke=\"" + hexAt(strokeR, strokeG, strokeB, strokeStops, i) + "\"";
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
                                (stroked ? part + " fill=\"none\"" + strokeText + "/>\n" : std::string()) + indent + "</g>\n";
                        continue;
                    }
                    element += fillText + strokeText + effectAttributes(opacity, blend, css);
                    element += live ? ">" + content + "</text>\n" : std::string("/>\n");
                    text += element;
                }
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
                // Two pixels to the point, at most 4096 pixels a side.
                const double scale = (std::min)(2.0, 4096.0 / (std::max)({sheet.w, sheet.h, 1.0}));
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
                splatsWritten_ = true;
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
            std::set<const jitnodes::Node*> expanded_;       // the instances with values of their own
            std::set<std::string> outlinedTexts_;   // shape keys of texts a <text> cannot say
            std::set<std::string> ids_;
            std::vector<OpenGroup> open_;
            int stretchedStrokes_ = 0;
            std::set<std::string> missingPictures_;   // their shapes
            bool linkPictures_ = false;
            std::string folder_;                     // of the file written
            bool flattenedEffects_ = false;
            bool splatsWritten_ = false;
            bool splatsLeftOut_ = false;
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
