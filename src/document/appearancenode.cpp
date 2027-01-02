#include "curvy/document/appearancenode.h"

#include "curvy/document/functionpaint.h"
#include "curvy/document/textnode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

namespace curvy {

    namespace {

        constexpr double kSameTime = 1e-6;

        // What the transforms right before a node did to the points: a gradient that goes by the shape's box turns with the shape.
        jitnodes::Matrix2D transformBefore(const jitnodes::CookContext& context) {
            jitnodes::Matrix2D total;
            if (context.network == nullptr) {
                return total;
            }
            const jitnodes::Network& network = *context.network;
            jitnodes::NodeId id = network.inputOf(context.node, 0);
            while (network.hasNode(id)) {
                const jitnodes::Node& node = network.node(id);
                const bool transform = node.typeName() == "transform";
                if (node.frozen() || node.inputCount() == 0 || (!transform && !node.bypassed() && dynamic_cast<const AppearanceNode*>(&node) == nullptr)) {
                    break;
                }
                if (transform && !node.bypassed()) {
                    total = jitnodes::transformParamsMatrix(node).then(node.transformOffset()).then(total);
                }
                id = network.inputOf(id, 0);
            }
            return total.invertible() ? total : jitnodes::Matrix2D();
        }

    }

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

        const auto choice = [this](const char* name, const char* choices) {
            declareFloat(name, 0.0f);
            tagParam(name, std::string("choices:") + choices);
            tagParam(name, "combine:override");
            tagParam(name, "keys:hold");
        };
        choice("paint", "Solid,Linear,Radial,Points,Conic,Function");
        choice("spread", "Pad,Repeat,Reflect");
        choice("axis", "Angle,Box,User");
        choice("colorSpace", "sRGB,Linear");
        declareString(stopsParam, "");
        declareString(stopListsParam, "");
        declareFloat(stopsKeyParam, 0.0f);
        tagParam(stopsKeyParam, "kind:pose");
        const std::pair<const char*, float> numbers[] = {{"startX", 0.0f}, {"startY", 0.5f}, {"endX", 1.0f}, {"endY", 0.5f}, {"aspect", 1.0f}, {"skew", 0.0f},
                                                         {"focusX", 0.0f}, {"focusY", 0.0f}};
        for (const auto& [name, value] : numbers) {
            declareFloat(name, value);
            tagParam(name, "unit:0.01");
        }
        tagParam("aspect", "min:0.01");
        tagParam("aspect", "combine:multiply");
        declareFloat("angle", 0.0f);
        tagParam("angle", "quantity:angle");
        choice("perLetter", "Whole text,Each letter");
        declareString(functionParam, FunctionPaint::kStarting);
        for (const char* name : numberParams) {
            declareFloat(name, 0.0f);
            tagParam(name, "unit:0.01");
        }
        if (kind_ == Kind::Stroke) {
            choice("alongStroke", "Off,On");
        }
    }

    const std::vector<std::string>& AppearanceNode::gradientParams() {
        static const std::vector<std::string> names = {"spread", "axis", "colorSpace", stopsKeyParam, "startX", "startY", "endX", "endY", "aspect", "skew", "focusX", "focusY", "angle", "alongStroke", "perLetter",
                                                       numberParams[0], numberParams[1], numberParams[2], numberParams[3]};
        return names;
    }

    // "1=<stops>|2=<stops>"
    std::map<int, std::string> AppearanceNode::stopLists() const {
        std::map<int, std::string> lists;
        std::istringstream in(getString(stopListsParam));
        for (std::string one; std::getline(in, one, '|');) {
            const std::size_t equals = one.find('=');
            const int number = std::atoi(one.c_str());
            if (equals != std::string::npos && number > 0) {
                lists[number] = one.substr(equals + 1);
            }
        }
        return lists;
    }

    void AppearanceNode::storeStopLists(std::map<int, std::string> lists, bool onlyUsed) {
        const std::vector<jitnodes::Keyframe>& keys = keyframes(stopsKeyParam);
        const long base = std::lround(baseFloat(stopsKeyParam));
        std::string text;
        for (const auto& [number, stops] : lists) {
            const bool used = base == number || std::any_of(keys.begin(), keys.end(), [number = number](const jitnodes::Keyframe& key) { return std::lround(key.value) == number; });
            if (used || !onlyUsed) {
                text += (text.empty() ? "" : "|") + std::to_string(number) + "=" + stops;
            }
        }
        setString(stopListsParam, text);
    }

    std::string AppearanceNode::stopListOf(float value) const {
        const std::map<int, std::string> lists = stopLists();
        const auto found = lists.find(int(std::lround(value)));
        return found != lists.end() ? found->second : getString(stopsParam);
    }

    float AppearanceNode::addStopList(const std::string& stops) {
        std::map<int, std::string> lists = stopLists();
        const int number = lists.empty() ? 1 : lists.rbegin()->first + 1;
        lists[number] = stops;
        storeStopLists(std::move(lists), false);
        return float(number);
    }

    Gradient::Stops AppearanceNode::listStops(float value) const {
        Gradient::Stops stops = Gradient::stopsFrom(stopListOf(value));
        return !stops.empty() ? stops : Gradient::startingStops(getFloat("r"), getFloat("g"), getFloat("b"), getFloat("alpha"));
    }

    Gradient::Stops AppearanceNode::stopsAt(double time) const {
        std::vector<jitnodes::Keyframe> keys = keyframes(stopsKeyParam);
        if (keys.empty()) {
            return listStops(baseFloat(stopsKeyParam));
        }
        if (time <= keys.front().time) {
            return listStops(keys.front().value);
        }
        if (time >= keys.back().time) {
            return listStops(keys.back().value);
        }
        const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](double at, const jitnodes::Keyframe& key) { return at < key.time; });
        const std::size_t index = std::size_t(next - keys.begin()) - 1;
        const Gradient::Stops from = listStops(keys[index].value), to = listStops(keys[index + 1].value);
        for (std::size_t i = 0; i < keys.size(); ++i) {
            keys[i].value = float(i);
        }
        return Gradient::between(from, to, double(jitnodes::evaluateKeyframes(keys, time)) - double(index),
                                 getFloat("colorSpace") >= 0.5f ? Gradient::Blend::Linear : Gradient::Blend::Srgb);
    }

    void AppearanceNode::setStops(const Gradient::Stops& stops) {
        if (isAnimated(stopsKeyParam)) {
            clearAnimation(stopsKeyParam);
        }
        setFloat(stopsKeyParam, 0.0f);
        setString(stopListsParam, "");
        setString(stopsParam, Gradient::textOf(stops));
    }

    void AppearanceNode::setGradient(const Gradient& gradient) {
        const std::pair<const char*, double> values[] = {{"paint", double(int(gradient.kind))}, {"spread", double(int(gradient.spread))},
                                                         {"axis", double(int(gradient.axis))}, {"colorSpace", double(int(gradient.blend))},
                                                         {"startX", gradient.startX}, {"startY", gradient.startY}, {"endX", gradient.endX}, {"endY", gradient.endY},
                                                         {"angle", gradient.angle}, {"aspect", gradient.aspect}, {"skew", gradient.skew},
                                                         {"focusX", gradient.focusX}, {"focusY", gradient.focusY},
                                                         {"perLetter", gradient.perLetter ? 1.0 : 0.0}};
        for (const auto& [name, value] : values) {
            setFloat(name, float(value));
        }
        if (hasFloat("alongStroke")) {
            setFloat("alongStroke", gradient.alongStroke ? 1.0f : 0.0f);
        }
        if (gradient.kind == Gradient::Kind::Function) {
            setString(functionParam, gradient.function);
            for (std::size_t i = 0; i < gradient.numbers.size(); ++i) {
                setFloat(numberParams[i], float(gradient.numbers[i]));
            }
        }
        setStops(gradient.stops);
    }

    void AppearanceNode::keyStops(double time, const Gradient::Stops& stops) {
        const float value = addStopList(Gradient::textOf(stops));
        std::vector<jitnodes::Keyframe> keys = keyframes(stopsKeyParam);
        const auto found = std::find_if(keys.begin(), keys.end(), [time](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kSameTime; });
        if (found != keys.end()) {
            found->value = value;
        } else {
            jitnodes::Keyframe key;
            key.time = time;
            key.value = value;
            keys.push_back(key);
        }
        setKeyframes(stopsKeyParam, std::move(keys));
        storeStopLists(stopLists(), true);
    }

    void AppearanceNode::editStops(const std::function<void(GradientStop&)>& edit) {
        if (getString(stopsParam).empty() && getString(stopListsParam).empty()) {
            return;
        }
        const auto edited = [&edit](const std::string& text) {
            Gradient::Stops stops = Gradient::stopsFrom(text);
            std::for_each(stops.begin(), stops.end(), edit);
            return Gradient::textOf(stops);
        };
        setString(stopsParam, edited(getString(stopsParam)));
        std::map<int, std::string> lists = stopLists();
        for (auto& [number, text] : lists) {
            text = edited(text);
        }
        storeStopLists(std::move(lists), true);
    }

    Gradient AppearanceNode::gradientAt(double time) const {
        const auto chosen = [this](const char* name, int most) { return std::clamp(int(std::lround(getFloat(name))), 0, most); };
        Gradient out;
        out.kind = Gradient::Kind(chosen("paint", 5));
        out.spread = Gradient::Spread(chosen("spread", 2));
        out.axis = Gradient::Axis(chosen("axis", 2));
        out.blend = Gradient::Blend(chosen("colorSpace", 1));
        out.startX = getFloat("startX");
        out.startY = getFloat("startY");
        out.endX = getFloat("endX");
        out.endY = getFloat("endY");
        out.angle = getFloat("angle");
        out.aspect = getFloat("aspect");
        out.skew = getFloat("skew");
        out.focusX = getFloat("focusX");
        out.focusY = getFloat("focusY");
        out.alongStroke = kind_ == Kind::Stroke && getFloat("alongStroke") >= 0.5f && out.kind != Gradient::Kind::Points && out.kind != Gradient::Kind::Function;
        out.perLetter = getFloat("perLetter") >= 0.5f;
        out.stops = stopsAt(time);
        if (out.kind == Gradient::Kind::Function) {
            out.function = getString(functionParam);
            for (std::size_t i = 0; i < out.numbers.size(); ++i) {
                out.numbers[i] = getFloat(numberParams[i]);
            }
            out.time = FunctionPaint::of(out.function)->usesTime() ? time : 0.0;
            out.inputs = {{"Cd.x", getFloat("r")}, {"Cd.y", getFloat("g")}, {"Cd.z", getFloat("b")}, {"alpha", getFloat("alpha")}};
        }
        return out;
    }

    bool AppearanceNode::dependsOnPlayhead() const {
        return !keyframes(stopsKeyParam).empty() || (hasFunction() && FunctionPaint::of(getString(functionParam))->usesTime());
    }

    jitnodes::GeometryHandle AppearanceNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) {
        const jitnodes::GeometryHandle& input = inputs.front();
        if (getFloat("visible") == 0.0f || input->primitiveCount() == 0) {
            return input;
        }
        auto stamped = std::make_shared<jitnodes::Geometry>(*input);
        stamp(*stamped, context);
        return stamped;
    }

    void AppearanceNode::stamp(jitnodes::Geometry& geometry, jitnodes::CookContext& context) const {
        const std::string prefix = kind_ == Kind::Fill ? "fill." : "stroke.";
        const bool gradient = paintsWithMore();
        const float alpha = (gradient ? 1.0f : getFloat("alpha")) * getFloat("opacity");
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
        if (gradient || geometry.hasAttrib(jitnodes::AttribClass::primitive, prefix + "paint")) {
            stampPaint(geometry, context, prefix);
        }
    }

    bool AppearanceNode::paintsWithMore() const {
        return hasGradient() && !(hasFunction() && FunctionPaint::of(getString(functionParam))->problem());
    }

    // Each shape has its own values of the attributes the program reads, and a letter a text animator's colour, which the program ends with.
    void AppearanceNode::stampInputs(jitnodes::Geometry& geometry, const Gradient& paint, jitnodes::AttribArray& paints) const {
        std::vector<std::pair<std::string, const jitnodes::AttribArray*>> read;
        const auto add = [&](const std::string& name, const char* attribute) {
            const jitnodes::AttribArray* found = geometry.findAttrib(jitnodes::AttribClass::primitive, attribute);
            if (found != nullptr && found->type() != jitnodes::AttribType::string) {
                read.emplace_back(name, found);
            }
        };
        for (const std::string& name : FunctionPaint::of(paint.function)->reads()) {
            add(name, name.c_str());
        }
        const bool tinted = kind_ == Kind::Fill && geometry.hasAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTint);
        if (tinted) {
            add("tint.x", textattribs::glyphTintR);
            add("tint.y", textattribs::glyphTintG);
            add("tint.z", textattribs::glyphTintB);
            add("tint.amount", textattribs::glyphTint);
        }
        std::int32_t* ids = paints.ints().data();
        for (std::size_t i = 0; !read.empty() && i < geometry.primitiveCount(); ++i) {
            Gradient own = paint;
            for (const auto& [name, values] : read) {
                own.inputs.emplace_back(name, values->at(i));
            }
            if (tinted) {
                own.function += "\nCd.x = lerp(Cd.x, tint.x, tint.amount); Cd.y = lerp(Cd.y, tint.y, tint.amount); Cd.z = lerp(Cd.z, tint.z, tint.amount);";
            }
            ids[i] = paints.intern(own.text());
        }
    }

    void AppearanceNode::stampPaint(jitnodes::Geometry& geometry, jitnodes::CookContext& context, const std::string& prefix) const {
        const bool gradient = paintsWithMore();
        const Gradient paint = gradient ? gradientAt(context.time) : Gradient();
        jitnodes::AttribArray& paints = geometry.attrib(jitnodes::AttribClass::primitive, prefix + "paint", jitnodes::AttribType::string);
        const std::int32_t id = gradient ? paints.intern(paint.text()) : 0;
        std::int32_t* ids = paints.ints().data();
        std::fill(ids, ids + geometry.primitiveCount(), id);
        if (gradient && paint.kind == Gradient::Kind::Function) {
            stampInputs(geometry, paint, paints);
        } else if (const jitnodes::AttribArray* tint = geometry.findAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTint); gradient && kind_ == Kind::Fill && tint != nullptr) {
            // A text animator's colour: each letter has the gradient with its stops on the way to it.
            const jitnodes::AttribArray* const channels[] = {geometry.findAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTintR),
                                                             geometry.findAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTintG),
                                                             geometry.findAttrib(jitnodes::AttribClass::primitive, textattribs::glyphTintB)};
            for (std::size_t i = 0; i < geometry.primitiveCount(); ++i) {
                const float amount = tint->at(i);
                if (amount == 0.0f) {
                    continue;
                }
                Gradient own = paint;
                for (GradientStop& stop : own.stops) {
                    float* const values[] = {&stop.r, &stop.g, &stop.b};
                    for (int c = 0; c < 3; ++c) {
                        const float to = channels[c] != nullptr ? channels[c]->at(i) : 0.0f;
                        *values[c] = std::clamp(*values[c] + (to - *values[c]) * amount, 0.0f, 1.0f);
                    }
                }
                ids[i] = paints.intern(own.text());
            }
        }
        if (!gradient || paint.alongStroke || !geometry.hasPointAttrib("x")) {
            return;
        }
        const jitnodes::Matrix2D back = paint.axis == Gradient::Axis::User ? jitnodes::Matrix2D() : transformBefore(context).inverse();
        float* u = geometry.attrib(jitnodes::AttribClass::point, prefix + "u").floats().data();
        float* v = geometry.attrib(jitnodes::AttribClass::point, prefix + "v").floats().data();
        const jitnodes::Geometry& read = geometry;
        const float* x = read.x();
        const float* y = read.y();
        for (std::size_t i = 0; i < geometry.pointCount(); ++i) {
            const auto [atX, atY] = back.apply(double(x[i]), double(y[i]));
            u[i] = float(atX);
            v[i] = float(atY);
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
