#include "curvy/document/lightnode.h"

#include "curvy/document/graphdocument.h"
#include "curvy/document/objectnode.h"

#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <utility>

namespace curvy {

    namespace {
        const std::array<std::pair<const char*, const char*>, 4> kLook = {
            {{"r", "light.r"}, {"g", "light.g"}, {"b", "light.b"}, {"brightness", "light.brightness"}}};

        const float* column(const jitnodes::Geometry& geometry, const char* name) {
            const jitnodes::AttribArray* array = geometry.findAttrib(jitnodes::AttribClass::primitive, name);
            return array != nullptr ? array->floats().data() : nullptr;
        }

        const float* pointColumn(const jitnodes::Geometry& geometry, const char* name) {
            const auto* array = geometry.findPointAttrib(name);
            return array != nullptr ? array->data() : nullptr;
        }
    }

    LightNode::LightNode() : Node(lightNodeType, 0) {
        const Light defaults;
        for (const char* place : {"x", "y"}) {
            declareFloat(place, 0.0f);
            tagParam(place, "quantity:length");
        }
        declareFloat("r", defaults.colour.r);
        declareFloat("g", defaults.colour.g);
        declareFloat("b", defaults.colour.b);
        for (const char* channel : {"r", "g", "b"}) {
            tagParam(channel, "group:colour");
            tagParam(channel, "kind:color");
            tagParam(channel, std::string("channel:") + channel);
            tagParam(channel, "unit:0.01");
            tagParam(channel, "min:0");
            tagParam(channel, "max:1");
        }
        declareFloat("brightness", float(defaults.brightness));
        tagParam("brightness", "unit:0.01");
        tagParam("brightness", "min:-10");
        tagParam("brightness", "max:10");
    }

    jitnodes::GeometryHandle LightNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>&) {
        auto geometry = std::make_shared<jitnodes::Geometry>();
        geometry->resizePoints(1);
        geometry->x()[0] = getFloat("x");
        geometry->y()[0] = getFloat("y");
        geometry->addShapePrimitive({0, 1, false}, context.shapeKey());
        geometry->attrib(jitnodes::AttribClass::primitive, lightAttrib).floats()[0] = 1.0f;
        for (const auto& [param, name] : kLook) {
            geometry->attrib(jitnodes::AttribClass::primitive, name).floats()[0] = getFloat(param);
        }
        return geometry;
    }

    bool lights::any(const jitnodes::Geometry& geometry) {
        return geometry.findAttrib(jitnodes::AttribClass::primitive, lightAttrib) != nullptr;
    }

    bool lights::isLight(const jitnodes::Geometry& geometry, const jitnodes::ShapeRange& shape) {
        const float* on = column(geometry, lightAttrib);
        return on != nullptr && on[shape.first] != 0.0f && geometry.primPoints(geometry.primitives()[shape.first]).size() == 1;
    }

    std::vector<lights::Point> lights::of(const jitnodes::Geometry& geometry) {
        std::vector<Point> found;
        if (!any(geometry) || !geometry.hasPointAttrib("x")) {
            return found;
        }
        const float *r = column(geometry, "light.r"), *g = column(geometry, "light.g"), *b = column(geometry, "light.b");
        const float* stops = column(geometry, "light.brightness");
        const float *depths = pointColumn(geometry, planeDepthAttrib), *around = pointColumn(geometry, planeBrightnessAttrib);
        std::size_t others = 0;
        for (const jitnodes::ShapeRange& shape : geometry.shapes()) {
            if (!isLight(geometry, shape)) {
                ++others;
                continue;
            }
            Point light;
            light.point = geometry.primPoints(geometry.primitives()[shape.first]).front();
            light.x = double(geometry.x()[light.point]);
            light.y = double(geometry.y()[light.point]);
            light.depth = depths != nullptr ? double(depths[light.point]) : 0.0;
            light.colour = newui::Color(r[shape.first], g[shape.first], b[shape.first], 1.0f);
            light.brightness = double(stops[shape.first]) + (around != nullptr ? double(around[light.point]) : 0.0);
            light.key = std::string(shape.key);
            light.order = others;
            found.push_back(std::move(light));
        }
        return found;
    }

    std::vector<jitnodes::ShapeRange> lights::shapesWithout(const jitnodes::Geometry& geometry) {
        std::vector<jitnodes::ShapeRange> shapes = geometry.shapes();
        if (any(geometry)) {
            shapes.erase(std::remove_if(shapes.begin(), shapes.end(), [&](const jitnodes::ShapeRange& shape) { return isLight(geometry, shape); }),
                         shapes.end());
        }
        return shapes;
    }

    const jitnodes::Node* lights::ownerOf(const jitnodes::Network& root, const std::string& key) {
        const jitnodes::Network* network = &root;
        const jitnodes::Node* object = nullptr;
        for (const std::uint32_t uid : GraphDocument::uidsOfShapeKey(key)) {
            const jitnodes::Node* found = nullptr;
            for (const jitnodes::NodeId id : network != nullptr ? network->nodeIds() : std::vector<jitnodes::NodeId>()) {
                if (network->node(id).uid() == uid) {
                    found = &network->node(id);
                    break;
                }
            }
            if (found == nullptr) {
                return nullptr;
            }
            if (object == nullptr || objecttree::asShapeObject(*object) == nullptr) {
                object = found;
            }
            network = found->childNetwork();
        }
        return object;
    }

    void registerLightNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "A light: a point that image effects such as a lens flare draw around, and that no picture shows";
            info.author = "curvy";
            info.tags = {"light"};
            jitnodes::NodeRegistry::instance().registerType(lightNodeType, [] { return std::make_unique<LightNode>(); }, std::move(info));
        });
    }

}
