#include "curvy/document/keystate.h"

namespace curvy {

    std::optional<KeyState> keyStateOf(const GraphDocument& document, const NodeRef& node, const std::string& name) {
        if (!document.hasNode(node)) {
            return std::nullopt;
        }
        const jitnodes::Node& shown = document.node(node);
        const std::uint32_t layer = document.activeAnimLayer();
        if (!shown.hasFloat(name) || !expressionOnLayer(shown, name, layer).empty()) {
            return std::nullopt;
        }
        if (keysOnLayer(shown, name, layer).empty()) {
            return KeyState::NotKeyed;
        }
        return document.hasKeyAtTime(node, name) ? KeyState::OnKey : KeyState::Between;
    }

}
