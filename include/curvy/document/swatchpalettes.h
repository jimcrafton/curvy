#pragma once

#include "curvy/document/gradient.h"

#include <jitnodes/graph/node.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // A swatch: a colour (red, green, blue and alpha in 0..1) with an optional name. A plain one (link 0) is a copy of the colour: nothing refers
    // to it. A linked one has a number that is unique in the document; a colour row that was given it carries the node tag swatchlinks::tag(link, group),
    // and changing the swatch's colour recolours every such row (see SketchDocument::replaceSwatch).
    // @reflect ignore=true
    struct Swatch {
        float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
        std::string name;
        std::uint32_t link = 0;
        // A gradient swatch: its kind, stops, spread and blend (ofGradient); the colour is the first stop's. A linked one ties a whole fill or
        // stroke (swatchlinks::paintGroup), which keeps its own axis, aspect and skew.
        std::optional<Gradient> gradient;

        static Swatch ofGradient(const Gradient& gradient);
        // What a fill or stroke painted with `own`, or with one colour, becomes.
        Gradient appliedTo(const std::optional<Gradient>& own) const;

        bool sameColor(const Swatch& other) const { return r == other.r && g == other.g && b == other.b && a == other.a && gradient == other.gradient; }
        bool operator==(const Swatch& other) const { return sameColor(other) && name == other.name && link == other.link; }
    };

    // The node tags and parameters that tie a colour row to a linked swatch.
    namespace swatchlinks {
        // The group a gradient swatch's tie names: the whole paint of the node, not a colour row.
        inline constexpr const char* paintGroup = "paint";
        // "swatch:<link>:<group>", group being the colour row's group tag (the colour parameters tagged group:<group> and kind:color).
        std::string tag(std::uint32_t link, const std::string& group);
        bool parse(const std::string& tag, std::uint32_t& link, std::string& group);
        // Removes the node's ties of the colour row `group` (a colour set by hand is no longer the swatch's); the caller records the undo step.
        void untie(jitnodes::Node& node, const std::string& group);
        // The parameter names of the colour row `group` of a node (channel:r|g|b|a tags); false without r, g and b. `a` stays empty without alpha.
        // @reflect ignore=true
        struct Channels {
            std::string r, g, b, a;
        };
        bool channels(const jitnodes::Node& node, const std::string& group, Channels& out);
        // The colour rows of the node that are tied to a swatch (their groups).
        std::vector<std::string> tiedGroups(const jitnodes::Node& node);
        // Whether the parameter is one a gradient swatch sets on a fill or stroke: changing it unties the node.
        bool ofPaint(const jitnodes::Node& node, const std::string& param);
        // Whether a channel of the colour row (for paintGroup, what the swatch sets) has keys or an expression, on the base or on an animation layer.
        bool animated(const jitnodes::Node& node, const std::string& group);
    }

    // How a colour is used in the graph: `rows` colour rows (a fill's or a stroke's colour) have it, in `groups` different networks (a layer's or a
    // group's contents). Colours are compared as 8-bit values.
    // @reflect ignore=true
    struct ColorUse {
        Swatch color;
        std::size_t rows = 0;
        std::size_t groups = 0;
    };

    // A named list of swatches; a document keeps one or more of them, one active.
    // @reflect ignore=true
    struct Palette {
        std::string name;
        std::vector<Swatch> swatches;

        bool operator==(const Palette& other) const { return name == other.name && swatches == other.swatches; }
    };

    // The swatches a new document starts with: black, white, three greys and the primary and secondary colours.
    Palette makeDefaultPalette();

}
