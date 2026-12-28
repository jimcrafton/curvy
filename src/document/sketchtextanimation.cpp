#include "curvy/document/sketchdocument.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/textanimator.h"
#include "curvy/document/textnode.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <utility>

namespace curvy {

    using jitnodes::NodeId;

    const std::vector<TextAnimationPreset>& textAnimationPresets() {
        static const std::vector<TextAnimationPreset> presets = {
            {"fade", "Fade in by letter"}, {"wave", "Wave"}, {"typewriter", "Typewriter"}, {"bounce", "Bounce in"}, {"scramble", "Scramble"}};
        return presets;
    }

    namespace {

        // One text animator of a preset: what it is set to, and the parameter that runs from one value to another.
        struct AnimatorPlan {
            std::map<std::string, float> values;
            std::string keyed;
            float from = 0.0f;
            float to = 0.0f;
        };

        std::vector<AnimatorPlan> plansOf(const std::string& preset, float size) {
            const auto shape = [](RangeShape each) { return float(int(each)); };
            if (preset.empty()) {
                return {AnimatorPlan()};
            }
            if (preset == "fade") {
                return {{{{"opacity", 0.0f}}, "start", 0.0f, 100.0f}};
            }
            if (preset == "wave") {
                return {{{{"end", 40.0f}, {"shape", shape(RangeShape::Smooth)}, {"y", -0.35f * size}}, "offset", -40.0f, 100.0f}};
            }
            if (preset == "scramble") {
                return {{{{"scramble", 1.0f}}, "start", 0.0f, 100.0f}};
            }
            if (preset == "bounce") {
                // A fall, then two bounces, each lower, that pass over the letters together.
                constexpr float kFrom = -30.0f, kTo = 132.0f;
                return {{{{"end", 30.0f}, {"shape", shape(RangeShape::RampUp)}, {"easeHigh", 50.0f}, {"y", -size}, {"opacity", 0.0f}}, "offset", kFrom, kTo},
                        {{{"start", -20.0f}, {"end", 0.0f}, {"shape", shape(RangeShape::Round)}, {"y", -0.25f * size}}, "offset", kFrom, kTo},
                        {{{"start", -32.0f}, {"end", -20.0f}, {"shape", shape(RangeShape::Round)}, {"y", -0.08f * size}}, "offset", kFrom, kTo}};
            }
            throw std::runtime_error("there is no text animation called '" + preset + "'");
        }

        // How long a preset takes for a text of so many characters, in seconds.
        double usualDuration(const std::string& preset, std::size_t characters) {
            const double count = double(characters);
            return preset == "typewriter" ? std::max(0.5, 0.08 * count) : preset == "wave" ? 2.0 : std::clamp(0.08 * count, 1.0, 4.0);
        }

    }

    std::vector<NodeRef> SketchDocument::textAnimatorsOf(const NodeRef& object) const {
        std::vector<NodeRef> found;
        const NodeRef text = textNodeOf(object);
        if (text.valid()) {
            for (const NodeRef& link : shapeChainOf(*this, text)) {
                if (node(link).typeName() == textAnimatorNodeType) {
                    found.push_back(link);
                }
            }
        }
        return found;
    }

    std::vector<NodeRef> SketchDocument::animateTexts(const std::vector<NodeRef>& objects, const std::string& preset, std::optional<double> start,
                                                      std::optional<double> duration) {
        requireUnlocked();
        const bool typewriter = preset == "typewriter";
        if (!typewriter) {
            (void)plansOf(preset, 1.0f);   // refuses a name it does not know
        }
        if ((start && !std::isfinite(*start)) || (duration && (!std::isfinite(*duration) || *duration <= 0.0))) {
            throw std::runtime_error("an animation starts at a finite time and takes longer than 0");
        }
        for (const NodeRef& object : objects) {
            const NodeRef text = textNodeOf(object);
            if (!text.valid() || node(outlineNodeOf(text)).typeName() != glyphsNodeType) {
                throw std::runtime_error("only a text with its Glyphs node can be animated so");
            }
        }
        if (objects.empty()) {
            return {};
        }
        const double rate = frameRate();
        const auto onFrame = [rate](double time) { return std::round(time * rate) / rate; };
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::vector<NodeRef> made;
        for (const NodeRef& object : objects) {
            const NodeRef text = textNodeOf(object);
            const std::size_t characters = revealCount(node(text), kRevealCharacters);
            const double from = onFrame(start.value_or(network().time()));
            double length = duration.value_or(usualDuration(preset, characters));
            if (const double room = double(playRange().last) / rate - from; !duration && room >= 0.5) {
                length = std::min(length, room);
            }
            const double to = std::max(from + 1.0 / rate, onFrame(from + length));
            const auto key = [&](jitnodes::Node& target, const std::string& name, float first, float last) {
                target.setKeyframes(name, {{from, first, jitnodes::KeyInterp::linear}, {to, last, jitnodes::KeyInterp::linear}});
            };
            if (typewriter) {
                jitnodes::Node& inner = node(text);
                inner.setFloat("revealBy", kRevealCharacters);
                inner.setFloat("cursor", 1.0f);
                key(inner, "reveal", 0.0f, float(characters));
                made.push_back(text);
                continue;
            }
            jitnodes::Network& chain = networkOf(text.scope);
            const NodeId glyphs = outlineNodeOf(text).id;
            for (const AnimatorPlan& plan : plansOf(preset, node(text).getFloat("size"))) {
                const NodeId id = chain.addNode(textAnimatorNodeType, chain.uniqueName(preset.empty() ? "animator" : preset));
                chain.connect(chain.inputOf(glyphs, 0), id, 0);
                chain.connect(id, glyphs, 0);
                jitnodes::Node& animator = chain.node(id);
                for (const auto& [name, value] : plan.values) {
                    animator.setFloat(name, value);
                }
                if (!plan.keyed.empty()) {
                    key(animator, plan.keyed, plan.from, plan.to);
                }
                made.push_back(NodeRef(text.scope, id));
            }
        }
        commitGraphEdit(before, preset.empty() ? "Add Text Animator" : "Animate Text");
        return made;
    }

}
