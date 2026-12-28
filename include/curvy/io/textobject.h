#pragma once

// Live texts as readers make them (docs/text-plan.md, TX-16).

#include "curvy/document/textlayout.h"

#include <jitnodes/graph/network.h>

#include <string>

namespace curvy {

    // What a point or area text says and how, in points; (x, y) is the start of the first baseline, or the box's top left corner.
    // @reflect ignore=true
    struct NewText {
        std::string text;
        TextStyle style;
        double x = 0.0, y = 0.0;
        KerningOverrides kerning;
    };

    // Puts a Text node called `name` and its Glyphs node into the network of a shape object; the look goes after the node it returns.
    jitnodes::NodeId addTextNodes(jitnodes::Network& chain, const std::string& name, const NewText& text);

    // How far a line of this text goes: to where the next letter would start.
    double advanceOf(const std::string& line, const TextStyle& style);

}
