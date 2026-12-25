#pragma once

#include <jitnodes/graph/imageNode.h>
#include <jitnodes/graph/network.h>

#include <map>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const flareNodeType = "curvyFlare";

    // Lens flare: the light a bright point scatters in a lens, added to the picture around each light of it (RenderResult::lights) that the `light`
    // string names, by name or label, or every one when it is empty. Each part has a switch and settings: a glow, a halo ring, streaks (a
    // `streakCount` of 0 takes the camera's blades), an anamorphic streak, ghosts along the line through the middle of the picture and dust on the lens,
    // placed by `seed` alone. A light that is covered gives as much less; one outside the picture gives ghosts, fainter with every step away, and
    // the rest only right at the edge. Sizes and lengths are fractions of the picture's height, anamorphicLength of its width.
    // @reflect ignore=true
    class FlareNode : public jitnodes::ImageNode {
    public:
        FlareNode();

    protected:
        bool changesPicture() const override;
        bool changesPicture(const jitnodes::ImageCook& cook) const override;
        void cookImage(jitnodes::FloatImage& picture, const jitnodes::ImageCook& cook) const override;

    private:
        bool on(const char* part) const { return getFloat(part) >= 0.5f; }
        bool takes(const jitnodes::SceneLight& light) const;
    };

    // The `preset` of a flare: choosing one sets the parts (GraphDocument::writeGraphFloat does it, so it is one undo step), and
    // changing a part afterwards makes it Custom.
    namespace flarepresets {

        // "Custom", then the presets.
        const std::vector<std::string>& names();
        // What writing `value` into `param` of `node` sets besides; empty but for a flare's preset.
        std::map<std::string, float> partsSetBy(const jitnodes::Node& node, const std::string& param, float value);
        void partChanged(jitnodes::Node& node, const std::string& param);

    }

    void registerFlareNode();

}
