#pragma once

#include "curvy/document/artboardnode.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/node.h>

#include <blend2d/blend2d.h>

#include <array>
#include <set>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const cameraNodeType = "curvyCamera";

    // What fills the part of a camera's picture that lies off its artboard. The artwork is drawn there whichever it is.
    enum class CameraOutside { Background, Pasteboard, Transparent };

    // One camera's values at one time.
    // @reflect ignore=true
    struct Camera {
        jitnodes::NodeId node = jitnodes::invalidNodeId;
        Artboard artboard;                          // the one it looks at, as it is at that time
        BLPoint centre = BLPoint(306.0, 396.0);     // in points from the artboard's top left
        double zoom = 1.0;                          // 1 fits the whole artboard into the picture
        double rotation = 0.0;                      // the camera's turn in degrees, clockwise on the screen; the picture turns the other way
        CameraOutside outside = CameraOutside::Background;

        BLPoint centreInDocument() const { return BLPoint(artboard.rect.x + centre.x, artboard.rect.y + centre.y); }
        bool operator==(const Camera& other) const {
            return node == other.node && artboard == other.artboard && centre.x == other.centre.x && centre.y == other.centre.y &&
                   zoom == other.zoom && rotation == other.rotation && outside == other.outside;
        }
        bool operator!=(const Camera& other) const { return !(*this == other); }
    };

    // A camera (docs/artboards-plan.md EX-25): it looks at one artboard of the root graph, named by its `artboard` string (empty, or a name no
    // artboard has: the first one). It holds parameters only (x, y, zoom, rotation, outside), is wired to nothing and cooks to nothing; the
    // render node reads it by name. Its name for people is its label (objectLabel).
    // @reflect ignore=true
    class CameraNode : public jitnodes::Node {
    public:
        CameraNode();

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;

    protected:
        void readNodes(std::set<std::string>& names) const override;
        void readNodeRenamed(const std::string& from, const std::string& to) override;
        void stringChanged(const std::string& name) override;
    };

    namespace cameras {

        bool isCamera(const jitnodes::Network& root, jitnodes::NodeId id);
        // x, y, zoom and rotation: what keying a camera keys.
        const std::vector<std::string>& framingParams();
        // The cameras of a document's root network, in the order they were added.
        std::vector<jitnodes::NodeId> idsOf(const jitnodes::Network& root);
        // The first camera with this label, else the one whose node has this name; invalidNodeId when there is none.
        jitnodes::NodeId named(const jitnodes::Network& root, const std::string& name);
        // The camera's values at the network's current time, as artboards::read.
        Camera read(const jitnodes::Network& root, jitnodes::NodeId id);
        // Adds a camera that frames `artboard` exactly, with no undo step. An empty label gives "Camera <n>".
        jitnodes::NodeId add(jitnodes::Network& root, jitnodes::NodeId artboard, const std::string& label = std::string());

        // Where the camera puts the document points of a layer at `depth` in a picture of width x height pixels. This is the only place a
        // camera's framing is worked out. Depth 0 is the artboard's plane, the only one until EX-26: another throws std::invalid_argument.
        jitnodes::Matrix2D view(const Camera& camera, double width, double height, double depth = 0.0);
        // What the camera sees, as the document points at the picture's corners: top left, top right, bottom right, bottom left of the picture.
        std::array<BLPoint, 4> frame(const Camera& camera, double width, double height);

    }

    void registerCameraNode();

}
