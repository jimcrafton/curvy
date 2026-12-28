#include "curvy/io/textobject.h"

#include "curvy/document/textnode.h"

#include <cmath>
#include <utility>

namespace curvy {

    jitnodes::NodeId addTextNodes(jitnodes::Network& chain, const std::string& name, const NewText& text) {
        const jitnodes::NodeId id = chain.addNode(textNodeType, name);
        jitnodes::Node& node = chain.node(id);
        const TextStyle& style = text.style;
        node.setString("text", text.text);
        if (!style.font.empty()) {
            node.setString("font", style.font);
        }
        if (!text.kerning.empty()) {
            node.setString("kerning", kerningToText(text.kerning));
        }
        if (!style.axes.empty()) {
            node.setString("axes", axisValuesToText(style.axes));
        }
        const std::pair<const char*, double> values[] = {{"x", text.x}, {"y", text.y}, {"size", style.size}, {"bold", style.bold ? 1.0 : 0.0},
                                                         {"italic", style.italic ? 1.0 : 0.0}, {"weight", style.weight}, {"fontWidth", style.fontWidth},
                                                         {"slant", style.slant}, {"opticalSize", style.opticalSize}, {"tracking", style.tracking},
                                                         {"leading", style.leading}, {"baseline", style.baseline},
                                                         {"align", style.justify ? 3.0 : std::round(style.align * 2.0)},
                                                         {"autoKern", style.autoKern ? 1.0 : 0.0}};
        for (const auto& [param, value] : values) {
            node.setFloat(param, float(value));
        }
        if (style.area) {
            node.setFloat("kind", 1.0f);
            node.setFloat("width", float(style.width));
            node.setFloat("height", float(style.height));
        }
        const jitnodes::NodeId glyphs = chain.addNode(glyphsNodeType, "glyphs");
        chain.connect(id, glyphs);
        return glyphs;
    }

    double advanceOf(const std::string& line, const TextStyle& style) {
        const TextLayout layout = layoutText(line, style);
        return layout.lines.empty() ? 0.0 : layout.lines.back().width + (line.empty() ? 0.0 : layout.tracking);
    }

}
