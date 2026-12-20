#include "curvy/ui/widgets/keydiamond.h"

#include "curvy/ui/workspace/theme.h"

#include <newui/cursor.h>
#include <newui/mouse_constants.h>

namespace curvy {

    using namespace newui;

    namespace {
        BLPath diamondPath(double cx, double cy, double half) {
            BLPath path;
            path.move_to(cx, cy - half);
            path.line_to(cx + half, cy);
            path.line_to(cx, cy + half);
            path.line_to(cx - half, cy);
            path.close();
            return path;
        }

        // A small padlock centred on (cx, cy): a shackle over a body.
        void paintLock(BLContext& ctx, double cx, double cy, BLRgba32 colour) {
            ctx.set_stroke_style(colour);
            ctx.set_stroke_width(1.3);
            BLPath shackle;
            shackle.move_to(cx - 2.5, cy);
            shackle.line_to(cx - 2.5, cy - 2.5);
            shackle.arc_to(cx, cy - 2.5, 2.5, 2.5, 3.14159265358979, 3.14159265358979);
            shackle.line_to(cx + 2.5, cy);
            ctx.stroke_path(shackle);
            ctx.set_fill_style(colour);
            ctx.fill_rect(BLRect(cx - 4.0, cy - 0.5, 8.0, 5.5));
        }
    }

    bool showEditTarget(KeyDiamond& diamond, Label* goes, const GraphDocument& document, const NodeRef& node, const std::string& name) {
        const std::uint32_t active = document.activeAnimLayer();
        if (active == 0 || !document.hasNode(node) || !document.node(node).hasFloat(name)) {
            diamond.setTarget(std::nullopt);
            if (goes != nullptr) {
                goes->setVisible(false);
            }
            return false;
        }
        KeyDiamond::Target target;
        target.onLayer = document.editLayerOf(node, name) == active;
        target.colour = document.animLayerColour(active);
        const jitnodes::AnimLayer* layer = document.findAnimLayer(active);
        target.locked = layer != nullptr && layer->locked;
        diamond.setTarget(target);
        if (goes != nullptr) {
            const Theme& theme = Theme::current();
            std::string text = "\xE2\x86\x92 ";   // U+2192
            if (target.onLayer) {
                text += document.animLayerName(active) + (target.locked ? " (locked)" : "");
                goes->setTextColor(BLRgba32(Theme::argb(target.locked ? theme.danger : target.colour)));
            } else {
                text += document.node(node).isAnimated(name) && !document.node(node).keyframes(name).empty() ? "Base (keyed)" : "Base";
                goes->setTextColor(BLRgba32(Theme::argb(theme.textMuted)));
            }
            goes->setText(text);
            goes->setVisible(true);
        }
        return true;
    }

