#pragma once

#include "curvy/document/graphdocument.h"

#include <optional>
#include <string>

namespace curvy {

    // How a float parameter stands at the document's current time: not keyed, keyed with no key at this time, or on a key.
    // @reflect ignore=true
    enum class KeyState { NotKeyed, Between, OnKey };

    // The key state of a parameter at the document's current time on the active animation layer; nothing for one that cannot be keyed
    // (not a float parameter of the node, or driven by an expression on that layer).
    std::optional<KeyState> keyStateOf(const GraphDocument& document, const NodeRef& node, const std::string& name);

}
