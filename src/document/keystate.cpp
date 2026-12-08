#include "curvy/document/keystate.h"

namespace curvy {

    std::optional<KeyState> keyStateOf(const GraphDocument& document, const NodeRef& node, const std::string& name) {
        if (!document.hasNode(node)) {
            return std::nullopt;
        }
        const jitnodes::Node& shown = document.node(node);
        if (!shown.hasFloat(name) || !shown.expression(name).empty()) {
            return std::nullopt;
        }
        if (shown.keyframes(name).empty()) {
            return KeyState::NotKeyed;
        }
        return document.hasKeyAtTime(node, name) ? KeyState::OnKey : KeyState::Between;
    }

}