    KeyDiamond::KeyDiamond() {
        setCursor(Cursor(CursorKind::Hand));
        connect(onMouseDown, [this](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0) {
                return SyncReturn(SyncReturn::Ignored);
            }
            onClicked(*this);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void KeyDiamond::setState(State state) {
        if (state == state_) {
            return;
        }
        state_ = state;
        style().markDirty();
    }

    void KeyDiamond::setTarget(const std::optional<Target>& target) {
        if (target == target_) {
            return;
        }
        target_ = target;
        style().markDirty();
    }

    void KeyDiamond::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const double cx = double(bounds.left()) + double(bounds.width()) * 0.5;
        const double cy = double(bounds.top()) + double(bounds.height()) * 0.5;
        const Theme& theme = Theme::current();
        BLRgba32 colour(Theme::argb(state_ == State::NotKeyed ? theme.textMuted : theme.accent));
        const BLPath outline = diamondPath(cx, cy, 4.5);
        ctx.save();
        if (target_ && target_->onLayer && target_->locked) {
            paintLock(ctx, cx, cy, BLRgba32(Theme::argb(theme.danger)));
            ctx.restore();
            return;
        }
        if (target_ && !target_->onLayer) {
            ctx.set_stroke_style(BLRgba32(Theme::argb(state_ == State::NotKeyed ? theme.textMuted : theme.textPrimary, 170)));
            ctx.set_stroke_width(1.2);
            ctx.stroke_path(outline);
            ctx.restore();
            return;
        }
        if (target_) {
            colour = BLRgba32(Theme::argb(target_->colour));
        }
        if (state_ == State::OnKey) {
            ctx.set_fill_style(colour);
            ctx.fill_path(outline);
        } else {
            ctx.set_stroke_style(colour);
            ctx.set_stroke_width(1.2);
            ctx.stroke_path(outline);
            if (state_ == State::Between) {
                ctx.set_fill_style(colour);
                ctx.fill_path(diamondPath(cx, cy, 1.8));
            }
        }
        ctx.restore();
    }

    ParamDrive driveOf(const GraphDocument& document, const NodeRef& node, const std::string& name) {
        if (!document.hasNode(node) || !document.node(node).hasFloat(name)) {
            return ParamDrive::Plain;
        }
        const jitnodes::Node& shown = document.node(node);
        if (!shown.expression(name).empty()) {
            return ParamDrive::Expression;
        }
        return shown.isAnimated(name) ? ParamDrive::Keyed : ParamDrive::Plain;   // keys on the base or on any animation layer
    }

    void colourParamField(TextField& field, ParamDrive drive) {
        const Theme& theme = Theme::current();
        switch (drive) {
            case ParamDrive::Plain:
                field.setTextRole("ControlText");
                break;
            case ParamDrive::Keyed:
                field.setTextColor(Color(theme.accent, false));
                break;
            case ParamDrive::Expression:
                field.setTextColor(Color(theme.expression, false));
                break;
        }
    }

    std::string paramFieldText(GraphDocument& document, const NodeRef& node, const std::string& name, const std::function<std::string(double)>& format) {
        const jitnodes::Node& shown = document.node(node);
        if (!shown.expression(name).empty()) {
            return shown.expression(name);
        }
        double value = double(shown.getFloat(name));
        if (shown.isAnimated(name)) {
            value = double(document.networkOf(node.scope).paramValue(node.id, name));
        }
        return format(value);
    }

    std::string applyParamText(GraphDocument& document, const NodeRef& node, const std::string& name, const std::string& text,
                               const std::function<bool(const std::string&, double&)>& parse) {
        const auto trim = [](const std::string& value) {
            const std::size_t first = value.find_first_not_of(" \t");
            if (first == std::string::npos) {
                return std::string();
            }
            return value.substr(first, value.find_last_not_of(" \t") - first + 1);
        };
        std::string typed = trim(text);
        bool asExpression = false;
        if (!typed.empty() && typed[0] == '=') {
            asExpression = true;
            typed = trim(typed.substr(1));
        }
        if (typed.empty()) {
            if (document.node(node).expression(name).empty()) {
                return "type a number or an expression";
            }
            float held = 0.0f;
            try {
                held = document.networkOf(node.scope).paramValue(node.id, name);
            } catch (const std::exception&) {   // an expression that does not evaluate keeps the stored value
                held = document.node(node).getFloat(name);
            }
            try {
                document.setGraphParam(node, name, held);
            } catch (const LayerRefusal& refused) {
                return refused.what();
            }
            return {};
        }
        double number = 0.0;
        if (!asExpression && parse(typed, number)) {
            try {
                document.setGraphParam(node, name, float(number));
            } catch (const LayerRefusal& refused) {
                return refused.what();
            }
            return {};
        }
        const std::string error = document.setGraphExpression(node, name, typed);
        return error.empty() ? error : "'" + typed + "' is not a number or an expression: " + error;
    }

    void showKeyState(KeyDiamond& diamond, const GraphDocument& document, const NodeRef& node, const std::string& name) {
        const std::optional<KeyDiamond::State> state = keyStateOf(document, node, name);
        diamond.setVisible(state.has_value());
        if (state) {
            diamond.setState(*state);
        }
    }

}
