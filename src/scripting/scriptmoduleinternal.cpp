#include "scriptmoduleinternal.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/pathediting.h"
#include "curvy/document/shapetable.h"
#include "curvy/document/textnode.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace curvy {

    namespace scripting::detail {

        py::object wrapNode(SketchDocument& document, const NodeRef& ref) {
            return py::cast(jitnodes::python::PyNode(jitnodes::python::NetworkRef::borrowed(document.networkOf(ref.scope)), ref.id));
        }

        py::object wrapObject(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref) {
            if (guard->get().isSymbol(ref)) {
                return py::cast(ScriptSymbol(guard, ref));
            }
            if (guard->get().isInstance(ref)) {
                return py::cast(ScriptInstance(guard, ref));
            }
            if (guard->get().isLight(ref)) {
                return py::cast(ScriptLight(guard, ref));
            }
            if (guard->get().isImage(ref)) {
                return py::cast(ScriptImage(guard, ref));
            }
            if (guard->get().isText(ref)) {
                return py::cast(ScriptText(guard, ref));
            }
            if (storedPathOf(guard->get(), ref).valid()) {
                return py::cast(ScriptPath(guard, ref));
            }
            return py::cast(ScriptObject(guard, ref));
        }

        py::list wrapObjects(const std::shared_ptr<DocumentGuard>& guard, const std::vector<NodeRef>& refs) {
            py::list list;
            for (const NodeRef& ref : refs) {
                list.append(wrapObject(guard, ref));
            }
            return list;
        }

        PictureHandle pictureFrom(const std::string& path, bool linked) {
            std::string problem;
            const std::string whole = std::filesystem::absolute(std::filesystem::u8path(path)).u8string();
            const PictureHandle picture = linked ? pictures::link(whole, &problem) : pictures::embed(whole, &problem);
            if (picture == nullptr) {
                throw std::runtime_error("cannot read the picture " + path + ": " + problem);
            }
            return picture;
        }

        // A script names nodes either as a graph node handle or as a layer or group.
        NodeRef refOf(SketchDocument& document, const py::object& value) {
            if (py::isinstance<ScriptObject>(value)) {
                return value.cast<const ScriptObject&>().liveRef();
            }
            const auto& node = value.cast<const jitnodes::python::PyNode&>();
            if (const std::optional<std::uint32_t> scope = document.scopeOfNetwork(node.network().raw())) {
                return NodeRef(*scope, node.id());
            }
            throw std::invalid_argument("the node is not in this document's graph");
        }

        std::vector<NodeRef> refsOf(SketchDocument& document, const py::sequence& values) {
            std::vector<NodeRef> refs;
            for (const py::handle item : values) {
                refs.push_back(refOf(document, py::reinterpret_borrow<py::object>(item)));
            }
            return refs;
        }

        std::uint32_t scopeFor(SketchDocument& document, const py::object& parent) {
            if (parent.is_none()) {
                return 0;
            }
            return document.scopeOfSubnet(refOf(document, parent));
        }

        // ---- Keys: a script names one as (node, param, frame), frames at the document's frame rate ----

        jitnodes::KeyInterp interpFrom(const std::string& name) {
            if (name == "constant") {
                return jitnodes::KeyInterp::constant;
            }
            if (name == "linear") {
                return jitnodes::KeyInterp::linear;
            }
            if (name == "smooth") {
                return jitnodes::KeyInterp::smooth;
            }
            if (name == "bezier") {
                return jitnodes::KeyInterp::bezier;
            }
            throw std::invalid_argument("interpolation is 'constant', 'linear', 'smooth' or 'bezier', not '" + name + "'");
        }

        const char* interpName(jitnodes::KeyInterp interp) {
            switch (interp) {
                case jitnodes::KeyInterp::constant:
                    return "constant";
                case jitnodes::KeyInterp::smooth:
                    return "smooth";
                case jitnodes::KeyInterp::bezier:
                    return "bezier";
                case jitnodes::KeyInterp::linear:
                    break;
            }
            return "linear";
        }

        jitnodes::KeyTangent tangentFrom(const std::string& name) {
            if (name == "free") {
                return jitnodes::KeyTangent::free;
            }
            if (name == "auto") {
                return jitnodes::KeyTangent::automatic;
            }
            throw std::invalid_argument("tangent is 'free' or 'auto', not '" + name + "'");
        }

        // An animation layer named by its id or its name; None and "Base" are the base (0).
        std::uint32_t layerArg(SketchDocument& document, const py::handle& layer) {
            if (layer.is_none()) {
                return 0;
            }
            if (py::isinstance<py::str>(layer)) {
                const std::string name = layer.cast<std::string>();
                if (name == "Base") {
                    return 0;
                }
                const std::uint32_t id = document.network().animLayerId(name);
                if (id == 0) {
                    throw std::invalid_argument("no animation layer named '" + name + "'");
                }
                return id;
            }
            const std::uint32_t id = layer.cast<std::uint32_t>();
            if (id != 0 && document.findAnimLayer(id) == nullptr) {
                throw std::invalid_argument("no animation layer with id " + std::to_string(id));
            }
            return id;
        }

        std::vector<KeyRef> keyRefsOf(SketchDocument& document, const py::iterable& keys) {
            const double fps = document.network().fps();
            std::vector<KeyRef> refs;
            for (const py::handle item : keys) {
                const py::sequence key = py::reinterpret_borrow<py::sequence>(item);
                if (key.size() != 3 && key.size() != 4) {
                    throw std::invalid_argument("a key is (node, param, frame) or (node, param, frame, layer)");
                }
                refs.push_back(KeyRef{refOf(document, key[0]), key[1].cast<std::string>(), key[2].cast<double>() / fps,
                                      key.size() == 4 ? layerArg(document, key[3]) : 0u});
            }
            return refs;
        }

        py::list keyTuples(SketchDocument& document, const std::vector<KeyRef>& keys) {
            const double fps = document.network().fps();
            py::list out;
            for (const KeyRef& key : keys) {
                const double frame = std::round(key.time * fps * 1e6) / 1e6;
                if (key.layer != 0) {
                    out.append(py::make_tuple(wrapNode(document, key.node), key.param, frame, key.layer));
                } else {
                    out.append(py::make_tuple(wrapNode(document, key.node), key.param, frame));
                }
            }
            return out;
        }

        newui::Color colorOf(const Rgba& value) {
            return newui::Color(std::get<0>(value), std::get<1>(value), std::get<2>(value), std::get<3>(value));
        }

        Rgba rgbaOf(const newui::Color& color) {
            return Rgba(color.r, color.g, color.b, color.a);
        }

        std::string colorModeName(ColorSpace mode) {
            switch (mode) {
                case ColorSpace::CMYK:
                    return "cmyk";
                case ColorSpace::Gray:
                    return "gray";
                case ColorSpace::HSB:
                    return "hsb";
                default:
                    return "rgb";
            }
        }

        ColorSpace colorModeFrom(const std::string& name) {
            if (name == "rgb") {
                return ColorSpace::RGB;
            }
            if (name == "cmyk") {
                return ColorSpace::CMYK;
            }
            throw std::invalid_argument("color_mode is 'rgb' or 'cmyk'");
        }

        LengthUnit lengthUnitFrom(const std::string& name) {
            if (const std::optional<LengthUnit> unit = units::lengthFromName(name)) {
                return *unit;
            }
            throw std::invalid_argument("unit is 'px', 'pt', 'mm', 'cm', 'in', 'pc', 'm', 'ft' or 'dip'");
        }

        AngleUnit angleUnitFrom(const std::string& name) {
            if (const std::optional<AngleUnit> unit = units::angleFromName(name)) {
                return *unit;
            }
            throw std::invalid_argument("angle_unit is 'deg' or 'rad'");
        }

        py::object wrapAny(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref) {
            SketchDocument& doc = guard->get();
            if (dynamic_cast<ObjectNode*>(&doc.node(ref)) != nullptr) {
                return wrapObject(guard, ref);
            }
            return wrapNode(doc, ref);
        }

        py::object wrapOptional(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref) {
            if (!ref.valid() || !guard->get().hasNode(ref)) {
                return py::none();
            }
            return wrapAny(guard, ref);
        }

        py::list nodesOfShapeKeys(const ScriptDocument& d, const std::vector<std::string>& keys) {
            py::list list;
            std::vector<NodeRef> seen;
            for (const std::string& key : keys) {
                const NodeRef ref = d.get().nodeForShapeKey(key);
                if (ref.valid() && std::find(seen.begin(), seen.end(), ref) == seen.end()) {
                    seen.push_back(ref);
                    list.append(wrapAny(d.guard(), ref));
                }
            }
            return list;
        }

        std::string criterionText(const py::handle& value, bool colour) {
            if (value.is_none()) {
                return kNoValue;
            }
            std::string text = py::str(value);
            if (colour) {
                std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::toupper(c)); });
            }
            return text;
        }

        std::vector<std::string> keysWhere(const ScriptDocument& d, const py::kwargs& criteria) {
            const jitnodes::GeometryHandle geometry = d.get().artwork();
            if (geometry == nullptr) {
                return {};
            }
            ShapeTable shapes(d.get(), *geometry);
            for (const auto& item : criteria) {
                const std::string name = py::str(item.first);
                ShapeProperty property = ShapeProperty::Tag;
                std::string wanted;
                if (name == "tag") {
                    wanted = criterionText(item.second, false);
                } else if (name == "fill" || name == "stroke") {
                    property = name == "fill" ? ShapeProperty::Fill : ShapeProperty::Stroke;
                    wanted = criterionText(item.second, true);
                } else if (name == "width") {
                    property = ShapeProperty::Width;
                    if (item.second.is_none()) {
                        wanted = kNoValue;
                    } else {
                        char text[32];
                        std::snprintf(text, sizeof(text), "%g px", std::round(py::cast<double>(item.second) * 2.0) / 2.0);
                        wanted = text;
                    }
                } else if (name == "type") {
                    property = ShapeProperty::Type;
                    wanted = criterionText(item.second, false);
                } else if (name == "layer") {
                    property = ShapeProperty::Layer;
                    wanted = criterionText(item.second, false);
                } else {
                    throw std::runtime_error("unknown criterion '" + name + "' (tag, fill, stroke, width, type, layer)");
                }
                shapes = shapes.having(property, wanted);
            }
            return shapes.keys();
        }

        TransformMode transformModeArg(const std::string& mode) {
            const std::optional<TransformMode> found = transformModeFromName(mode);
            if (!found) {
                throw py::value_error("mode is 'object' or 'local', not '" + mode + "'");
            }
            return *found;
        }

        NodeRef pathNodeFor(SketchDocument& document, const py::object& node) {
            const NodeRef ref = refOf(document, node);
            const NodeRef path = document.pathNodeOf(ref);
            if (!path.valid()) {
                const NodeRef generator = document.shapeGenerator(ref);
                if (generator.valid() && document.node(generator).typeName() == textNodeType) {
                    throw std::runtime_error("the shape is a text, which has no points to edit; doc.to_path(shape) makes it a path");
                }
                if (generator.valid()) {
                    throw std::runtime_error("the shape is a live " + document.node(generator).typeName() +
                                             " generator; doc.to_path(shape) makes it a path whose points can be edited");
                }
                throw std::runtime_error("the node has no path (points node) upstream");
            }
            return path;
        }

        // The primitive of a path, or the one a generator shape makes now.
        jitnodes::Primitive outlinePrimitive(SketchDocument& document, const py::object& node) {
            const NodeRef ref = refOf(document, node);
            const NodeRef generator = document.shapeGenerator(ref);
            if (generator.valid() && !document.pathNodeOf(ref).valid()) {
                const jitnodes::GeometryHandle made = document.cook(document.outlineNodeOf(generator));
                if (made && made->primitiveCount() > 0) {
                    return made->primitives().front();
                }
            }
            const NodeRef path = pathNodeFor(document, node);
            jitnodes::Primitive prim;
            prim.closed = document.pathClosed(path);
            prim.kind = document.pathCubic(path) ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline;
            return prim;
        }

        std::size_t pointIndex(std::size_t size, long index) {
            const long at = index < 0 ? index + long(size) : index;
            if (at < 0 || at >= long(size)) {
                throw std::out_of_range("point index out of range");
            }
            return std::size_t(at);
        }

        // Colour given: visible with those channels; None: hidden (the node stays, so a later colour needs no new node).
        std::map<std::string, float> lookValues(const OptionalRgba& color) {
            if (!color) {
                return {{"visible", 0.0f}};
            }
            return {{"visible", 1.0f}, {"r", std::get<0>(*color)}, {"g", std::get<1>(*color)}, {"b", std::get<2>(*color)}, {"alpha", std::get<3>(*color)}};
        }

        ShapePart scrubPartOf(const std::string& part) {
            if (part == "outline") {
                return ShapePart::Outline;
            }
            if (part == "fill") {
                return ShapePart::Fill;
            }
            if (part == "gap") {
                return ShapePart::Gap;
            }
            if (part == "glyph") {
                return ShapePart::Glyph;
            }
            throw py::value_error("part must be 'outline', 'fill', 'gap' or 'glyph', not '" + part + "'");
        }

        py::object lookColor(SketchDocument& document, const py::object& node, SketchDocument::LookKind kind) {
            const auto look = document.shapeLook(refOf(document, node), kind);
            if (!look || look->at("visible") == 0.0f) {
                return py::none();
            }
            return py::cast(Rgba(look->at("r"), look->at("g"), look->at("b"), look->at("alpha")));
        }

        std::vector<SketchDocument::PathPoint> pathPointsOf(const PointList& points) {
            std::vector<SketchDocument::PathPoint> result;
            result.reserve(points.size());
            for (const auto& point : points) {
                SketchDocument::PathPoint p;
                p.x = point.first;
                p.y = point.second;
                result.push_back(p);
            }
            return result;
        }

        PointList pointListOf(const std::vector<SketchDocument::PathPoint>& points) {
            PointList result;
            result.reserve(points.size());
            for (const SketchDocument::PathPoint& p : points) {
                result.emplace_back(p.x, p.y);
            }
            return result;
        }

        // What add_stroke draws: the raw samples with the standard attributes (an asset then processes them in the graph), or, with no asset, the
        // processed geometry when there is one.
        jitnodes::GeometryHandle strokeForDocument(const ScriptStroke& stroke, bool withAsset) {
            jitnodes::GeometryHandle geometry = !withAsset && stroke.processed ? stroke.processed : InputAttributePipeline::standard().build(stroke.data);
            if (!geometry || geometry->pointCount() < 2) {
                throw std::invalid_argument("a stroke needs at least two samples");
            }
            return geometry;
        }

        SketchDocument::PathLook lookOf(const OptionalRgba& fill, const OptionalRgba& stroke, float strokeWidth) {
            SketchDocument::PathLook look;
            look.hasFill = fill.has_value();
            if (fill) {
                look.fill = colorOf(*fill);
            }
            look.hasStroke = stroke.has_value();
            if (stroke) {
                look.stroke = colorOf(*stroke);
            }
            look.strokeWidth = strokeWidth;
            return look;
        }

        std::vector<NodeRef> itemRefs(SketchDocument& doc, const py::iterable& items) {
            std::vector<NodeRef> refs;
            for (const py::handle item : items) {
                refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
            }
            return refs;
        }

        jitnodes::Matrix2D matrixFrom(const py::sequence& values) {
            if (py::len(values) != 6) {
                throw py::value_error("a matrix is six numbers (a, b, c, d, e, f)");
            }
            return jitnodes::Matrix2D{values[0].cast<double>(), values[1].cast<double>(), values[2].cast<double>(),
                                      values[3].cast<double>(), values[4].cast<double>(), values[5].cast<double>()};
        }

        jitnodes::Matrix2D aroundPoint(const jitnodes::Matrix2D& m, const BLPoint& at) {
            return jitnodes::Matrix2D::translation(-at.x, -at.y).then(m).then(jitnodes::Matrix2D::translation(at.x, at.y));
        }

        // `about` as (x, y), or the centre of the items' box when it is None.
        BLPoint aboutPoint(const ScriptDocument& d, const py::iterable& items, const py::object& about) {
            if (!about.is_none()) {
                const py::sequence point = about.cast<py::sequence>();
                if (py::len(point) != 2) {
                    throw py::value_error("about is a point (x, y)");
                }
                return BLPoint(point[0].cast<double>(), point[1].cast<double>());
            }
            double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
            if (!d.get().itemsBox(itemRefs(d.get(), items), x0, y0, x1, y1)) {
                throw std::runtime_error("the items draw nothing, so they have no centre: give `about`");
            }
            return BLPoint((x0 + x1) / 2.0, (y0 + y1) / 2.0);
        }

        py::tuple transformItemsBy(const ScriptDocument& d, const py::iterable& items, const jitnodes::Matrix2D& m, const std::string& description,
                                   const std::string& mode) {
            SketchDocument& doc = d.get();
            const SketchDocument::TransformResult result = doc.transformItems(itemRefs(doc, items), m, description, transformModeArg(mode));
            return py::make_tuple(result.changed, result.skipped);
        }

        // A generator shape on top of `o` (SketchDocument::addShape); returns the last node of its chain.
        py::object addShapeTo(const ScriptObject& o, const std::string& type, const std::map<std::string, float>& params, const OptionalRgba& fill,
                              const OptionalRgba& stroke, float strokeWidth, const std::string& name) {
            return wrapNode(o.document(), o.document().addShape(o.ref(), type, params, lookOf(fill, stroke, strokeWidth), name));
        }

    }

}
