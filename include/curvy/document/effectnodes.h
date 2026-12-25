#pragma once

#include <jitnodes/graph/imageNode.h>
#include <jitnodes/graph/network.h>

#include <string>
#include <vector>

namespace curvy {

    inline const char* const gradeNodeType = "curvyGrade";
    inline const char* const bloomNodeType = "curvyBloom";
    inline const char* const fringeNodeType = "curvyFringe";
    inline const char* const vignetteNodeType = "curvyVignette";
    inline const char* const grainNodeType = "curvyGrain";

    // The image nodes a document's picture can go through, in the order menus list them.
    // @reflect ignore=true
    struct EffectType {
        std::string type;
        std::string label;
        std::string description;
    };
    const std::vector<EffectType>& effectTypes();
    // What an effect does now in a few words, from its parameters that are not as a new node has them: "exposure +0.40, contrast 1.15".
    std::string effectSummary(jitnodes::Network& network, jitnodes::NodeId effect);

    // Colour grade. In linear light and in this order: `exposure` (stops) with `temperature` (above 0 warmer) and `tint` (above 0 towards
    // magenta), then lift, gamma and gain, then `contrast` around `pivot`, then `saturation`. Lift, gamma and gain are a colour each, where
    // 0.5 in a channel changes nothing: lift adds up to 0.1 either way, gamma and gain go up to one stop either way.
    // @reflect ignore=true
    class GradeNode : public jitnodes::ImageNode {
    public:
        GradeNode();

    protected:
        bool changesPicture() const override;
        void cookImage(jitnodes::FloatImage& picture, const jitnodes::ImageCook& cook) const override;
    };

    // Bloom: the light above `threshold` spreads into a glow that is added to the picture. `knee` is how far around the threshold it sets in softly,
    // `radius` how far the glow reaches as a fraction of the picture's height, `intensity` how much of it is added, `tint` its colour. Light above 1
    // counts in full. Where the picture is see-through the glow brings the alpha it needs to show.
    // @reflect ignore=true
    class BloomNode : public jitnodes::ImageNode {
    public:
        BloomNode();

    protected:
        bool changesPicture() const override;
        void cookImage(jitnodes::FloatImage& picture, const jitnodes::ImageCook& cook) const override;
    };

    // Chromatic aberration: red is drawn larger and blue smaller around the centre by `amount`, a fraction of the distance from it.
    // @reflect ignore=true
    class FringeNode : public jitnodes::ImageNode {
    public:
        FringeNode();

    protected:
        bool changesPicture() const override;
        void cookImage(jitnodes::FloatImage& picture, const jitnodes::ImageCook& cook) const override;
    };

    // Film grain: noise of `size` (a fraction of the picture's height), from one for all channels (`colour` 0) to one for each (1). `response` takes it
    // out of the lights: at 0 it is as strong everywhere, at 1 white has none. It follows from the frame and `seed` alone.
    // @reflect ignore=true
    class GrainNode : public jitnodes::ImageNode {
    public:
        GrainNode();

        bool dependsOnPlayhead() const override { return true; }

    protected:
        bool changesPicture() const override;
        void cookImage(jitnodes::FloatImage& picture, const jitnodes::ImageCook& cook) const override;
    };

    // Vignette: mixes the picture towards a colour from the centre outwards. Distances are fractions of half the picture's width and height;
    // `size` is where it starts, `softness` how far it takes to reach `amount`. `roundness` goes from the picture's own shape (0) to a circle
    // (1). The alpha of the picture stays.
    // @reflect ignore=true
    class VignetteNode : public jitnodes::ImageNode {
    public:
        VignetteNode();

    protected:
        bool changesPicture() const override;
        void cookImage(jitnodes::FloatImage& picture, const jitnodes::ImageCook& cook) const override;
    };

    void registerEffectNodes();

}
