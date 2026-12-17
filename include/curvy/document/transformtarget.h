#pragma once

#include "curvy/document/graphdocument.h"
#include "curvy/document/noderef.h"

#include <optional>
#include <string>

namespace curvy {

    // DG-38: what a move, scale or rotate of a picked node changes (docs/object-transform-plan.md). Object: the first subnet up from the
    // node that has an object transform (an asset instance when the node is inside one's definition). Local: the last `transform` node on
    // the path from the node's geometry to its network's display node, or, when there is none, where one goes.
    enum class TransformMode { Object, Local };

    // @reflect ignore=true
    struct TransformTarget {
        enum class Kind {
            Object,     // `transform` is a subnet: its own parameters are the transform
            Local,      // `transform` is a transform node
            MakeLocal,  // no transform node yet: one goes on the wire from `after` to `before` (`before` invalid: after the display node)
            Refused     // `message` says why
        };
        Kind kind = Kind::Refused;
        NodeRef transform;
        NodeRef after;
        NodeRef before;
        // Why it was refused, or what was changed instead of what the mode asks for (a group in Local mode); empty otherwise.
        std::string message;
    };

    TransformTarget resolveTransformTarget(const GraphDocument& document, const NodeRef& picked, TransformMode mode);

    // The node whose own object transform a change of `picked` in `mode` writes to (a layer, group, shape object, asset instance or any
    // subnet with an object transform); kNoNode when it goes to a local transform node or is refused.
    NodeRef transformObjectOf(const GraphDocument& document, const NodeRef& picked, TransformMode mode);

    const char* transformModeName(TransformMode mode);   // "object", "local"
    std::optional<TransformMode> transformModeFromName(const std::string& name);

}
