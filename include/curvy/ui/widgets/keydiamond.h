#pragma once

#include "curvy/document/graphdocument.h"
#include "curvy/document/keystate.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <functional>
#include <optional>
#include <string>

namespace curvy {

    // The key mark at the left of a parameter row (mockups docs/mockups/animation.html and rig.html): a hollow muted diamond when the
    // number is not keyed, an accent diamond with a dot in it when it is keyed but has no key at the current time, a filled accent
    // diamond on a key. A click is the owner's business (key or unkey at the playhead); a row whose number cannot be keyed hides it.
    // @reflect ignore=true
    class KeyDiamond : public newui::SubView {
    public:
        using State = KeyState;
        static constexpr float kWidth = 14.0f;

        KeyDiamond();

        State state() const { return state_; }
        void setState(State state);

        // AN-19: where an edit of the number goes while an animation layer other than the Base is active. On that layer: the diamond in
        // the layer's colour (a small lock instead when the layer is locked); to the Base: a hollow grey diamond.
        struct Target {
            std::uint32_t colour = 0;   // 0xRRGGBB, the layer's
            bool onLayer = false;
            bool locked = false;
            bool operator==(const Target& other) const { return colour == other.colour && onLayer == other.onLayer && locked == other.locked; }
        };
        const std::optional<Target>& target() const { return target_; }
        void setTarget(const std::optional<Target>& target);

        // A left click on it.
        newui::Delegate<KeyDiamond> onClicked;

        void paint(BLContext& ctx) override;

    private:
        State state_ = State::NotKeyed;
        std::optional<Target> target_;
    };

    // What drives a float parameter, which decides the colour of its field (Theme: accent for keys, `expression` for an expression).
    // @reflect ignore=true
    enum class ParamDrive { Plain, Keyed, Expression };
    ParamDrive driveOf(const GraphDocument& document, const NodeRef& node, const std::string& name);
    void colourParamField(newui::TextField& field, ParamDrive drive);
    // What the field of a float parameter shows: the expression's text, or the number (at the current time when keyed) through `format`.
    std::string paramFieldText(GraphDocument& document, const NodeRef& node, const std::string& name, const std::function<std::string(double)>& format);
    // What text typed into the field of a float parameter does, as one undo step: a number (parsed by `parse`) is its value (a key when
    // keyed or with auto-key) and replaces an expression; empty text, or "=" alone, keeps the value an expression gives and drops the
    // expression; any other text (a leading "=" is dropped) becomes its expression. Returns why the text was refused, empty when it was not.
    std::string applyParamText(GraphDocument& document, const NodeRef& node, const std::string& name, const std::string& text,
                               const std::function<bool(const std::string&, double&)>& parse);

    // Shows keyStateOf() on the diamond, or hides it.
    void showKeyState(KeyDiamond& diamond, const GraphDocument& document, const NodeRef& node, const std::string& name);
    // AN-19: the diamond's Target and the caption beside the field ("→ Walk", "→ Base", "→ Walk (locked)") while a layer other than the
    // Base is active (GraphDocument::editLayerOf); neither shows otherwise. True when they show.
    bool showEditTarget(KeyDiamond& diamond, newui::Label* goes, const GraphDocument& document, const NodeRef& node, const std::string& name);
    // How wide the caption is given.
    constexpr float kEditTargetWidth = 64.0f;

}
