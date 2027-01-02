#include "curvy/io/pdf/pdfcalculator.h"
#include "curvy/io/pdf/pdfformat.h"

#include "curvy/base/utf8.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/paintcolumns.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/instanceshapes.h"
#include "curvy/io/pdf/pdfimage.h"
#include "curvy/io/pdf/pdfobjects.h"
#include "curvy/io/svg/svgsyntax.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <newui/imagedecode.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    namespace {

        using Effect = ArtworkPainter::Effect;

        std::string num(double value, int decimals = 4) {
            if (!std::isfinite(value)) {
                return "0";
            }
            char buffer[400];
            const std::to_chars_result end = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, decimals);
            std::string text(buffer, end.ptr);
            text.erase(text.find_last_not_of('0') + 1);
            if (!text.empty() && text.back() == '.') {
                text.pop_back();
            }
            return text.empty() || text == "-0" ? std::string("0") : text;
        }

        std::string reference(int id) {
            return std::to_string(id) + " 0 R";
        }

        // A text string: as it is when it is ASCII, else UTF-16 with its byte order mark.
        std::string textString(const std::string& utf8) {
            const bool ascii = std::all_of(utf8.begin(), utf8.end(), [](char c) { return c >= ' ' && c <= '~'; });
            if (ascii) {
                std::string out = "(";
                for (const char c : utf8) {
                    if (c == '(' || c == ')' || c == '\\') {
                        out += '\\';
                    }
                    out += c;
                }
                return out + ")";
            }
            std::string out = "<FEFF";
            for (const char16_t unit : utf8ToUtf16(utf8)) {
                char hex[8];
                std::snprintf(hex, sizeof(hex), "%04X", unsigned(unit) & 0xFFFFu);
                out += hex;
            }
            return out + ">";
        }

        // "2026-12-21T10:00:00Z" or "2026-12-21" as D:20261221100000Z.
        std::string dateString(const std::string& iso) {
            std::string out = "(D:";
            for (const char c : iso) {
                if ((c >= '0' && c <= '9') || c == 'Z') {
                    out += c;
                }
            }
            return out + ")";
        }

        std::string joined(const std::vector<std::string>& parts, const char* separator) {
            std::string out;
            for (const std::string& part : parts) {
                out += (out.empty() ? "" : separator) + part;
            }
            return out;
        }

        BLBox grown(const BLBox& box, double by) {
            return BLBox(box.x0 - by, box.y0 - by, box.x1 + by, box.y1 + by);
        }

        // One PDF export: the options, the page at the frame and the objects written so far. Content is in document points, y down; the
        // page's first operator turns it over.
        class PdfWriter {
        public:
            PdfWriter(const SketchDocument& document, const FormatOptions& options, TaskProgress& progress) : document_(document), progress_(progress) {
                frame_ = options.get<int>("frame", -1);
                splatsAsImage_ = options.get<std::string>("effects", "image") != "omit";
                pageColor_ = options.get<bool>("pageColor", true);
                metadata_ = options.get<bool>("metadata", true);
                location_ = options.get<bool>("includeLocation", false);
                shareSymbols_ = options.get<std::string>("symbols", "once") != "expand";
                chosen_ = options.get<std::vector<int>>("artboards", {});
                pixelsPerPoint_ = std::clamp(options.get<int>(Exporter::kPictureResolution, Exporter::kDefaultResolution), Exporter::kLeastResolution,
                                             Exporter::kMostResolution) / 72.0;
            }

            IoResult write(std::string& out) {
                progress_.set(0.0f);
                long long frame = frame_;
                if (frame < 0) {
                    frame = std::llround(document_.network().time() * document_.frameRate());
                }
                PageCopy copy(document_);
                const CookedPage cooked = copy.cookAt(frame);
                progress_.check();

                IoResult result;
                std::vector<Artboard> written;
                for (const int number : chosen_) {
                    if (number < 1 || std::size_t(number) > cooked.artboards.size()) {
                        const std::size_t count = cooked.artboards.size();
                        result.problem = "there is no artboard " + std::to_string(number) + " (the document has " + std::to_string(count) +
                                         (count == 1 ? " artboard)" : " artboards)");
                        return result;
                    }
                    written.push_back(cooked.artboards[std::size_t(number) - 1]);
                }
                if (written.empty()) {
                    written = cooked.artboards;
                }

                const int catalog = reserve();
                const int pages = reserve();
                resources_ = reserve();
                if (cooked.geometry) {
                    collectShapes(*cooked.geometry, cooked.effects, cooked.artboards);
                    instances_.emplace(copy.network(), *cooked.geometry);
                    if (shareSymbols_) {
                        findUses(*instances_, cooked.effects, 0, instances_->shapes().size(), 0, double(cooked.frame), 0);
                    }
                    leaveOutOutside();
                }

                std::string kids;
                for (std::size_t i = 0; i < written.size(); ++i) {
                    progress_.check();
                    progressStart_ = 0.5f + 0.4f * float(i) / float(written.size());
                    progressShare_ = 0.4f / float(written.size());
                    kids += (kids.empty() ? "" : " ") + reference(writePage(written[i], cooked.geometry.get(), pages));
                }
                set(pages, "<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(written.size()) + " >>");
                std::string resources = "<<";
                resources += states_.empty() ? "" : " /ExtGState << " + states_ + ">>";
                resources += patterns_.empty() ? "" : " /Pattern << " + patterns_ + ">>";
                resources += xobjects_.empty() ? "" : " /XObject << " + xobjects_ + ">>";
                set(resources_, resources + " >>");

                int info = 0;
                std::string root = "<< /Type /Catalog /Pages " + reference(pages);
                if (metadata_) {
                    info = add(infoText());
                    root += " /Metadata " + reference(addStream("/Type /Metadata /Subtype /XML", xmpText(), false));
                }
                set(catalog, root + " >>");
                std::string file = fileText(catalog, info);

                result.ok = true;
                if (outside_ > 0) {
                    result.warnings.push_back(std::to_string(outside_) + (outside_ == 1 ? " shape" : " shapes") +
                                              (cooked.artboards.size() == 1 ? " outside the page left out" : " outside every artboard left out"));
                }
                result.pictures = asPictures_;
                for (const std::string& line : asPictures_.warnings()) {
                    result.warnings.push_back(line);
                }
                if (splatsLeftOut_) {
                    result.warnings.push_back("splats left out");
                }
                if (strokesInPieces_ > 0) {
                    result.warnings.push_back(std::to_string(strokesInPieces_) + (strokesInPieces_ == 1 ? " gradient" : " gradients") +
                                              " along a stroke written as short pieces of one colour");
                }
                if (missingPictures_ > 0) {
                    result.warnings.push_back(std::to_string(missingPictures_) +
                                              (missingPictures_ == 1 ? " image whose picture is missing left out" : " images whose pictures are missing left out"));
                }
                if (meshes_ > 0) {
                    result.warnings.push_back(std::to_string(meshes_) + (meshes_ == 1 ? " mesh left out" : " meshes left out"));
                }
                out = std::move(file);
                progress_.set(1.0f);
                return result;
            }

        private:
            struct Use;
            struct Shape {
                BLPath path;
                BLBox box{0.0, 0.0, 0.0, 0.0};   // with its stroke
                bool filled = false;
                bool stroked = false;
                bool evenOdd = false;
                float fill[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                float stroke[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                double width = 0.0;
                const PaintColumns::Placed* fillPaint = nullptr;   // a gradient; the colour's alpha is then its opacity
                const PaintColumns::Placed* strokePaint = nullptr;
                float fillStops = 0.0f, strokeStops = 0.0f;        // the gradients' intensities
                PictureHandle picture;         // what fills it, between its fill and its stroke
                BLMatrix2D place;              // the unit square, y down, the whole picture fills
                double opacity = 1.0;          // the picture's own
                bool cropped = false;
                bool smooth = true;
                std::vector<Effect> effects;   // of the objects it lies in, outermost first
                std::size_t range = 0;         // which of the geometry's shapes it is
                bool outside = false;          // of every artboard
                std::vector<const Use*> uses;  // the instances it lies in that are drawn from a form, outermost first
            };

            // What several instances draw alike: a form, made of the first one's shapes.
            struct Drawing {
                std::size_t uses = 0;
                std::size_t first = 0, last = 0;   // the first one's ranges
                std::size_t effects = 0, level = 0;   // around the first one
                jitnodes::Matrix2D toPage;
                std::string form;                  // its name once written
            };
            struct Use {
                std::size_t drawing = 0;
                std::size_t effects = 0;   // how many of its shapes' effects are around it
                std::size_t level = 0;     // how many uses are around it
                jitnodes::Matrix2D toPage;
            };

            // One artboard's page object, its bleed included; the trim box is then the artboard itself.
            int writePage(const Artboard& artboard, const jitnodes::Geometry* geometry, int pages) {
                page_ = artboard;
                const BLRect box = page_.withBleed();
                std::string content = "1 0 0 -1 " + num(-box.x) + " " + num(box.y + box.h) + " cm\n4 M\n";   // 4: Blend2D's miter limit
                patternBase_ = BLMatrix2D(1.0, 0.0, 0.0, -1.0, -box.x, box.y + box.h);
                if (pageColor_) {
                    writePageColor(content);
                }
                if (geometry != nullptr) {
                    onPage_.clear();
                    for (const Shape& shape : shapes_) {
                        if (!shape.outside && touches(shape.box, box)) {
                            onPage_.push_back(&shape);
                        }
                    }
                    written_ = 0;
                    writeRange(onPage_, 0, onPage_.size(), 0, 0, content);
                    writeSplats(*geometry, content);
                }
                const std::string whole = "[0 0 " + num(box.w) + " " + num(box.h) + "]";
                std::string boxes = " /MediaBox " + whole;
                if (page_.bleed > 0.0) {
                    boxes += " /BleedBox " + whole + " /TrimBox [" + num(page_.bleed) + " " + num(page_.bleed) + " " + num(page_.bleed + page_.rect.w) + " " +
                             num(page_.bleed + page_.rect.h) + "]";
                }
                const int stream = addStream("", content);
                return add("<< /Type /Page /Parent " + reference(pages) + boxes + " /Resources " + reference(resources_) + " /Contents " +
                           reference(stream) + " /Group << /S /Transparency /CS /DeviceRGB >> >>");
            }

            static bool touches(const BLBox& box, const BLRect& sheet) {
                return box.x1 >= sheet.x && box.x0 <= sheet.x + sheet.w && box.y1 >= sheet.y && box.y0 <= sheet.y + sheet.h;
            }

            // ---- objects

            int reserve() { return add(std::string()); }
            int add(const std::string& body) {
                objects_.push_back(body);
                return int(objects_.size());
            }
            void set(int id, const std::string& body) { objects_[std::size_t(id) - 1] = body; }
            int addStream(const std::string& entries, const std::string& data, bool compress = true) {
                const std::string packed = compress ? pdf::deflated(data) : data;
                return add("<< " + entries + (compress ? " /Filter /FlateDecode" : "") + " /Length " + std::to_string(packed.size()) + " >>\nstream\n" +
                           packed + "\nendstream");
            }

            std::string addXObject(int id) {
                const std::string name = "X" + std::to_string(++xobjectCount_);
                xobjects_ += "/" + name + " " + reference(id) + " ";
                return name;
            }

            std::string stateOf(double fillAlpha, double strokeAlpha, int blend) {
                const std::vector<std::string>& blends = blendmodes::names();   // named as PDF names them
                const std::string mode = blend > 0 && std::size_t(blend) < blends.size() ? blends[std::size_t(blend)] : blends.front();
                const std::string entries = "/ca " + num(fillAlpha) + " /CA " + num(strokeAlpha) + " /BM /" + mode;
                const auto found = stateNames_.find(entries);
                if (found != stateNames_.end()) {
                    return found->second;
                }
                const std::string name = "G" + std::to_string(stateNames_.size() + 1);
                states_ += "/" + name + " " + reference(add("<< /Type /ExtGState " + entries + " >>")) + " ";
                stateNames_[entries] = name;
                return name;
            }

            // ---- shapes, drawn as ArtworkPainter::paint draws them

            void collectShapes(const jitnodes::Geometry& geo, const ArtworkPainter::EffectMap& effects, const std::vector<Artboard>& artboards) {
                if (geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
                    return;
                }
                const auto column = [&](const char* name) -> const float* {
                    const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
                    return a != nullptr ? a->floats().data() : nullptr;
                };
                const float* fill[4] = {column("fill.r"), column("fill.g"), column("fill.b"), column("fill.a")};
                const float* stroke[4] = {column("stroke.r"), column("stroke.g"), column("stroke.b"), column("stroke.a")};
                const float* width = column("stroke.width");
                const float* evenOdd = column("fill.evenOdd");
                const float* fillStops = column("fill.intensity");
                const float* strokeStops = column("stroke.intensity");
                const auto colorAt = [](const float* const (&from)[4], const float* stops, std::size_t i, float (&to)[4]) {
                    for (int c = 0; c < 4; ++c) {
                        if (from[c] == nullptr) {
                            return false;
                        }
                        to[c] = std::clamp(c < 3 && stops != nullptr ? ArtworkPainter::brightened(from[c][i], stops[i]) : from[c][i], 0.0f, 1.0f);
                    }
                    return to[3] > 0.0f;
                };

                const ShapeGeometry shapeGeometry(geo);
                const std::vector<jitnodes::ShapeRange> ranges = geo.shapes();
                const PictureColumns pictures(geo);
                fills_.emplace(geo, "fill");
                strokes_.emplace(geo, "stroke");
                const auto gradientAt = [](PaintColumns& paints, const jitnodes::ShapeRange& range, const float* stops, float (&color)[4], float& intensity) {
                    const PaintColumns::Placed* const placed = paints.on(range.first) ? &paints.at(range) : nullptr;
                    intensity = stops != nullptr ? stops[range.first] : 0.0f;
                    if (placed == nullptr || !placed->flat) {
                        return placed;
                    }
                    const GradientStop last = placed->gradient.drawnStops(intensity).back();
                    const float values[] = {last.r, last.g, last.b, last.a * color[3]};
                    for (int c = 0; c < 4; ++c) {
                        color[c] = std::clamp(values[c], 0.0f, 1.0f);
                    }
                    return static_cast<const PaintColumns::Placed*>(nullptr);
                };
                for (std::size_t s = 0; s < ranges.size(); ++s) {
                    if (s % 256 == 0) {
                        progress_.check();
                        progress_.set(0.1f + 0.4f * float(s) / float(ranges.size()));
                    }
                    const std::size_t i = ranges[s].first;
                    Shape shape;
                    if (pictures.on(std::uint32_t(i))) {
                        const PictureColumns::Fill fillWith = pictures.at(std::uint32_t(i));
                        const std::optional<BLMatrix2D> place = pictures.placeOf(std::uint32_t(i), 1.0, 1.0);
                        shape.picture = place ? pictures::find(fillWith.key) : nullptr;
                        if (shape.picture != nullptr) {
                            const BLBox& part = fillWith.part;
                            shape.place = *place;
                            shape.opacity = fillWith.opacity;
                            shape.smooth = fillWith.smooth;
                            shape.cropped = part.x0 > 0.0 || part.y0 > 0.0 || part.x1 < 1.0 || part.y1 < 1.0;
                        } else {
                            ++missingPictures_;
                        }
                    }
                    shape.filled = colorAt(fill, fillStops, i, shape.fill);
                    shape.stroked = colorAt(stroke, strokeStops, i, shape.stroke) && width != nullptr && width[i] > 0.0f;
                    shape.fillPaint = shape.filled ? gradientAt(*fills_, ranges[s], fillStops, shape.fill, shape.fillStops) : nullptr;
                    shape.strokePaint = shape.stroked ? gradientAt(*strokes_, ranges[s], strokeStops, shape.stroke, shape.strokeStops) : nullptr;
                    shape.width = shape.stroked ? double(width[i]) : 0.0;
                    shape.evenOdd = evenOdd != nullptr && evenOdd[i] != 0.0f;
                    shape.path = shapeGeometry.path(ranges[s], 0.0, 0.0, 1.0);
                    meshes_ += shapeGeometry.hasMesh(ranges[s]) ? 1 : 0;
                    if ((!shape.filled && !shape.stroked && shape.picture == nullptr) || shape.path.is_empty() || shape.path.get_bounding_box(&shape.box) != BL_SUCCESS) {
                        continue;
                    }
                    shape.box = grown(shape.box, shape.width * 2.0);   // as far as a miter reaches
                    shape.range = s;
                    shape.outside = std::none_of(artboards.begin(), artboards.end(), [&](const Artboard& one) { return touches(shape.box, one.withBleed()); });
                    outside_ += shape.outside ? 1 : 0;
                    if (!effects.empty()) {
                        shape.effects = ArtworkPainter::effectsOfKey(std::string(ranges[s].key), effects);
                    }
                    shapes_.push_back(std::move(shape));
                }
            }

            // The shapes of ranges [first, last).
            std::pair<std::size_t, std::size_t> shapesOf(std::size_t first, std::size_t last) const {
                const auto before = [](const Shape& shape, std::size_t range) { return shape.range < range; };
                const auto from = std::lower_bound(shapes_.begin(), shapes_.end(), first, before);
                return {std::size_t(from - shapes_.begin()), std::size_t(std::lower_bound(from, shapes_.end(), last, before) - shapes_.begin())};
            }

            // Notes the instances among ranges [first, last), those inside a symbol once, in its first instance.
            void findUses(InstanceShapes& instances, const ArtworkPainter::EffectMap& effects, std::size_t first, std::size_t last, std::size_t depth, double frame,
                          std::size_t level) {
                for (std::size_t s = first; s < last;) {
                    const std::optional<InstanceShapes::Place> place = instances.placeAt(s, last, depth, frame);
                    if (!place) {
                        ++s;
                        continue;
                    }
                    s = place->last;
                    if (place->ownValues) {
                        findUses(instances, effects, place->first, place->last, place->depth + 1, place->frame, level);
                        continue;
                    }
                    Drawing& drawing = drawings_[place->drawing];
                    ++drawing.uses;
                    Use use;
                    use.drawing = place->drawing;
                    use.level = level;
                    use.toPage = place->toPage;
                    std::uint64_t at = ArtworkPainter::kRootPlace;
                    const std::vector<std::uint32_t> uids = GraphDocument::uidsOfShapeKey(std::string(instances.shapes()[place->first].key));
                    for (std::size_t k = 0; k <= place->depth; ++k) {
                        at = ArtworkPainter::placeIn(at, uids[k]);
                        use.effects += effects.count(at);
                    }
                    uses_.push_back(use);
                    const auto [from, to] = shapesOf(place->first, place->last);
                    for (std::size_t i = from; i < to; ++i) {
                        shapes_[i].uses.push_back(&uses_.back());
                    }
                    if (place->newDrawing) {
                        drawing.first = place->first;
                        drawing.last = place->last;
                        drawing.toPage = place->toPage;
                        drawing.effects = use.effects;
                        drawing.level = level;
                        findUses(instances, effects, place->first, place->last, place->depth + 1, place->frame, level + 1);
                    }
                }
            }

            // Shapes outside every artboard are only kept in the instances forms are made of.
            void leaveOutOutside() {
                shapes_.erase(std::remove_if(shapes_.begin(), shapes_.end(), [](const Shape& shape) { return shape.outside && shape.uses.empty(); }), shapes_.end());
            }

            // The form several instances draw with; empty when nothing is in it.
            std::string formOf(Drawing& drawing) {
                if (!drawing.form.empty()) {
                    return drawing.form;
                }
                const auto [from, to] = shapesOf(drawing.first, drawing.last);
                if (from == to) {
                    return std::string();
                }
                std::vector<const Shape*> inside;
                BLBox box = shapes_[from].box;
                for (std::size_t i = from; i < to; ++i) {
                    inside.push_back(&shapes_[i]);
                    box = around(box, shapes_[i].box);
                }
                std::string text;
                const BLMatrix2D base = std::exchange(patternBase_, BLMatrix2D::make_identity());   // a pattern goes by the space of the form it is in
                writeRange(inside, 0, inside.size(), drawing.effects, drawing.level + 1, text);
                patternBase_ = base;
                const int form = addStream("/Type /XObject /Subtype /Form /BBox " + boxText(box) + " /Resources " + reference(resources_), text);
                drawing.form = addXObject(form);
                return drawing.form;
            }

            static BLBox around(const BLBox& a, const BLBox& b) {
                return BLBox((std::min)(a.x0, b.x0), (std::min)(a.y0, b.y0), (std::max)(a.x1, b.x1), (std::max)(a.y1, b.y1));
            }

            static std::string boxText(const BLBox& box) { return "[" + num(box.x0) + " " + num(box.y0) + " " + num(box.x1) + " " + num(box.y1) + "]"; }

            // `list`'s shapes [first, last) inside `depth` effects and `level` uses: a run of shapes in one object with an opacity or blend is a
            // transparency group of its own, and an instance that draws as others do is their form, put in its place.
            void writeRange(const std::vector<const Shape*>& list, std::size_t first, std::size_t last, std::size_t depth, std::size_t level, std::string& text) {
                std::size_t s = first;
                while (s < last) {
                    const Use* use = level < list[s]->uses.size() ? list[s]->uses[level] : nullptr;
                    if (use != nullptr && use->effects == depth) {
                        std::size_t end = s;
                        while (end < last && level < list[end]->uses.size() && list[end]->uses[level] == use) {
                            ++end;
                        }
                        Drawing& drawing = drawings_[use->drawing];
                        if (drawing.uses == 1) {
                            writeRange(list, s, end, depth, level + 1, text);
                        } else {
                            const std::string form = formOf(drawing);
                            const jitnodes::Matrix2D m = drawing.toPage.inverse().then(use->toPage);
                            text += form.empty() ? std::string() : "q\n" + num(m.a, 8) + " " + num(m.b, 8) + " " + num(m.c, 8) + " " + num(m.d, 8) + " " + num(m.e) + " " + num(m.f) + " cm\n/" + form + " Do\nQ\n";
                        }
                        s = end;
                        continue;
                    }
                    if (list[s]->effects.size() <= depth) {
                        writeShape(*list[s], text);
                        ++s;
                        if (++written_ % 256 == 0) {
                            progress_.check();
                            progress_.set(progressStart_ + progressShare_ * float(written_) / float(onPage_.size()));
                        }
                        continue;
                    }
                    const Effect effect = list[s]->effects[depth];
                    BLBox box = list[s]->box;
                    std::size_t end = s;
                    while (end < last && list[end]->effects.size() > depth && list[end]->effects[depth].place == effect.place) {
                        box = around(box, list[end]->box);
                        ++end;
                    }
                    if (effect.opacity > 0.0f) {
                        std::string inside;
                        const BLMatrix2D base = std::exchange(patternBase_, BLMatrix2D::make_identity());
                        writeRange(list, s, end, depth + 1, level, inside);
                        patternBase_ = base;
                        const int form = addStream("/Type /XObject /Subtype /Form /BBox " + boxText(box) + " /Group << /S /Transparency /I true >> /Resources " + reference(resources_),
                                                   inside);
                        text += "q\n/" + stateOf(effect.opacity, effect.opacity, effect.blend) + " gs\n/" + addXObject(form) + " Do\nQ\n";
                    }
                    s = end;
                }
            }

            static std::string colorText(const float (&color)[4], const char* op) {
                return num(color[0]) + " " + num(color[1]) + " " + num(color[2]) + " " + op + "\n";
            }

            void writeShape(const Shape& shape, std::string& text) {
                if (shape.picture != nullptr) {
                    Shape part = shape;
                    part.picture = nullptr;
                    part.stroked = false;
                    if (part.filled) {
                        writeShape(part, text);
                    }
                    writePicture(shape, text);
                    part.stroked = shape.stroked;
                    part.filled = false;
                    if (part.stroked) {
                        writeShape(part, text);
                    }
                    return;
                }
                if ((shape.filled && shape.fillPaint != nullptr) || (shape.stroked && shape.strokePaint != nullptr)) {
                    Shape part = shape;
                    part.fillPaint = part.strokePaint = nullptr;
                    part.stroked = false;
                    if (shape.filled && shape.fillPaint != nullptr) {
                        writeGradient(shape, false, text);
                    } else if (part.filled) {
                        writeShape(part, text);
                    }
                    part.filled = false;
                    part.stroked = shape.stroked;
                    if (shape.stroked && shape.strokePaint != nullptr) {
                        writeGradient(shape, true, text);
                    } else if (part.stroked) {
                        writeShape(part, text);
                    }
                    return;
                }
                const double fillAlpha = shape.filled ? shape.fill[3] : 1.0;
                const double strokeAlpha = shape.stroked ? shape.stroke[3] : 1.0;
                const bool faded = fillAlpha < 1.0 || strokeAlpha < 1.0;
                if (faded) {
                    text += "q\n/" + stateOf(fillAlpha, strokeAlpha, 0) + " gs\n";
                }
                if (shape.filled) {
                    text += colorText(shape.fill, "rg");
                }
                if (shape.stroked) {
                    text += colorText(shape.stroke, "RG") + num(shape.width) + " w\n";
                }
                std::string path;
                writePath(shape.path, path);
                const char* fill = shape.evenOdd ? "f*\n" : "f\n";
                if (shape.filled && shape.stroked && strokeAlpha < 1.0) {
                    text += path + fill + path + "S\n";   // a see-through stroke shows the fill below it, which B may not
                } else if (shape.filled && shape.stroked) {
                    text += path + (shape.evenOdd ? "B*\n" : "B\n");
                } else {
                    text += path + (shape.filled ? fill : "S\n");
                }
                if (faded) {
                    text += "Q\n";
                }
            }

            // ---- gradients

            static std::string numbersText(const std::vector<double>& values, int decimals = 5) {
                std::string text;
                for (const double value : values) {
                    text += (text.empty() ? "" : " ") + num(value, decimals);
                }
                return "[" + text + "]";
            }
            static std::string matrixText(const BLMatrix2D& m) {
                return num(m.m00, 8) + " " + num(m.m01, 8) + " " + num(m.m10, 8) + " " + num(m.m11, 8) + " " + num(m.m20) + " " + num(m.m21);
            }

            // How many lengths of its axis a gradient has to reach before and after its start to cover the box, which is on the page. A PDF gradient
            // only goes on with its last colours, so one that repeats is written out that often.
            static std::pair<int, int> periodsOver(const PaintColumns::Placed& placed, const BLBox& box) {
                BLMatrix2D back = placed.place();
                if (placed.gradient.spread == Gradient::Spread::Pad || placed.gradient.kind == Gradient::Kind::Conic || back.invert() != BL_SUCCESS) {
                    return {0, 1};
                }
                constexpr double kMost = 200.0;
                const bool radial = placed.gradient.kind == Gradient::Kind::Radial;
                double low = 0.0, high = 1.0;
                for (const BLPoint corner : {BLPoint(box.x0, box.y0), BLPoint(box.x1, box.y0), BLPoint(box.x0, box.y1), BLPoint(box.x1, box.y1)}) {
                    const double t = placed.gradient.offsetAt(placed.start, placed.end, back.map_point(corner));
                    low = radial ? 0.0 : (std::min)(low, t);
                    high = (std::max)(high, t);
                }
                return {int(std::floor((std::max)(low, -kMost))), int(std::ceil((std::min)(high, kMost)))};
            }

            // The stops over those periods as one function: a linear piece between each two, stitched together. `components` picks what of a stop.
            int gradientFunction(const Gradient::Stops& stops, Gradient::Spread spread, int first, int last, const std::function<std::vector<double>(const GradientStop&)>& components) {
                std::vector<std::pair<double, std::vector<double>>> points;
                for (int period = first; period < last; ++period) {
                    const bool back = spread == Gradient::Spread::Reflect && period % 2 != 0;
                    std::vector<std::pair<double, std::vector<double>>> own;
                    for (const GradientStop& stop : stops) {
                        own.emplace_back(period + (back ? 1.0 - stop.offset : stop.offset), components(stop));
                    }
                    if (back) {
                        std::reverse(own.begin(), own.end());
                    }
                    own.insert(own.begin(), {double(period), own.front().second});
                    own.emplace_back(double(period + 1), own.back().second);
                    points.insert(points.end(), own.begin(), own.end());
                }
                std::vector<int> pieces;
                std::vector<double> bounds, encode;
                for (std::size_t i = 1; i < points.size(); ++i) {
                    if (points[i].first - points[i - 1].first < 1e-5) {
                        continue;
                    }
                    if (!pieces.empty()) {
                        bounds.push_back(points[i - 1].first);
                    }
                    encode.insert(encode.end(), {0.0, 1.0});
                    pieces.push_back(add("<< /FunctionType 2 /Domain [0 1] /C0 " + numbersText(points[i - 1].second) + " /C1 " + numbersText(points[i].second) + " /N 1 >>"));
                }
                if (pieces.size() == 1 && first == 0 && last == 1) {
                    return pieces.front();
                }
                std::string functions;
                for (const int piece : pieces) {
                    functions += (functions.empty() ? "" : " ") + reference(piece);
                }
                return add("<< /FunctionType 3 /Domain " + numbersText({double(first), double(last)}) + " /Functions [" + functions + "] /Bounds " + numbersText(bounds) +
                           " /Encode " + numbersText(encode) + " >>");
            }

            // How far from its centre a conic gradient goes to cover its own box, and a stroke's width round it: the letters of a text share one.
            static double fanReach(const PaintColumns::Placed& placed, double width) {
                BLMatrix2D back = placed.place();
                back.invert();
                const double margin = placed.marginFor(width);
                const BLBox box(placed.box.x0 - margin, placed.box.y0 - margin, placed.box.x1 + margin, placed.box.y1 + margin);
                double reach = 0.0;
                for (const BLPoint corner : {BLPoint(box.x0, box.y0), BLPoint(box.x1, box.y0), BLPoint(box.x0, box.y1), BLPoint(box.x1, box.y1)}) {
                    const BLPoint p = back.map_point(placed.toPage.map_point(corner));
                    reach = (std::max)(reach, std::hypot(p.x - placed.start.x, p.y - placed.start.y));
                }
                return reach * 1.01;
            }

            // A conic gradient, as a fan of thin triangles round its centre: one of PDF's meshes, which no viewer samples on a coarse grid as
            // some do with a function of the place.
            int fanOf(const PaintColumns::Placed& placed, Gradient::Stops stops, double reach, bool alphas) {
                constexpr double kTurn = 2.0 * 3.14159265358979323846;
                constexpr int kTriangles = 360;   // to the whole turn
                const double from = std::atan2(placed.end.y - placed.start.y, placed.end.x - placed.start.x);
                stops.insert(stops.begin(), stops.front());
                stops.front().offset = 0.0;
                stops.push_back(stops.back());
                stops.back().offset = 1.0;
                std::string data;
                const auto number = [&data](double share, int bytes) {
                    const auto value = std::uint64_t(std::clamp(share, 0.0, 1.0) * (bytes == 4 ? 4294967295.0 : 65535.0) + 0.5);
                    for (int shift = (bytes - 1) * 8; shift >= 0; shift -= 8) {
                        data += char((value >> shift) & 255u);
                    }
                };
                for (std::size_t i = 1; i < stops.size(); ++i) {
                    const GradientStop &a = stops[i - 1], &b = stops[i];
                    const double length = b.offset - a.offset;
                    const int count = length > 1e-9 ? int(std::ceil(length * kTriangles)) : 0;
                    for (int k = 0; k < count; ++k) {
                        const auto corner = [&](double share, double away) {
                            const double turn = from + (a.offset + length * share) * kTurn;
                            data += char(0);
                            number(0.5 + 0.5 * away * std::cos(turn), 4);
                            number(0.5 + 0.5 * away * std::sin(turn), 4);
                            const auto mixed = [share](float one, float two) { return double(one) + (double(two) - double(one)) * share; };
                            if (alphas) {
                                number(mixed(a.a, b.a), 2);
                            } else {
                                number(mixed(a.r, b.r), 2);
                                number(mixed(a.g, b.g), 2);
                                number(mixed(a.b, b.b), 2);
                            }
                        };
                        corner((k + 0.5) / count, 0.0);
                        corner(double(k) / count, 1.0);
                        corner(double(k + 1) / count, 1.0);
                    }
                }
                return addStream(std::string("/ShadingType 4 /ColorSpace ") + (alphas ? "/DeviceGray" : "/DeviceRGB") +
                                     " /BitsPerCoordinate 32 /BitsPerComponent 16 /BitsPerFlag 8 /Decode " +
                                     numbersText(alphas ? std::vector<double>{placed.start.x - reach, placed.start.x + reach, placed.start.y - reach, placed.start.y + reach, 0.0, 1.0}
                                                        : std::vector<double>{placed.start.x - reach, placed.start.x + reach, placed.start.y - reach, placed.start.y + reach, 0.0, 1.0,
                                                                              0.0, 1.0, 0.0, 1.0}),
                                 data);
            }

            // A shading in the gradient's own space, for a stroke of a width or a fill (0): its colours, or how opaque it is as greys.
            int shadingOf(const PaintColumns::Placed& placed, const Gradient::Stops& stops, const std::pair<int, int>& periods, double width, bool alphas) {
                if (placed.gradient.kind == Gradient::Kind::Conic && !placed.flat) {
                    return fanOf(placed, stops, fanReach(placed, width), alphas);
                }
                const auto [first, last] = periods;
                const auto part = [](float value) { return double(std::clamp(value, 0.0f, 1.0f)); };
                const int function = gradientFunction(stops, placed.gradient.spread, first, last, [&](const GradientStop& stop) {
                    return alphas ? std::vector<double>{part(stop.a)} : std::vector<double>{part(stop.r), part(stop.g), part(stop.b)};
                });
                const double dx = placed.end.x - placed.start.x, dy = placed.end.y - placed.start.y;
                const bool radial = placed.gradient.kind == Gradient::Kind::Radial;
                const BLPoint focus = placed.focus();
                const std::vector<double> coords =
                    radial ? std::vector<double>{focus.x, focus.y, 0.0, focus.x + (placed.start.x - focus.x) * last, focus.y + (placed.start.y - focus.y) * last,
                                                 std::hypot(dx, dy) * last}
                           : std::vector<double>{placed.start.x + dx * first, placed.start.y + dy * first, placed.start.x + dx * last, placed.start.y + dy * last};
                return add(std::string("<< /ShadingType ") + (radial ? "3" : "2") + " /ColorSpace " + (alphas ? "/DeviceGray" : "/DeviceRGB") + " /Coords " + numbersText(coords) +
                           " /Domain " + numbersText({double(first), double(last)}) + " /Function " + reference(function) + " /Extend [true true] >>");
            }

            // A shading by a function of the place, over the box and a stroke's width round it.
            int functionShading(const PaintColumns::Placed& placed, const pdf::Calculator& calculator, double width, bool alphas) {
                const bool user = placed.gradient.axis == Gradient::Axis::User;
                const BLBox& box = placed.box;
                const auto side = [user](double from, double to) { return user || to - from < 1e-9 ? 1.0 : to - from; };
                const double wide = side(box.x0, box.x1), high = side(box.y0, box.y1), margin = placed.marginFor(width);
                const double fromX = user ? 0.0 : box.x0, fromY = user ? 0.0 : box.y0;
                const std::vector<double> domain = {(box.x0 - margin - fromX) / wide, (box.x1 + margin - fromX) / wide, (box.y0 - margin - fromY) / high, (box.y1 + margin - fromY) / high};
                int& function = functions_[alphas ? calculator.alphas() + numbersText(domain) : calculator.colors() + numbersText(domain)];
                if (function == 0) {
                    function = addStream("/FunctionType 4 /Domain " + numbersText(domain) + " /Range " + (alphas ? "[0 1]" : "[0 1 0 1 0 1]"), alphas ? calculator.alphas() : calculator.colors());
                }
                return add(std::string("<< /ShadingType 1 /ColorSpace ") + (alphas ? "/DeviceGray" : "/DeviceRGB") + " /Domain " + numbersText(domain) + " /Matrix [" +
                           matrixText(BLMatrix2D(wide, 0.0, 0.0, high, fromX, fromY)) + "] /Function " + reference(function) + " >>");
            }

            void writeGradient(const Shape& shape, bool stroke, std::string& text) {
                const PaintColumns::Placed& placed = stroke ? *shape.strokePaint : *shape.fillPaint;
                const Gradient::Stops stops = placed.gradient.drawnStops(stroke ? shape.strokeStops : shape.fillStops);
                const double alpha = stroke ? shape.stroke[3] : shape.fill[3];
                if (stroke && placed.gradient.alongStroke) {
                    writePieces(shape, text);
                    return;
                }
                if (placed.gradient.kind == Gradient::Kind::Points && !placed.flat) {
                    writePoints(shape, stroke, text);
                    return;
                }
                const bool function = placed.gradient.kind == Gradient::Kind::Function;
                const pdf::Calculator* calculator = nullptr;
                if (function) {
                    const float intensity = stroke ? shape.strokeStops : shape.fillStops;
                    calculator = &calculators_.try_emplace(placed.gradient.text() + " " + num(intensity), placed.gradient, intensity).first->second;
                    if (!calculator->problem().empty()) {
                        writePoints(shape, stroke, text);
                        return;
                    }
                }
                const std::pair<int, int> periods = function ? std::make_pair(0, 1) : periodsOver(placed, shape.box);
                const double width = stroke ? shape.width : 0.0;
                const BLMatrix2D place = function ? placed.toPage : placed.place();
                const auto shading = [&](bool alphas) { return function ? functionShading(placed, *calculator, width, alphas) : shadingOf(placed, stops, periods, width, alphas); };
                BLMatrix2D matrix = place;
                matrix.post_transform(patternBase_);
                const std::string key = placed.gradient.text() + " " + matrixText(matrix) + " " + numbersText({placed.start.x, placed.start.y, placed.end.x, placed.end.y}) + " " +
                                        std::to_string(periods.first) + " " + std::to_string(periods.second) + " " + num(stroke ? shape.strokeStops : shape.fillStops) +
                                        (placed.gradient.kind == Gradient::Kind::Conic ? " " + num(fanReach(placed, width)) : std::string()) +
                                        (function ? " " + boxText(placed.box) + num(placed.marginFor(width)) : std::string());
                std::string& name = patternNames_[key];
                if (name.empty()) {
                    name = "P" + std::to_string(patternNames_.size());
                    patterns_ += "/" + name + " " +
                                 reference(add("<< /Type /Pattern /PatternType 2 /Shading " + reference(shading(false)) + " /Matrix [" + matrixText(matrix) + "] >>")) + " ";
                }
                const double opaque = function ? calculator->alpha().value_or(1.0) : double(stops.front().a);
                const bool even = function ? calculator->alpha().has_value() : std::all_of(stops.begin(), stops.end(), [&stops](const GradientStop& stop) { return stop.a == stops.front().a; });
                text += "q\n";
                if (!even) {
                    // The mask is in the space the state is set in, which is the one the shapes are in.
                    const std::string content = matrixText(place) + " cm\n/S sh\n";
                    const int form = addStream("/Type /XObject /Subtype /Form /BBox " + boxText(shape.box) + " /Group << /S /Transparency /CS /DeviceGray >> /Resources << /Shading << /S " +
                                                   reference(shading(true)) + " >> >>",
                                               content);
                    const std::string state = "M" + std::to_string(++maskCount_);
                    states_ += "/" + state + " " +
                               reference(add("<< /Type /ExtGState /ca " + num(alpha) + " /CA " + num(alpha) + " /BM /Normal /SMask << /Type /Mask /S /Luminosity /G " + reference(form) + " >> >>")) + " ";
                    text += "/" + state + " gs\n";
                } else if (alpha * opaque < 1.0) {
                    text += "/" + stateOf(alpha * opaque, alpha * opaque, 0) + " gs\n";
                }
                text += stroke ? "/Pattern CS /" + name + " SCN\n" + num(shape.width) + " w\n" : "/Pattern cs /" + name + " scn\n";
                writePath(shape.path, text);
                text += stroke ? "S\nQ\n" : shape.evenOdd ? "f*\nQ\n" : "f\nQ\n";
            }

            // A point gradient, which PDF has nothing for, or a function paint no calculator function can say: a picture, cut to a fill's path or as the one tile of a stroke's pattern.
            void writePoints(const Shape& shape, bool stroke, std::string& text) {
                const PaintColumns::Placed& placed = stroke ? *shape.strokePaint : *shape.fillPaint;
                const double alpha = stroke ? shape.stroke[3] : shape.fill[3];
                const float intensity = stroke ? shape.strokeStops : shape.fillStops;
                const Gradient::DrawnPicture drawn =
                    placed.gradient.drawnPicture(placed.box, placed.marginFor(stroke ? shape.width : 0.0), pixelsPerPoint_ * placed.pageScale(), true, intensity, BL_FORMAT_PRGB32);
                const BLBox& area = drawn.area;
                const std::string key = placed.gradient.text() + " " + numbersText({area.x0, area.y0, area.x1, area.y1, double(intensity)}) + " " +
                                        std::to_string(drawn.image.width()) + " " + std::to_string(drawn.image.height());
                const auto [found, fresh] = pointPictures_.try_emplace(key, 0);
                if (fresh) {
                    progress_.check();
                    bool clear = false;
                    found->second = addPixels(drawn.image, " /Interpolate true", clear);
                }
                if (found->second == 0) {
                    return;   // all see-through
                }
                const std::string shapeKey(instances_->shapes()[shape.range].key);
                asPictures_.add(placed.gradient.kind == Gradient::Kind::Function ? DrawnPictures::Kind::FunctionPaint : DrawnPictures::Kind::PointGradient, stroke ? DrawnPictures::Part::Stroke : DrawnPictures::Part::Fill, instances_->nodesOf(shapeKey),
                                   shapeKey);
                // A picture fills the unit square with its top at y = 1.
                const BLMatrix2D square(area.x1 - area.x0, 0.0, 0.0, area.y0 - area.y1, area.x0, area.y1);
                text += "q\n";
                if (alpha < 1.0) {
                    text += "/" + stateOf(alpha, alpha, 0) + " gs\n";
                }
                if (!stroke) {
                    BLMatrix2D onPage = square;
                    onPage.post_transform(placed.toPage);
                    writePath(shape.path, text);
                    text += std::string(shape.evenOdd ? "W*" : "W") + " n\n" + matrixText(onPage) + " cm\n/" + addXObject(found->second) + " Do\nQ\n";
                    return;
                }
                BLMatrix2D matrix = placed.toPage;
                matrix.post_transform(patternBase_);
                std::string& name = patternNames_["points " + key + " " + matrixText(matrix)];
                if (name.empty()) {
                    name = "P" + std::to_string(patternNames_.size());
                    const int tile = addStream("/Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox " + boxText(area) + " /XStep " + num(area.x1 - area.x0) + " /YStep " +
                                                   num(area.y1 - area.y0) + " /Matrix [" + matrixText(matrix) + "] /Resources << /XObject << /I " + reference(found->second) + " >> >>",
                                               matrixText(square) + " cm\n/I Do\n");
                    patterns_ += "/" + name + " " + reference(tile) + " ";
                }
                text += "/Pattern CS /" + name + " SCN\n" + num(shape.width) + " w\n";
                writePath(shape.path, text);
                text += "S\nQ\n";
            }

            // A stroke coloured along its length, which PDF has nothing for.
            void writePieces(const Shape& shape, std::string& text) {
                ++strokesInPieces_;
                const Gradient& gradient = shape.strokePaint->gradient;
                const float alpha = shape.stroke[3];
                const bool opaque = alpha >= 1.0f && std::all_of(gradient.stops.begin(), gradient.stops.end(), [](const GradientStop& stop) { return stop.a >= 1.0f; });
                text += "q\n" + num(shape.width) + " w\n";
                for (const Gradient::Piece& piece : gradient.piecesAlong(shape.path, 0.5, opaque ? 0.35 : 0.0, shape.strokeStops)) {
                    if (piece.disc && !opaque) {
                        continue;
                    }
                    if (!opaque) {
                        const double clear = std::round(double(piece.color.a * alpha) * 100.0) / 100.0;
                        text += "/" + stateOf(clear, clear, 0) + " gs\n";
                    }
                    const auto part = [](float value) { return num(std::clamp(value, 0.0f, 1.0f)); };
                    text += part(piece.color.r) + " " + part(piece.color.g) + " " + part(piece.color.b) + " RG\n" + (piece.disc ? "1 J\n" : "") + num(piece.from.x) + " " +
                            num(piece.from.y) + " m\n" + num(piece.to.x) + " " + num(piece.to.y) + " l\nS\n" + (piece.disc ? "0 J\n" : "");
                }
                text += "Q\n";
            }

            void writePicture(const Shape& shape, std::string& text) {
                const DrawnPicture& drawn = pictureObject(*shape.picture, shape.smooth);
                if (drawn.name.empty()) {
                    ++missingPictures_;
                    return;
                }
                text += "q\n";
                if (shape.opacity < 1.0) {
                    text += "/" + stateOf(shape.opacity, shape.opacity, 0) + " gs\n";
                }
                if (shape.cropped) {
                    writePath(shape.path, text);
                    text += "W n\n";
                }
                // The square a PDF fills has its y going up and the picture as it is stored.
                const BLPoint origin = placed(shape.place, drawn.orientation, 0.0, 1.0);
                const BLPoint right = placed(shape.place, drawn.orientation, 1.0, 1.0), top = placed(shape.place, drawn.orientation, 0.0, 0.0);
                text += num(right.x - origin.x) + " " + num(right.y - origin.y) + " " + num(top.x - origin.x) + " " + num(top.y - origin.y) + " " +
                        num(origin.x) + " " + num(origin.y) + " cm\n/" + drawn.name + " Do\nQ\n";
            }

            // Where a point of a picture as stored (shares of its width and height) is, once turned by its EXIF orientation and put in place.
            static BLPoint placed(const BLMatrix2D& place, int orientation, double x, double y) {
                switch (orientation) {
                    case 2: x = 1.0 - x; break;
                    case 3: x = 1.0 - x; y = 1.0 - y; break;
                    case 4: y = 1.0 - y; break;
                    case 5: std::swap(x, y); break;
                    case 6: std::swap(x, y); x = 1.0 - x; break;
                    case 7: std::swap(x, y); x = 1.0 - x; y = 1.0 - y; break;
                    case 8: std::swap(x, y); y = 1.0 - y; break;
                    default: break;
                }
                return place.map_point(x, y);
            }

            // A picture in the file, written once however often it is drawn.
            struct DrawnPicture {
                std::string name;      // empty when the picture cannot be read
                int orientation = 1;
            };

            const DrawnPicture& pictureObject(const Picture& picture, bool smooth) {
                const auto [entry, fresh] = drawnPictures_.try_emplace({picture.key(), smooth});
                DrawnPicture& drawn = entry->second;
                if (!fresh) {
                    return drawn;
                }
                progress_.check();
                const std::string interpolate = smooth ? " /Interpolate true" : " /Interpolate false";
                const std::optional<pdf::JpegHeader> jpeg = pdf::jpegHeader(picture.bytes());
                if (jpeg && (jpeg->components == 1 || jpeg->components == 3 || jpeg->components == 4)) {
                    const char* spaces[] = {"", "/DeviceGray", "", "/DeviceRGB", "/DeviceCMYK"};
                    const char* profiles[] = {"", "GRAY", "", "RGB ", "CMYK"};
                    std::string space = spaces[jpeg->components];
                    if (jpeg->profile.size() > 128 && jpeg->profile.compare(16, 4, profiles[jpeg->components]) == 0) {
                        space = "[/ICCBased " + reference(addStream("/N " + std::to_string(jpeg->components) + " /Alternate " + space, jpeg->profile)) + "]";
                    }
                    drawn.orientation = newui::jpegOrientation(picture.bytes().data(), picture.bytes().size());
                    // Inks in a JPEG file are stored the wrong way round.
                    drawn.name = addXObject(addStream("/Type /XObject /Subtype /Image /Width " + std::to_string(jpeg->width) + " /Height " +
                                                          std::to_string(jpeg->height) + " /BitsPerComponent 8 /ColorSpace " + space +
                                                          (jpeg->components == 4 ? " /Decode [1 0 1 0 1 0 1 0]" : "") + interpolate + " /Filter /DCTDecode",
                                                      picture.bytes(), false));
                    return drawn;
                }
                bool clear = false;
                const int image = addPixels(picture.pixels(), interpolate, clear);
                if (image != 0) {
                    drawn.name = addXObject(image);
                }
                return drawn;
            }

            static void writePath(const BLPath& path, std::string& text) {
                const BLPathView view = path.view();
                const auto point = [](const BLPoint& p) { return num(p.x) + " " + num(p.y) + " "; };
                BLPoint current(0.0, 0.0);
                BLPoint start(0.0, 0.0);
                for (std::size_t i = 0; i < view.size; ++i) {
                    const BLPoint p = view.vertex_data[i];
                    switch (view.command_data[i]) {
                        case BL_PATH_CMD_MOVE:
                            text += point(p) + "m\n";
                            current = start = p;
                            break;
                        case BL_PATH_CMD_ON:
                            text += point(p) + "l\n";
                            current = p;
                            break;
                        case BL_PATH_CMD_QUAD:
                        case BL_PATH_CMD_CONIC: {   // raised to a cubic; a conic's weight is not kept
                            const std::size_t last = i + (view.command_data[i] == BL_PATH_CMD_QUAD ? 1 : 2);
                            if (last < view.size) {
                                const BLPoint e = view.vertex_data[last];
                                const auto toward = [&p](const BLPoint& from) {
                                    return BLPoint(from.x + (p.x - from.x) * 2.0 / 3.0, from.y + (p.y - from.y) * 2.0 / 3.0);
                                };
                                text += point(toward(current)) + point(toward(e)) + point(e) + "c\n";
                                current = e;
                            }
                            i = last;
                            break;
                        }
                        case BL_PATH_CMD_CUBIC:
                            if (i + 2 < view.size) {
                                text += point(p) + point(view.vertex_data[i + 1]) + point(view.vertex_data[i + 2]) + "c\n";
                                current = view.vertex_data[i + 2];
                            }
                            i += 2;
                            break;
                        case BL_PATH_CMD_CLOSE:
                            text += "h\n";
                            current = start;
                            break;
                        default:
                            break;
                    }
                }
            }

            // ---- the page's colour and the splats

            void writePageColor(std::string& text) {
                const newui::Color& page = page_.background;
                if (page_.transparent() || (page.r >= 1.0f && page.g >= 1.0f && page.b >= 1.0f)) {
                    return;   // see-through or white, as paper is
                }
                Shape sheet;
                sheet.path.add_rect(page_.withBleed());
                sheet.filled = true;
                const float color[4] = {page.r, page.g, page.b, page.a};
                for (int c = 0; c < 4; ++c) {
                    sheet.fill[c] = std::clamp(color[c], 0.0f, 1.0f);
                }
                writeShape(sheet, text);
            }

            void writeSplats(const jitnodes::Geometry& geo, std::string& text) {
                if (!ArtworkPainter::hasSplats(geo)) {
                    return;
                }
                if (!splatsAsImage_) {
                    splatsLeftOut_ = true;
                    return;
                }
                progress_.check();
                // At most 4096 pixels a side, as the SVG writer draws them.
                const BLRect box = page_.withBleed();
                const double scale = (std::min)(pixelsPerPoint_, 4096.0 / (std::max)({box.w, box.h, 1.0}));
                const int w = (std::max)(1, int(std::ceil(box.w * scale)));
                const int h = (std::max)(1, int(std::ceil(box.h * scale)));
                BLImage image(w, h, BL_FORMAT_PRGB32);
                {
                    BLContext ctx(image);
                    ctx.clear_all();
                    ArtworkPainter::paintSplats(ctx, geo, box, -box.x * scale, -box.y * scale, scale);
                    ctx.end();
                }
                bool clear = false;
                const int picture = addPixels(image, std::string(), clear);
                if (clear) {
                    return;   // none on this page
                }
                if (picture == 0) {
                    splatsLeftOut_ = true;
                    return;
                }
                // A picture fills the unit square with its top at y = 1.
                text += "q\n" + num(box.w) + " 0 0 " + num(-box.h) + " " + num(box.x) + " " + num(box.y + box.h) + " cm\n/" + addXObject(picture) + " Do\nQ\n";
                asPictures_.addSplats();
            }

            // An image object of these pixels, with a soft mask when they are not all opaque. 0 when there are none, and with `clear` when all
            // are see-through.
            int addPixels(const BLImage& image, const std::string& entries, bool& clear) {
                const int w = image.width(), h = image.height();
                BLImageData data;
                if (image.is_empty() || image.get_data(&data) != BL_SUCCESS) {
                    return 0;
                }
                std::string colors;
                std::string alphas;
                colors.reserve(std::size_t(w) * std::size_t(h) * 3);
                alphas.reserve(std::size_t(w) * std::size_t(h));
                for (int y = 0; y < h; ++y) {
                    const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
                    for (int x = 0; x < w; ++x) {
                        const std::uint32_t alpha = row[x] >> 24;
                        for (const int shift : {16, 8, 0}) {
                            const std::uint32_t value = (row[x] >> shift) & 255u;
                            colors += char(alpha == 0 ? 0u : (std::min)(255u, value * 255u / alpha));   // premultiplied to straight
                        }
                        alphas += char(alpha);
                    }
                }
                if (alphas.find_first_not_of('\0') == std::string::npos) {
                    clear = true;
                    return 0;
                }
                const std::string size = "/Type /XObject /Subtype /Image /Width " + std::to_string(w) + " /Height " + std::to_string(h) + " /BitsPerComponent 8";
                const bool opaque = alphas.find_first_not_of('\xFF') == std::string::npos;
                const std::string mask = opaque ? std::string() : " /SMask " + reference(addStream(size + " /ColorSpace /DeviceGray" + entries, alphas));
                return addStream(size + " /ColorSpace /DeviceRGB" + entries + mask, colors);
            }

            // ---- metadata: the document information, and all of it as XMP

            std::string infoText() const {
                const DocumentMetadata& meta = document_.metadata();
                std::string text = "<< /Producer (curvy)";
                const auto entry = [&text](const char* key, const std::string& value) {
                    if (!value.empty()) {
                        text += std::string(" /") + key + " " + textString(value);
                    }
                };
                entry("Title", meta.title);
                entry("Author", joined(meta.authors, "; "));
                entry("Subject", meta.description);
                entry("Keywords", joined(meta.keywords, ", "));
                if (!meta.created.empty()) {
                    text += " /CreationDate " + dateString(meta.created);
                }
                if (!meta.modified.empty()) {
                    text += " /ModDate " + dateString(meta.modified);
                }
                return text + " >>";
            }

            // Degrees as XMP's Exif writes them: "52,22.3700N".
            static std::string gpsText(double degrees, char positive, char negative) {
                const double size = std::fabs(degrees);
                const double whole = std::floor(size);
                return num(whole) + "," + num((size - whole) * 60.0) + (degrees < 0.0 ? negative : positive);
            }

            std::string xmpText() const {
                const DocumentMetadata& meta = document_.metadata();
                std::string text = "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
                                   " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n  <rdf:Description rdf:about=\"\""
                                   " xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\""
                                   " xmlns:xmpRights=\"http://ns.adobe.com/xap/1.0/rights/\" xmlns:pdf=\"http://ns.adobe.com/pdf/1.3/\""
                                   " xmlns:exif=\"http://ns.adobe.com/exif/1.0/\">\n";
                const auto simple = [&text](const char* name, const std::string& value) {
                    if (!value.empty()) {
                        text += std::string("   <") + name + ">" + svg::escapeXml(value) + "</" + name + ">\n";
                    }
                };
                const auto list = [&text](const char* name, const char* kind, const std::vector<std::string>& values) {
                    if (values.empty()) {
                        return;
                    }
                    text += std::string("   <") + name + "><rdf:" + kind + ">";
                    for (const std::string& value : values) {
                        text += "<rdf:li>" + svg::escapeXml(value) + "</rdf:li>";
                    }
                    text += std::string("</rdf:") + kind + "></" + name + ">\n";
                };
                const auto translated = [&text](const char* name, const std::string& value) {
                    if (!value.empty()) {
                        text += std::string("   <") + name + "><rdf:Alt><rdf:li xml:lang=\"x-default\">" + svg::escapeXml(value) + "</rdf:li></rdf:Alt></" +
                                name + ">\n";
                    }
                };
                simple("dc:format", "application/pdf");
                translated("dc:title", meta.title);
                list("dc:creator", "Seq", meta.authors);
                translated("dc:description", meta.description);
                list("dc:subject", "Bag", meta.keywords);
                translated("dc:rights", meta.copyright);
                if (meta.licence.find("://") != std::string::npos) {
                    simple("xmpRights:WebStatement", meta.licence);
                } else {
                    translated("xmpRights:UsageTerms", meta.licence);
                }
                simple("pdf:Keywords", joined(meta.keywords, ", "));   // the document information and this must agree
                simple("pdf:Producer", "curvy");
                simple("xmp:CreateDate", meta.created);
                simple("xmp:ModifyDate", meta.modified);
                if (location_ && meta.location) {
                    const GeoLocation& location = *meta.location;
                    simple("exif:GPSLatitude", gpsText(location.latitude, 'N', 'S'));
                    simple("exif:GPSLongitude", gpsText(location.longitude, 'E', 'W'));
                    if (location.altitude) {
                        simple("exif:GPSAltitude", std::to_string(std::llround(std::fabs(*location.altitude) * 100.0)) + "/100");
                        simple("exif:GPSAltitudeRef", *location.altitude < 0.0 ? "1" : "0");
                    }
                    if (!location.placeName.empty()) {
                        list("dc:coverage", "Bag", {location.placeName});
                    }
                }
                return text + "  </rdf:Description>\n </rdf:RDF>\n</x:xmpmeta>\n<?xpacket end=\"w\"?>";
            }

            // ---- the file

            std::string fileText(int catalog, int info) const {
                std::string file = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
                std::string table;
                for (std::size_t i = 0; i < objects_.size(); ++i) {
                    char line[32];
                    std::snprintf(line, sizeof(line), "%010llu 00000 n \n", static_cast<unsigned long long>(file.size()));
                    table += line;
                    file += std::to_string(i + 1) + " 0 obj\n" + objects_[i] + "\nendobj\n";
                }
                const std::string start = std::to_string(file.size());
                const std::string size = std::to_string(objects_.size() + 1);
                file += "xref\n0 " + size + "\n0000000000 65535 f \n" + table;
                file += "trailer\n<< /Size " + size + " /Root " + reference(catalog) + (info != 0 ? " /Info " + reference(info) : std::string()) + " >>\n";
                return file + "startxref\n" + start + "\n%%EOF\n";
            }

            const SketchDocument& document_;
            TaskProgress& progress_;
            int frame_ = -1;
            bool splatsAsImage_ = true;
            bool pageColor_ = true;
            bool metadata_ = true;
            bool location_ = false;
            std::vector<int> chosen_;            // the artboards to write, from 1; empty: all

            Artboard page_;                      // the one being written
            std::vector<Shape> shapes_;          // of every artboard
            std::vector<const Shape*> onPage_;   // those of page_, in drawing order
            std::deque<Use> uses_;
            std::map<std::size_t, Drawing> drawings_;   // by InstanceShapes::Place::drawing
            bool shareSymbols_ = true;
            float progressStart_ = 0.5f;
            float progressShare_ = 0.4f;
            std::vector<std::string> objects_;   // by number, from 1
            int resources_ = 0;                  // one dictionary for the page and every form
            std::string states_;
            std::map<std::string, std::string> stateNames_;
            std::optional<PaintColumns> fills_, strokes_;   // of the page's geometry
            std::string patterns_;
            std::map<std::string, std::string> patternNames_;
            BLMatrix2D patternBase_{1.0, 0.0, 0.0, 1.0, 0.0, 0.0};   // from the space the shapes are in to the one patterns go by
            int maskCount_ = 0;
            std::size_t strokesInPieces_ = 0;
            DrawnPictures asPictures_;
            std::map<std::string, pdf::Calculator> calculators_;   // by the paint
            std::map<std::string, int> functions_;                 // the objects of its functions, by what they say
            double pixelsPerPoint_ = 2.0;                // of what is drawn as a picture
            std::optional<InstanceShapes> instances_;    // of the page's geometry
            std::map<std::string, int> pointPictures_;   // the objects of those drawn
            std::string xobjects_;
            int xobjectCount_ = 0;
            std::size_t written_ = 0;
            std::size_t outside_ = 0;
            std::map<std::pair<std::string, bool>, DrawnPicture> drawnPictures_;   // by key and smoothing
            std::size_t missingPictures_ = 0;
            bool splatsLeftOut_ = false;
            std::size_t meshes_ = 0;   // left out
        };

    }

    std::vector<FormatOption> PdfFormat::exportOptions() const {
        return {
            {"frame", "Frame", "The frame to write, -1 for the current one.", OptionValue(-1), {}},
            {"artboards", "Artboards", "The artboards to write, a page each, such as 1,3-5 (by page order). Empty: every artboard.", std::vector<int>(), {}, {}},
            {"effects", "Splats", "image: splats drawn into a picture over the shapes; omit: left out.", OptionValue(std::string("image")),
             {"image", "omit"}, {"Draw splats as a picture", "Leave splats out"}},
            {Exporter::kPictureResolution, "Picture resolution", "Pixels to the inch of what is drawn as a picture as PDF has nothing for it (36 to 1200).",
             OptionValue(Exporter::kDefaultResolution), {}},
            {"symbols", "Symbols", "once: what instances of a symbol draw alike is in the file once; expand: every instance has its own copy.",
             OptionValue(std::string("once")), {"once", "expand"}, {"Write each symbol once", "Copy each instance's shapes"}},
            {"pageColor", "Page colour", "Fill each page with its artboard's background, unless that is white or see-through.", OptionValue(true), {}},
            {"metadata", "Metadata", "Write the title, authors, description, keywords, rights and dates.", OptionValue(true), {}},
            {"includeLocation", "Include location", "Write the document's location with the metadata.", OptionValue(false), {}},
        };
    }

    IoResult PdfFormat::write(const SketchDocument& document, const FormatOptions& options, std::string& out, TaskProgress& progress) {
        return PdfWriter(document, options, progress).write(out);
    }

}
