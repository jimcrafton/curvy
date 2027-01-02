#include "curvy/document/cameranode.h"

#include "curvy/document/objectnode.h"

#include <jitnodes/geo/topology.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace curvy {

    using jitnodes::Matrix2D;
    using jitnodes::Network;
    using jitnodes::NodeId;

    namespace {

        constexpr double kMinZoom = 0.001;
        constexpr double kMinLens = 1.0;       // of the distance and the focal length
        constexpr double kNearestSeen = 0.01;
        constexpr double kDegrees = 3.14159265358979323846 / 180.0;

        // How much bigger the plane at `depth` is seen than the artboard's.
        double planeScale(const Camera& camera, double depth) {
            return camera.distance / (camera.distance + depth);
        }

    }

    CameraNode::CameraNode() : Node(cameraNodeType, 0) {
        const Camera defaults;
        declareString("artboard", "");
        declareFloat("x", float(defaults.centre.x));
        declareFloat("y", float(defaults.centre.y));
        declareFloat("zoom", float(defaults.zoom));
        declareFloat("rotation", float(defaults.rotation));
        declareFloat("outside", float(defaults.outside));
        declareFloat("distance", float(defaults.distance));
        declareFloat("focal", float(defaults.focal));
        for (const char* lens : {"distance", "focal"}) {
            tagParam(lens, "quantity:length");
            tagParam(lens, "min:1");
        }
        tagParam("x", "quantity:length");
        tagParam("y", "quantity:length");
        tagParam("zoom", "min:0.001");
        tagParam("zoom", "unit:0.01");
        tagParam("rotation", "quantity:angle");
        tagParam("outside", "min:0");
        tagParam("outside", "max:2");
        tagParam("outside", "choices:Background,Pasteboard,Transparent");
        declareFloat("haze", defaults.haze.on ? 1.0f : 0.0f);
        declareFloat("hazeR", defaults.haze.colour.r);
        declareFloat("hazeG", defaults.haze.colour.g);
        declareFloat("hazeB", defaults.haze.colour.b);
        declareFloat("hazeDensity", float(defaults.haze.density));
        declareFloat("hazeStart", float(defaults.haze.start));
        declareFloat("hazeFill", defaults.haze.fill ? 1.0f : 0.0f);
        for (const char* choice : {"haze", "hazeFill"}) {
            tagParam(choice, "min:0");
            tagParam(choice, "max:1");
            tagParam(choice, "choices:Off,On");
        }
        for (const auto& [name, channel] : {std::pair("hazeR", "channel:r"), std::pair("hazeG", "channel:g"), std::pair("hazeB", "channel:b")}) {
            tagParam(name, "group:hazeColour");
            tagParam(name, "kind:color");
            tagParam(name, "unit:0.01");
            tagParam(name, "min:0");
            tagParam(name, "max:1");
            tagParam(name, channel);
        }
        tagParam("hazeDensity", "min:0");
        tagParam("hazeDensity", "unit:0.0001");
        tagParam("hazeStart", "quantity:length");
        tagParam("hazeStart", "min:0");
        declareFloat("focus", float(defaults.focus.distance));
        declareFloat("aperture", float(defaults.focus.aperture));
        declareFloat("blades", float(defaults.focus.blades));
        declareFloat("bladeRotation", float(defaults.focus.bladeRotation));
        declareFloat("blurLevel", float(defaults.focus.level));
        for (const char* length : {"focus", "aperture"}) {
            tagParam(length, "quantity:length");
            tagParam(length, "min:0");
        }
        tagParam("blades", "min:0");
        tagParam("blades", "max:12");
        tagParam("blades", "unit:1");
        tagParam("bladeRotation", "quantity:angle");
        tagParam("blurLevel", "min:0");
        tagParam("blurLevel", "unit:1");
        declareFloat("motionBlur", defaults.shutter.on ? 1.0f : 0.0f);
        tagParam("motionBlur", "min:0");
        tagParam("motionBlur", "max:1");
        tagParam("motionBlur", "choices:Off,On");
        declareFloat("shutter", float(defaults.shutter.angle));
        tagParam("shutter", "quantity:angle");
        tagParam("shutter", "min:0");
        tagParam("shutter", "max:360");
        declareFloat("samples", float(defaults.shutter.samples));
        tagParam("samples", "min:2");
        tagParam("samples", "max:64");
        tagParam("samples", "unit:1");
        declareFloat("phase", float(defaults.shutter.phase));
        tagParam("phase", "min:-0.5");
        tagParam("phase", "max:0.5");
        tagParam("phase", "unit:0.01");
    }

    double CameraHaze::amountAt(double distance) const {
        return on && density > 0.0 && distance > start ? 1.0 - std::exp(-density * (distance - start)) : 0.0;
    }

    double CameraFocus::blurAt(double at) const {
        return on() && at > 0.0 ? 0.5 * aperture * (level / 100.0) * std::fabs(at - distance) / at : 0.0;
    }

    std::array<double, 2> CameraFocus::sharpRange(double limit) const {
        const double farthest = std::numeric_limits<double>::infinity();
        if (!on()) {
            return {0.0, farthest};
        }
        const double part = limit / (0.5 * aperture * (level / 100.0));   // |at - distance| / at
        return {distance / (1.0 + part), part < 1.0 ? distance / (1.0 - part) : farthest};
    }

    jitnodes::GeometryHandle CameraNode::cook(jitnodes::CookContext&, const std::vector<jitnodes::GeometryHandle>&) {
        return std::make_shared<const jitnodes::Geometry>();
    }

    void CameraNode::readNodes(std::set<std::string>& names) const {
        if (const std::string& artboard = getString("artboard"); !artboard.empty()) {
            names.insert(artboard);
        }
    }

    void CameraNode::readNodeRenamed(const std::string& from, const std::string& to) {
        if (getString("artboard") == from) {
            setString("artboard", to);
        }
    }

    void CameraNode::stringChanged(const std::string& name) {
        if (name == "artboard") {
            readNodesChanged();
        }
    }

    bool cameras::isCamera(const Network& root, NodeId id) {
        return id != jitnodes::invalidNodeId && root.hasNode(id) && root.node(id).typeName() == cameraNodeType;
    }

    const std::vector<std::string>& cameras::framingParams() {
        static const std::vector<std::string> names = {"x", "y", "zoom", "rotation", "distance", "focal"};
        return names;
    }

    std::vector<NodeId> cameras::idsOf(const Network& root) {
        std::vector<NodeId> ids;
        for (const NodeId id : root.nodeIds()) {
            if (isCamera(root, id)) {
                ids.push_back(id);
            }
        }
        std::sort(ids.begin(), ids.end());
        return ids;
    }

    NodeId cameras::named(const Network& root, const std::string& name) {
        const std::vector<NodeId> all = idsOf(root);
        const auto labelled = std::find_if(all.begin(), all.end(), [&](NodeId id) { return objectLabel(root.node(id)) == name; });
        if (labelled != all.end()) {
            return *labelled;
        }
        const NodeId node = root.findNode(name);
        return isCamera(root, node) ? node : jitnodes::invalidNodeId;
    }

    Camera cameras::read(const Network& root, NodeId id) {
        if (!isCamera(root, id)) {
            throw std::runtime_error("no such camera");
        }
        const jitnodes::Node& node = root.node(id);
        const auto value = [&](const char* name) {
            try {
                return double(root.paramValueQuiet(id, name));
            } catch (const std::exception&) {
                return double(node.baseFloat(name));
            }
        };
        Camera camera;
        camera.node = id;
        const NodeId target = root.findNode(node.getString("artboard"));
        if (artboards::isArtboard(root, target)) {
            camera.artboard = artboards::read(root, target);
        } else if (const std::vector<NodeId> all = artboards::idsOf(root); !all.empty()) {
            camera.artboard = artboards::read(root, all.front());
        }
        camera.centre = BLPoint(value("x"), value("y"));
        camera.zoom = (std::max)(value("zoom"), kMinZoom);
        camera.rotation = value("rotation");
        camera.distance = (std::max)(value("distance"), kMinLens);
        camera.focal = (std::max)(value("focal"), kMinLens);
        camera.outside = CameraOutside(std::clamp(int(std::lround(value("outside"))), 0, 2));
        const auto channel = [&](const char* name) { return float(std::clamp(value(name), 0.0, 1.0)); };
        camera.haze.on = value("haze") >= 0.5;
        camera.haze.colour = newui::Color(channel("hazeR"), channel("hazeG"), channel("hazeB"), 1.0f);
        camera.haze.density = (std::max)(value("hazeDensity"), 0.0);
        camera.haze.start = (std::max)(value("hazeStart"), 0.0);
        camera.haze.fill = value("hazeFill") >= 0.5;
        camera.focus.distance = (std::max)(value("focus"), 0.0);
        camera.focus.aperture = (std::max)(value("aperture"), 0.0);
        camera.focus.blades = std::clamp(int(std::lround(value("blades"))), 0, 12);
        camera.focus.bladeRotation = value("bladeRotation");
        camera.focus.level = (std::max)(value("blurLevel"), 0.0);
        camera.shutter.on = value("motionBlur") >= 0.5;
        camera.shutter.angle = std::clamp(value("shutter"), 0.0, 360.0);
        camera.shutter.samples = std::clamp(int(std::lround(value("samples"))), 2, 64);
        camera.shutter.phase = std::clamp(value("phase"), -0.5, 0.5);
        return camera;
    }

    NodeId cameras::add(Network& root, NodeId artboard, const std::string& label) {
        const Artboard target = artboards::read(root, artboard);
        const std::vector<NodeId> all = idsOf(root);
        std::string text = label;
        for (std::size_t number = all.size() + 1; text.empty(); ++number) {
            const std::string wanted = "Camera " + std::to_string(number);
            const bool taken = std::any_of(all.begin(), all.end(), [&](NodeId id) { return objectLabel(root.node(id)) == wanted; });
            if (!taken) {
                text = wanted;
            }
        }
        const NodeId id = root.addNode(cameraNodeType, root.uniqueName(identifierOf(text)));
        jitnodes::Node& node = root.node(id);
        node.setString("artboard", root.node(artboard).name());
        node.setFloat("x", float(target.rect.w * 0.5));
        node.setFloat("y", float(target.rect.h * 0.5));
        artboards::setLabel(root, id, text);
        return id;
    }

    bool cameras::sees(const Camera& camera, double depth) {
        return camera.distance + depth >= kNearestSeen;
    }

    Matrix2D cameras::view(const Camera& camera, double width, double height, double depth) {
        if (!sees(camera, depth)) {
            throw std::invalid_argument("the plane is at or behind the camera");
        }
        const BLPoint at = camera.centreInDocument();
        const double fit = (std::min)(width / camera.artboard.rect.w, height / camera.artboard.rect.h);
        const double scale = fit * camera.zoom * (camera.focal / camera.distance) * planeScale(camera, depth);
        return Matrix2D::translation(-at.x, -at.y)
            .then(Matrix2D::rotation(-camera.rotation * kDegrees))
            .then(Matrix2D::scaling(scale))
            .then(Matrix2D::translation(width * 0.5, height * 0.5));
    }

    jitnodes::GeometryHandle cameras::parallax(const jitnodes::GeometryHandle& geometry, const Camera& camera, bool keepDepths) {
        using jitnodes::AttribClass;
        const auto* depths = geometry != nullptr ? geometry->findPointAttrib(planeDepthAttrib) : nullptr;
        const std::size_t points = geometry != nullptr ? geometry->pointCount() : 0;
        if (depths == nullptr || !geometry->hasPointAttrib("x") || std::all_of(depths->data(), depths->data() + points, [](float depth) { return depth == 0.0f; })) {
            return geometry;
        }

        const std::vector<jitnodes::Primitive>& primitives = geometry->primitives();
        std::vector<std::uint32_t> seen;
        std::vector<double> scales;
        for (std::size_t i = 0; i < primitives.size(); ++i) {
            const jitnodes::PrimPoints own = geometry->primPoints(primitives[i]);
            const double depth = own.empty() ? 0.0 : double((*depths)[own.front()]);
            if (sees(camera, depth)) {
                seen.push_back(std::uint32_t(i));
                scales.push_back(planeScale(camera, depth));
            }
        }

        std::shared_ptr<jitnodes::Geometry> placed;
        if (seen.size() == primitives.size()) {
            placed = std::make_shared<jitnodes::Geometry>(*geometry);
        } else {
            std::vector<jitnodes::PointSample> all(points);
            for (std::size_t i = 0; i < points; ++i) {
                all[i] = {std::uint32_t(i), std::uint32_t(i), 0.0f};
            }
            placed = std::make_shared<jitnodes::Geometry>(jitnodes::gatherPoints(*geometry, all));
            if (geometry->hasVertices()) {
                placed->setVertices(geometry->vertices());
            }
            for (const std::uint32_t i : seen) {
                placed->addPrimitive(primitives[i]);
            }
            jitnodes::transferPrimAttribs(*geometry, *placed, seen);
        }

        const BLPoint at = camera.centreInDocument();
        float* x = placed->x();
        float* y = placed->y();
        float* radius = placed->hasPointAttrib("radius") ? placed->pointAttrib("radius").data() : nullptr;
        for (std::size_t i = 0; i < points; ++i) {
            const double depth = double((*depths)[i]);
            if (depth == 0.0) {
                continue;
            }
            const bool drawn = sees(camera, depth);
            const double scale = drawn ? planeScale(camera, depth) : 0.0;
            if (drawn) {
                x[i] = float(at.x + (double(x[i]) - at.x) * scale);
                y[i] = float(at.y + (double(y[i]) - at.y) * scale);
            }
            if (radius != nullptr) {
                radius[i] = float(double(radius[i]) * scale);
            }
        }
        if (placed->hasAttrib(AttribClass::primitive, "stroke.width")) {
            float* widths = placed->attrib(AttribClass::primitive, "stroke.width").floats().data();
            for (std::size_t i = 0; i < scales.size(); ++i) {
                widths[i] = float(double(widths[i]) * scales[i]);
            }
        }
        if (!keepDepths) {
            placed->removeAttrib(AttribClass::point, planeDepthAttrib);
        }
        return placed;
    }

    std::array<BLPoint, 4> cameras::frame(const Camera& camera, double width, double height) {
        const Matrix2D back = view(camera, width, height).inverse();
        const auto corner = [&](double x, double y) {
            const auto at = back.apply(x, y);
            return BLPoint(at.first, at.second);
        };
        return {corner(0.0, 0.0), corner(width, 0.0), corner(width, height), corner(0.0, height)};
    }

    void registerCameraNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "A camera: the part of an artboard a render shows, moved, zoomed and turned over time";
            info.author = "curvy";
            jitnodes::NodeRegistry::instance().registerType(cameraNodeType, [] { return std::make_unique<CameraNode>(); }, info);
        });
    }

}
