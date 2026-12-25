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

    // A camera's haze: what it sees farther than `start` is mixed toward `colour`, more with every point.
    // @reflect ignore=true
    struct CameraHaze {
        bool on = false;
        newui::Color colour = newui::Color(0.75f, 0.82f, 0.9f, 1.0f);   // sRGB; its alpha is not used
        double density = 0.0005;                    // per point: at 1 / density points past the start, 63% haze
        double start = 1000.0;                      // points from the camera
        bool fill = false;                          // the background is hazed too, as much as the farthest plane

        // How much of a plane this far from the camera is haze, 0 to 1.
        double amountAt(double distance) const;
        bool operator==(const CameraHaze& other) const {
            return on == other.on && colour.r == other.colour.r && colour.g == other.colour.g && colour.b == other.colour.b &&
                   density == other.density && start == other.start && fill == other.fill;
        }
    };

    // What a camera has in focus: a plane nearer or farther than `distance` is blurred, more the wider the lens is open.
    // @reflect ignore=true
    struct CameraFocus {
        double distance = 1000.0;                   // points from the camera to what is sharp
        double aperture = 0.0;                      // how wide the lens is open, in points; 0: everything is sharp
        int blades = 0;                             // the opening is a polygon with 3 to 12 corners; fewer than 3: round
        double bladeRotation = 0.0;                 // degrees clockwise in the picture; at 0 a corner points up
        double level = 100.0;                       // percent of the blur

        bool on() const { return aperture > 0.0 && level > 0.0; }
        // The radius, in points on the artboard's plane, of what a point this far from the camera becomes.
        double blurAt(double distance) const;
        // The nearest and the farthest distance at which that radius is at most `limit`; the farthest may be infinite.
        std::array<double, 2> sharpRange(double limit) const;
        bool operator==(const CameraFocus& other) const {
            return distance == other.distance && aperture == other.aperture && blades == other.blades && bladeRotation == other.bladeRotation &&
                   level == other.level;
        }
    };

    // How long a camera's shutter is open for a frame, which is how far what moves is smeared (docs/image-effects-plan.md EX-33).
    // @reflect ignore=true
    struct CameraShutter {
        bool on = false;                            // motion blur
        double angle = 180.0;                       // degrees, 0 to 360; 360 is open for the whole frame
        int samples = 8;                            // how many moments a frame is averaged from, 2 to 64
        double phase = 0.0;                         // -0.5 to 0.5 of the time it is open: 0 centres that on the frame, 0.5 opens at the frame

        bool blurs() const { return on && angle > 0.0; }
        bool operator==(const CameraShutter& other) const {
            return on == other.on && angle == other.angle && samples == other.samples && phase == other.phase;
        }
    };

    // One camera's values at one time.
    // @reflect ignore=true
    struct Camera {
        jitnodes::NodeId node = jitnodes::invalidNodeId;
        Artboard artboard;                          // the one it looks at, as it is at that time
        BLPoint centre = BLPoint(306.0, 396.0);     // in points from the artboard's top left
        double zoom = 1.0;                          // 1 fits the whole artboard into the picture
        double rotation = 0.0;                      // the camera's turn in degrees, clockwise on the screen; the picture turns the other way
        CameraOutside outside = CameraOutside::Background;
        double distance = 1000.0;                   // points from the camera to the artboard's plane, at least 1
        double focal = 1000.0;                      // focal length in points: a plane that far from the camera is seen at `zoom`
        CameraHaze haze;
        CameraFocus focus;
        CameraShutter shutter;

        BLPoint centreInDocument() const { return BLPoint(artboard.rect.x + centre.x, artboard.rect.y + centre.y); }
        bool operator==(const Camera& other) const {
            return node == other.node && artboard == other.artboard && centre.x == other.centre.x && centre.y == other.centre.y &&
                   zoom == other.zoom && rotation == other.rotation && outside == other.outside && distance == other.distance && focal == other.focal &&
                   haze == other.haze && focus == other.focus && shutter == other.shutter;
        }
        bool operator!=(const Camera& other) const { return !(*this == other); }
    };

    // A camera (docs/artboards-plan.md EX-25): it looks at one artboard of the root graph, named by its `artboard` string (empty, or a name no
    // artboard has: the first one). It holds parameters only (x, y, zoom, rotation, outside, distance, focal, haze..., focus..., motionBlur...), is wired to nothing and cooks
    // to nothing; the render node reads it by name. Its name for people is its label (objectLabel).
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
        // x, y, zoom, rotation, distance and focal: what keying a camera keys.
        const std::vector<std::string>& framingParams();
        // The cameras of a document's root network, in the order they were added.
        std::vector<jitnodes::NodeId> idsOf(const jitnodes::Network& root);
        // The first camera with this label, else the one whose node has this name; invalidNodeId when there is none.
        jitnodes::NodeId named(const jitnodes::Network& root, const std::string& name);
        // The camera's values at the network's current time, as artboards::read.
        Camera read(const jitnodes::Network& root, jitnodes::NodeId id);
        // Adds a camera that frames `artboard` exactly, with no undo step. An empty label gives "Camera <n>".
        jitnodes::NodeId add(jitnodes::Network& root, jitnodes::NodeId artboard, const std::string& label = std::string());

        // False for a plane at the camera (nearer than 0.01 points) or behind it, which is not drawn. `depth` is in points from the
        // artboard's plane: above 0 farther from the camera, below 0 nearer. The artboard's own plane is always seen.
        bool sees(const Camera& camera, double depth);
        // Where the camera puts the document points of a layer at `depth` in a picture of width x height pixels. This is the only place a
        // camera's framing is worked out. Throws std::invalid_argument for a plane the camera does not see.
        jitnodes::Matrix2D view(const Camera& camera, double width, double height, double depth = 0.0);
        // `geometry` as the camera sees its planes, on the artboard's plane: what view() at depth 0 then puts where view() at each plane's
        // depth would. The points move, stroke widths and sprite radii scale with them, and what the camera does not see is left out. The
        // depths are the points' planeDepthAttrib, which goes unless `keepDepths`; geometry without one (or all 0) is returned as it is.
        jitnodes::GeometryHandle parallax(const jitnodes::GeometryHandle& geometry, const Camera& camera, bool keepDepths = false);
        // What the camera sees, as the document points at the picture's corners: top left, top right, bottom right, bottom left of the picture.
        std::array<BLPoint, 4> frame(const Camera& camera, double width, double height);

    }

    void registerCameraNode();

}
