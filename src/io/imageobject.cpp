#include "curvy/io/imageobject.h"

#include "curvy/document/imagenode.h"

#include <utility>

namespace curvy {

    jitnodes::NodeId addImageNode(jitnodes::Network& chain, const std::string& name, const NewImage& image) {
        const jitnodes::NodeId id = chain.addNode(imageNodeType, name);
        auto& node = static_cast<ImageNode&>(chain.node(id));
        if (image.picture != nullptr) {
            node.setPicture(image.picture);
        } else {
            node.setString("file", image.file);
        }
        const std::pair<const char*, double> values[] = {{"x", image.box.x}, {"y", image.box.y}, {"width", image.box.w}, {"height", image.box.h},
                                                         {"opacity", image.opacity}, {"smoothing", image.smooth ? 1.0 : 0.0},
                                                         {"cropLeft", image.part.x0}, {"cropTop", image.part.y0},
                                                         {"cropRight", 1.0 - image.part.x1}, {"cropBottom", 1.0 - image.part.y1}};
        for (const auto& [param, value] : values) {
            node.setFloat(param, float(value));
        }
        chain.setDisplayNode(id);
        return id;
    }

}
