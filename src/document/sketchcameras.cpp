#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"

#include <jitnodes/graph/serialize.h>

#include <cmath>
#include <stdexcept>

namespace curvy {

    using jitnodes::NodeId;

    namespace {

        void setChanged(std::map<std::string, float>& values, const char* name, double was, double wanted) {
            if (float(was) != float(wanted)) {
                values[name] = float(wanted);
            }
        }

        std::map<std::string, float> framingChanges(const Camera& now, const BLPoint& centre, double zoom, double rotation) {
            std::map<std::string, float> values;
            setChanged(values, "x", now.centre.x, centre.x);
            setChanged(values, "y", now.centre.y, centre.y);
            setChanged(values, "zoom", now.zoom, zoom);
            setChanged(values, "rotation", now.rotation, rotation);
            return values;
        }

    }

    std::vector<NodeRef> SketchDocument::cameras() const {
        std::vector<NodeRef> refs;
        for (const NodeId id : cameras::idsOf(network())) {
            refs.push_back(NodeRef(id));
        }
        return refs;
    }

    void SketchDocument::requireCamera(const NodeRef& node) const {
        if (!isCamera(node)) {
            throw std::runtime_error("no such camera");
        }
    }

    Camera SketchDocument::camera(const NodeRef& node) const {
        requireCamera(node);
        return cameras::read(network(), node.id);
    }

    BLSizeI SketchDocument::outputSize(const NodeRef& camera) const {
        const Artboard board = this->camera(camera).artboard;
        const NodeId render = objecttree::rootRenderOf(network());
        return render != jitnodes::invalidNodeId ? outputSizeOf(network().node(render), board) : outputSizeOf(RenderNode(), board);
    }

    std::array<BLPoint, 4> SketchDocument::cameraFrame(const NodeRef& node) const {
        const BLSizeI size = outputSize(node);
        return cameras::frame(camera(node), double(size.w), double(size.h));
    }

    NodeRef SketchDocument::activeCamera() const {
        if (!cameras::isCamera(network(), activeCamera_)) {
            const std::vector<NodeId> all = cameras::idsOf(network());
            activeCamera_ = all.empty() ? jitnodes::invalidNodeId : all.front();
        }
        return activeCamera_ != jitnodes::invalidNodeId ? NodeRef(activeCamera_) : NodeRef();
    }

    void SketchDocument::setActiveCamera(const NodeRef& node) {
        requireUnlocked();
        requireCamera(node);
        if (node == activeCamera()) {
            return;
        }
        activeCamera_ = node.id;
        pushActive();
        updateAllViews();
        onActiveCameraChanged(*this);
    }

    void SketchDocument::pushActive() {
        pushSheets(network(), activeArtboard().id, activeCamera().id);
    }

    NodeRef SketchDocument::addCamera(const NodeRef& artboard, const std::string& name) {
        requireUnlocked();
        requireArtboard(artboard);
        const std::string label = name.empty() ? name : trimmedLabel(name);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeId id = cameras::add(network(), artboard.id, label);
        commitGraphEdit(before, "Add Camera");
        return NodeRef(id);
    }

    void SketchDocument::removeCamera(const NodeRef& node) {
        requireUnlocked();
        requireCamera(node);
        removeGraphNodes({node}, "Remove Camera");
    }

    void SketchDocument::renameCamera(const NodeRef& node, const std::string& name) {
        requireUnlocked();
        requireCamera(node);
        const std::string label = trimmedLabel(name);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        artboards::setLabel(network(), node.id, label);
        commitGraphEdit(before, "Rename Camera");
    }

    void SketchDocument::setCameraArtboard(const NodeRef& node, const NodeRef& artboard) {
        requireUnlocked();
        requireCamera(node);
        requireArtboard(artboard);
        const std::string& name = this->node(artboard).name();
        if (this->node(node).getString("artboard") != name) {
            setGraphString(node, "artboard", name);
        }
    }

