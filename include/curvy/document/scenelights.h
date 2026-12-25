#pragma once

#include "curvy/document/artworkpainter.h"
#include "curvy/document/lightnode.h"

#include <jitnodes/geo/topology.h>
#include <jitnodes/graph/renderer.h>

#include <blend2d/blend2d.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    struct Camera;

    // The lights of a picture that is being drawn, and how much of each is hidden (docs/image-effects-plan.md, EX-32). What hides a light is
    // sampled at points spread over a small disc around it. A shape hides it when its plane is nearer to the camera, or when it is on the light's own
    // plane and drawn after it.
    // @reflect ignore=true
    class SceneLights {
    public:
        // How opaque something is at each of the points around a light, 0 to 1.
        using Alphas = std::vector<float>;

        // `geometry` as it is drawn, with its planes' depths: the document's origin at pixel (originX, originY), `scale` pixels per point. It must
        // outlive this. `camera` may be null.
        SceneLights(const jitnodes::Geometry& geometry, int width, int height, double originX, double originY, double scale, const Camera* camera);

        std::size_t count() const { return lights_.size(); }
        // Whether something at `depth` that is drawn after `before` of the shapes hides the light. Splats are drawn after all of them.
        bool hides(std::size_t light, double depth, std::size_t before) const;
        // Whether all the points around the light are in the picture.
        bool within(std::size_t light) const;

        // At the points around the light, of a premultiplied picture whose pixel (0, 0) is (x, y) of the whole one; nothing outside it. `blur` is how
        // far out of focus it is, in pixels.
        Alphas alphasOf(std::size_t light, const BLImage& picture, int x, int y, double blur) const;
        // Of what hides the light among shapes [first, last) of lights::shapesWithout(geometry), and `splats` (may be null), drawn into a patch
        // around the light. Nothing when none does.
        std::optional<Alphas> alphasDrawn(std::size_t light, std::size_t first, std::size_t last, const std::vector<jitnodes::PointSample>* splats, double blur,
                                          const ArtworkPainter::EffectMap& effects, const std::function<bool(const std::string&)>& dimmed) const;

        // Puts something in front of the light.
        void cover(std::size_t light, const Alphas& alphas);
        // Everything that hides them, for a picture drawn in one pass.
        void coverAll(const ArtworkPainter::EffectMap& effects, const std::function<bool(const std::string&)>& dimmed);

        // For the picture's result, with the names of the lights' objects in `root` (may be null).
        std::vector<jitnodes::SceneLight> result(const jitnodes::Network* root) const;

    private:
        struct Seen {
            lights::Point point;
            double x = 0.0, y = 0.0;      // in pixels
            std::vector<float> through;   // what is left of it at each point
        };

        const jitnodes::Geometry& geometry_;
        int width_, height_;
        double originX_, originY_, scale_;
        double radius_;                   // of the disc, in pixels
        int blades_ = 0;
        double bladeRotation_ = 0.0;
        std::vector<Seen> lights_;
        std::vector<jitnodes::ShapeRange> shapes_;
        std::vector<BLBox> boxes_;        // of the shapes, in pixels
    };

}
