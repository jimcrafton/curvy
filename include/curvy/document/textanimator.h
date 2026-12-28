#pragma once

#include <jitnodes/graph/node.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const textAnimatorNodeType = "curvyTextAnimator";

    // What a text is counted by. Letters are the characters that are no white space.
    enum class TextUnit { Characters, Letters, Words, Lines };

    // Which unit each glyph of a text belongs to, counted from 0 in reading order; the glyphs of a ligature are one character.
    // @reflect ignore=true
    struct TextUnits {
        static constexpr std::size_t kNone = std::size_t(-1);   // a space, when only letters count
        std::vector<std::size_t> of;
        std::size_t count = 0;
    };

    // `index` gives a glyph's character, word or line, `space` whether it draws nothing (asked for Letters only).
    TextUnits textUnits(std::size_t glyphs, TextUnit by, const std::function<std::size_t(std::size_t)>& index,
                        const std::function<bool(std::size_t)>& space);

    // How the amount of a range runs from its start to its end.
    enum class RangeShape { Square, RampUp, RampDown, Triangle, Round, Smooth };

    // How much of a range [start, end] a unit that takes up [from, to] gets, 0 to 1. A square takes the share of the unit that is in it; the
    // others go by the unit's middle. A ramp keeps its 0 and 1 on either side of the range; the others are 0 outside. The ends may be swapped.
    double rangeAmount(RangeShape shape, double start, double end, double from, double to);
    // Bends the amounts between 0 and 1, which stay: above 0 (to 100) it is slow near 1 (high) or near 0 (low), below 0 it is fast there.
    double easedAmount(double amount, double high, double low);

    // Changes the glyphs of a Text node that are in a range, each by how much of the range it gets (docs/text-plan.md, TX-17). Goes between
    // the Text and the Glyphs node; several work one after another.
    // @reflect ignore=true
    class TextAnimatorNode : public jitnodes::Node {
    public:
        TextAnimatorNode();

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;
        // Scrambled letters change by themselves.
        bool dependsOnPlayhead() const override;

    private:
        std::vector<double> amounts(const TextUnits& units) const;
    };

    // A ready-made animation of a text (SketchDocument::animateTexts).
    // @reflect ignore=true
    struct TextAnimationPreset {
        std::string id;      // "fade", "wave", "typewriter", "bounce", "scramble"
        std::string label;
    };
    const std::vector<TextAnimationPreset>& textAnimationPresets();

    // The frame a node's cook is at, by the rate of the document.
    double cookFrame(const jitnodes::CookContext& context);

    void registerTextAnimatorNode();

}