    void SketchDocument::setCameraFraming(const NodeRef& node, const BLPoint& centre, double zoom, double rotation, const std::string& description) {
        requireUnlocked();
        const Camera now = camera(node);
        if (!(zoom > 0.0)) {
            throw std::runtime_error("a camera's zoom must be above 0");
        }
        const std::map<std::string, float> values = framingChanges(now, centre, zoom, rotation);
        if (!values.empty()) {
            setGraphFloats(node, values, description);
        }
    }

    void SketchDocument::writeCameraFraming(const NodeRef& node, const BLPoint& centre, double zoom, double rotation) {
        for (const auto& [name, value] : framingChanges(camera(node), centre, zoom, rotation)) {
            writeGraphFloat(node, name, value);
        }
    }

    void SketchDocument::setCameraOutside(const NodeRef& node, CameraOutside outside) {
        requireUnlocked();
        if (camera(node).outside != outside) {
            setGraphFloats(node, {{"outside", float(outside)}}, "Camera Outside");
        }
    }

    void SketchDocument::setCameraLens(const NodeRef& node, double distance, double focal, const std::string& description) {
        requireUnlocked();
        const Camera now = camera(node);
        if (!(distance >= 1.0) || !(focal >= 1.0)) {
            throw std::runtime_error("a camera's distance and focal length must be at least 1");
        }
        std::map<std::string, float> values;
        setChanged(values, "distance", now.distance, distance);
        setChanged(values, "focal", now.focal, focal);
        if (!values.empty()) {
            setGraphFloats(node, values, description);
        }
    }

    void SketchDocument::setCameraHaze(const NodeRef& node, const CameraHaze& haze, const std::string& description) {
        requireUnlocked();
        const CameraHaze now = camera(node).haze;
        if (!(haze.density >= 0.0) || !(haze.start >= 0.0)) {
            throw std::runtime_error("a haze's density and start must be at least 0");
        }
        std::map<std::string, float> values;
        setChanged(values, "haze", now.on ? 1.0 : 0.0, haze.on ? 1.0 : 0.0);
        setChanged(values, "hazeR", now.colour.r, haze.colour.r);
        setChanged(values, "hazeG", now.colour.g, haze.colour.g);
        setChanged(values, "hazeB", now.colour.b, haze.colour.b);
        setChanged(values, "hazeDensity", now.density, haze.density);
        setChanged(values, "hazeStart", now.start, haze.start);
        setChanged(values, "hazeFill", now.fill ? 1.0 : 0.0, haze.fill ? 1.0 : 0.0);
        if (!values.empty()) {
            setGraphFloats(node, values, description);
        }
    }

    void SketchDocument::setCameraFocus(const NodeRef& node, const CameraFocus& focus, const std::string& description) {
        requireUnlocked();
        const CameraFocus now = camera(node).focus;
        if (!(focus.distance >= 0.0) || !(focus.aperture >= 0.0) || !(focus.level >= 0.0)) {
            throw std::runtime_error("a camera's focus, aperture and blur level must be at least 0");
        }
        if (focus.blades != 0 && (focus.blades < 3 || focus.blades > 12)) {
            throw std::runtime_error("a camera's blades are 0 (round) or 3 to 12");
        }
        if (!std::isfinite(focus.distance) || !std::isfinite(focus.aperture) || !std::isfinite(focus.level) || !std::isfinite(focus.bladeRotation)) {
            throw std::runtime_error("a camera's focus values are finite numbers");
        }
        std::map<std::string, float> values;
        setChanged(values, "focus", now.distance, focus.distance);
        setChanged(values, "aperture", now.aperture, focus.aperture);
        setChanged(values, "blades", now.blades, focus.blades);
        setChanged(values, "bladeRotation", now.bladeRotation, focus.bladeRotation);
        setChanged(values, "blurLevel", now.level, focus.level);
        if (!values.empty()) {
            setGraphFloats(node, values, description);
        }
    }

