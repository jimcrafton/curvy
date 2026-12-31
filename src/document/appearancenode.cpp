#include "curvy/document/appearancenode.h"

#include "curvy/document/textnode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>

namespace curvy {

    AppearanceNode::AppearanceNode(const char* type, Kind kind) : Node(type, 1), kind_(kind) {
        declareFloat("visible", 1.0f);
        declareFloat("r", 0.0f);
        declareFloat("g", 0.0f);
        declareFloat("b", 0.0f);
        declareFloat("alpha", 1.0f);
        declareFloat("opacity", 1.0f);
        declareFloat("intensity", 0.0f);
        tagParam("intensity", "min:-10");
        tagParam("intensity", "max:10");
        tagParam("intensity", "unit:0.01");
        for (const char* channel : {"r", "g", "b"}) {
            tagParam(channel, "group:color");
            tagParam(channel, "kind:color");
            tagParam(channel, std::string("channel:") + channel);
            tagParam(channel, "unit:0.01");
        }
        tagParam("alpha", "group:color");
        tagParam("alpha", "kind:color");
        tagParam("alpha", "channel:a");
        tagParam("alpha", "unit:0.01");
        tagParam("opacity", "unit:0.01");
        for (const char* unitRange : {"visible", "opacity", "alpha"}) {
            tagParam(unitRange, "min:0");
            tagParam(unitRange, "max:1");
        }
        tagParam("opacity", "combine:multiply");
        tagParam("visible", "combine:override");
        if (kind_ == Kind::Fill) {
            declareFloat("evenOdd", 0.0f);
            tagParam("evenOdd", "min:0");
            tagParam("evenOdd", "max:1");
        } else {
            declareFloat("width", 1.0f);
            tagParam("width", "min:0");
            tagParam("width", "quantity:length");
            declareFloat("cap", 0.0f);
            declareFloat("join", 0.0f);
            declareFloat("miter", 4.0f);
        }
    }

    jitnodes::GeometryHandle AppearanceNode::cook(jitnodes::CookContext&, const std::vector<jitnodes::GeometryHandle>& inputs) {
        const jitnodes::GeometryHandle& input = inputs.front();
        if (getFloat("visible") == 0.0f || input->primitiveCount() == 0) {
            return input;
        }
        auto stamped = std::make_shared<jitnodes::Geometry>(*input);
        stamp(*stamped);
        return stamped;
    }

    void AppearanceNode::stamp(jitnodes::Geometry& geometry) const {
        const std::string prefix = kind_ == Kind::Fill ? "fill." : "stroke.";
        const float alpha = getFloat("alpha") * getFloat("opacity");
        const std::pair<const char*, float> values[] = {{"r", getFloat("r")}, {"g", getFloat("g")}, {"b", getFloat("b")}, {"a", alpha}};
        for (const auto& [name, value] : values) {
            fillColumn(geometry, prefix + name, value);
        }
        const std::string alphaName = prefix + "a";
        if (geometry.hasAttrib(jitnodes::AttribClass::primitive, textattribs::glyphOpacity)) {
            jitnodes::AlignedArray<float>& alphas = geometry.attrib(jitnodes::AttribClass::primitive, alphaName).floats();
            const jitnodes::AttribArray& own = *geometry.findAttrib(jitnodes::AttribClass::primitive, textattribs::glyphOpacity);
            for (std::size_t i = 0; i < geometry.primitiveCount(); ++i) {
                alphas[i] *= own.at(i);
            }
        }
        if (kind_ == Kind::Fill && geometry.hasAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTint)) {
            const std::pair<const char*, const char*> channels[] = {{"r", textattribs::glyphTintR}, {"g", textattribs::glyphTintG}, {"b", textattribs::glyphTintB}};
            const jitnodes::AttribArray& amount = *geometry.findAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTint);
            for (const auto& [name, own] : channels) {
                float* column = geometry.attrib(jitnodes::AttribClass::primitive, prefix + name).floats().data();
                const jitnodes::AttribArray* tint = geometry.findAttrib(jitnodes::AttribClass::primitive, own);
                for (std::size_t i = 0; tint != nullptr && i < geometry.primitiveCount(); ++i) {
                    column[i] += (tint->at(i) - column[i]) * amount.at(i);
                }
            }
        }
        // Most shapes have none, and their geometry goes without the column.
        const float intensity = std::clamp(getFloat("intensity"), -10.0f, 10.0f);
        if (intensity != 0.0f || geometry.hasAttrib(jitnodes::AttribClass::primitive, prefix + "intensity")) {
            fillColumn(geometry, prefix + "intensity", intensity);
        }
        const char* extras[] = {"evenOdd", "width", "cap", "join", "miter"};
        for (const char* name : extras) {
            if (!hasFloat(name)) {
                continue;
            }
            fillColumn(geometry, prefix + name, getFloat(name));
        }
    }

    void AppearanceNode::fillColumn(jitnodes::Geometry& geometry, const std::string& name, float value) {
        jitnodes::AlignedArray<float>& column = geometry.attrib(jitnodes::AttribClass::primitive, name).floats();
        for (std::size_t i = 0; i < geometry.primitiveCount(); ++i) {
            column[i] = value;
        }
    }

    void registerAppearanceNodes() {
        static std::once_flag once;
        std::call_once(once, [] {
            auto& registry = jitnodes::NodeRegistry::instance();
            const auto info = [](const char* description) {
                jitnodes::NodeTypeInfo result;
                result.description = description;
                result.author = "curvy";
                return result;
            };
            registry.registerType(fillNodeType, [] { return std::make_unique<AppearanceNode>(fillNodeType, AppearanceNode::Kind::Fill); },
                                  info("Fill look: colour, gradient or swatch, opacity"));
            registry.registerType(strokeNodeType, [] { return std::make_unique<AppearanceNode>(strokeNodeType, AppearanceNode::Kind::Stroke); },
                                  info("Stroke look: colour, width, caps, joins and dashes"));
        });
    }

}
