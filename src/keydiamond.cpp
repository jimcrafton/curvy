#include "curvy/keydiamond.h"

#include "curvy/theme.h"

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

    void KeyDiamond::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const double cx = double(bounds.left()) + double(bounds.width()) * 0.5;
        const double cy = double(bounds.top()) + double(bounds.height()) * 0.5;
        const Theme& theme = Theme::current();
        const BLRgba32 colour(Theme::argb(state_ == State::NotKeyed ? theme.textMuted : theme.accent));
        const BLPath outline = diamondPath(cx, cy, 4.5);
        ctx.save();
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
        return shown.keyframes(name).empty() ? ParamDrive::Plain : ParamDrive::Keyed;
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
        if (!shown.keyframes(name).empty()) {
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
            document.setGraphParam(node, name, held);
            return {};
        }
        double number = 0.0;
        if (!asExpression && parse(typed, number)) {
            document.setGraphParam(node, name, float(number));
            return {};
        }
        const std::string error = document.setGraphExpression(node, name, typed);
        return error.empty() ? error : "'" + typed + "' is not a number or an expression: " + error;
    }

    std::optional<KeyDiamond::State> keyStateOf(const GraphDocument& document, const NodeRef& node, const std::string& name) {
        if (!document.hasNode(node)) {
            return std::nullopt;
        }
        const jitnodes::Node& shown = document.node(node);
        if (!shown.hasFloat(name) || !shown.expression(name).empty()) {
            return std::nullopt;
        }
        if (shown.keyframes(name).empty()) {
            return KeyDiamond::State::NotKeyed;
        }
        return document.hasKeyAtTime(node, name) ? KeyDiamond::State::OnKey : KeyDiamond::State::Between;
    }

    void showKeyState(KeyDiamond& diamond, const GraphDocument& document, const NodeRef& node, const std::string& name) {
        const std::optional<KeyDiamond::State> state = keyStateOf(document, node, name);
        diamond.setVisible(state.has_value());
        if (state) {
            diamond.setState(*state);
        }
    }

}