    void SketchDocument::setCameraShutter(const NodeRef& node, const CameraShutter& shutter, const std::string& description) {
        requireUnlocked();
        const CameraShutter now = camera(node).shutter;
        if (!(shutter.angle >= 0.0 && shutter.angle <= 360.0)) {
            throw std::runtime_error("a camera's shutter is an angle from 0 to 360 degrees");
        }
        if (shutter.samples < 2 || shutter.samples > 64) {
            throw std::runtime_error("a camera's samples are 2 to 64");
        }
        if (!(shutter.phase >= -0.5 && shutter.phase <= 0.5)) {
            throw std::runtime_error("a camera's phase is -0.5 to 0.5");
        }
        std::map<std::string, float> values;
        setChanged(values, "motionBlur", now.on ? 1.0 : 0.0, shutter.on ? 1.0 : 0.0);
        setChanged(values, "shutter", now.angle, shutter.angle);
        setChanged(values, "samples", now.samples, shutter.samples);
        setChanged(values, "phase", now.phase, shutter.phase);
        if (!values.empty()) {
            setGraphFloats(node, values, description);
        }
    }

    void SketchDocument::focusCameraAt(const NodeRef& node, double distance) {
        requireUnlocked();
        CameraFocus focus = camera(node).focus;
        if (!this->node(node).expression("focus").empty()) {
            throw std::runtime_error("the focus of " + objectLabel(this->node(node)) + " is driven by an expression");
        }
        if (!(distance >= 0.0)) {
            throw std::runtime_error("a camera's focus must be at least 0");
        }
        if (autoKey() || this->node(node).isAnimated("focus")) {
            setGraphKey(node, "focus", float(distance));
            return;
        }
        focus.distance = distance;
        setCameraFocus(node, focus, "Focus");
    }

    std::optional<double> SketchDocument::depthSeenAt(const NodeRef& node, const BLPoint& at, double tolerance) {
        const jitnodes::GeometryHandle seen = cameras::parallax(artwork(), camera(node), true);
        const std::optional<ShapeHit> hit = seen != nullptr ? ShapeGeometry(*seen).hitAt(float(at.x), float(at.y), float(tolerance)) : std::nullopt;
        if (!hit) {
            return std::nullopt;
        }
        const auto* depths = seen->findPointAttrib(planeDepthAttrib);
        const jitnodes::PrimPoints first = seen->primPoints(seen->primitives()[hit->first]);
        return depths != nullptr && !first.empty() ? double((*depths)[first.front()]) : 0.0;
    }

    std::string SketchDocument::refuseCameraFraming(const NodeRef& node, const BLPoint& centre, double zoom, double rotation) {
        const jitnodes::Node& cameraNode = this->node(node);
        for (const auto& [name, value] : framingChanges(camera(node), centre, zoom, rotation)) {
            if (!cameraNode.expression(name).empty()) {
                return "the " + name + " of " + objectLabel(cameraNode) + " is driven by an expression";
            }
            if (const std::string why = refuseGraphFloat(node, name, value); !why.empty()) {
                return why;
            }
        }
        return std::string();
    }

    void SketchDocument::setRenderSource(const NodeRef& source) {
        requireUnlocked();
        const NodeId render = objecttree::rootRenderOf(network());
        if (render == jitnodes::invalidNodeId) {
            throw std::runtime_error("the document has no render node");
        }
        if (source.valid() && !isArtboard(source) && !isCamera(source)) {
            throw std::runtime_error("a render's source is an artboard or a camera");
        }
        const std::string name = source.valid() ? node(source).name() : std::string();
        if (network().node(render).getString("source") != name) {
            setGraphString(NodeRef(render), "source", name);
        }
    }

    NodeRef SketchDocument::renderSource() const {
        const NodeId render = objecttree::rootRenderOf(network());
        const NodeId source = render != jitnodes::invalidNodeId ? network().findNode(network().node(render).getString("source")) : jitnodes::invalidNodeId;
        return source != jitnodes::invalidNodeId ? NodeRef(source) : NodeRef();
    }

}
