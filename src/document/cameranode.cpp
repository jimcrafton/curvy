#include "curvy/document/cameranode.h"

#include "curvy/document/objectnode.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace curvy {

    using jitnodes::Matrix2D;
    using jitnodes::Network;
    using jitnodes::NodeId;

    namespace {

        constexpr double kMinZoom = 0.001;
        constexpr double kDegrees = 3.14159265358979323846 / 180.0;

    }

    CameraNode::CameraNode() : Node(cameraNodeType, 0) {
        const Camera defaults;
        declareString("artboard", "");
        declareFloat("x", float(defaults.centre.x));
        declareFloat("y", float(defaults.centre.y));
        declareFloat("zoom", float(defaults.zoom));
        declareFloat("rotation", float(defaults.rotation));
        declareFloat("outside", float(defaults.outside));
        tagParam("x", "quantity:length");
        tagParam("y", "quantity:length");
        tagParam("zoom", "min:0.001");
        tagParam("zoom", "unit:0.01");
        tagParam("rotation", "quantity:angle");
        tagParam("outside", "min:0");
        tagParam("outside", "max:2");
        tagParam("outside", "choices:Background,Pasteboard,Transparent");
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
        static const std::vector<std::string> names = {"x", "y", "zoom", "rotation"};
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
        camera.outside = CameraOutside(std::clamp(int(std::lround(value("outside"))), 0, 2));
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

    Matrix2D cameras::view(const Camera& camera, double width, double height, double depth) {
        if (depth != 0.0) {
            throw std::invalid_argument("a camera sees only the artboard's plane, depth 0");
        }
        const BLPoint at = camera.centreInDocument();
        const double fit = (std::min)(width / camera.artboard.rect.w, height / camera.artboard.rect.h);
        return Matrix2D::translation(-at.x, -at.y)
            .then(Matrix2D::rotation(-camera.rotation * kDegrees))
            .then(Matrix2D::scaling(fit * camera.zoom))
            .then(Matrix2D::translation(width * 0.5, height * 0.5));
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
