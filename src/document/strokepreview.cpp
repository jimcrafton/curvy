#include "curvy/document/strokepreview.h"

#include <jitnodes/graph/assetDefinition.h>

#include <exception>
#include <utility>

namespace curvy {

    void StrokePreview::setStroke(StrokeData stroke) {
        stroke_ = std::move(stroke);
        before_ = stroke_.size() >= 2 ? InputAttributePipeline::standard().build(stroke_) : jitnodes::GeometryHandle();
        after_ = before_;
        error_.clear();
    }

    void StrokePreview::cook(const std::function<jitnodes::NodeId(jitnodes::Network&)>& makeAsset) {
        after_.reset();
        error_.clear();
        if (!before_) {
            error_ = "The test stroke has fewer than two samples";
            return;
        }
        try {
            jitnodes::Network net(1);
            const jitnodes::NodeId source = net.addNode("geometry", "stroke");
            net.node(source).setGeometryParam("geometry", before_);
            const jitnodes::NodeId asset = makeAsset(net);
            net.connect(source, asset);
            after_ = net.cook(asset);
        } catch (const std::exception& problem) {
            error_ = problem.what();
        }
    }

    void StrokePreview::compute(const jitnodes::Network& network, jitnodes::NodeId subnet) {
        cook([&](jitnodes::Network& net) {
            const jitnodes::AssetDefinition definition = jitnodes::AssetDefinition::fromNode(network, subnet, "previewScratch");
            const jitnodes::NodeId id = net.addNode("subnet", "asset");
            definition.applyTo(net, id);
            return id;
        });
    }

    void StrokePreview::computeAsset(const std::string& type) {
        if (type.empty()) {
            after_ = before_;
            error_.clear();
            return;
        }
        cook([&](jitnodes::Network& net) { return net.addNode(type, "asset"); });
    }

    std::vector<std::string> StrokePreview::attributeNames(const jitnodes::GeometryHandle& geometry) {
        std::vector<std::string> names;
        if (!geometry) {
            return names;
        }
        for (const auto& entry : geometry->attribs(jitnodes::AttribClass::point)) {
            if (entry.second.type() == jitnodes::AttribType::float32) {
                names.push_back(entry.first);
            }
        }
        return names;
    }

    std::vector<float> StrokePreview::column(const jitnodes::GeometryHandle& geometry, const std::string& name) {
        std::vector<float> values;
        if (!geometry) {
            return values;
        }
        for (const auto& entry : geometry->attribs(jitnodes::AttribClass::point)) {
            if (entry.first == name && entry.second.type() == jitnodes::AttribType::float32) {
                for (std::size_t i = 0; i < geometry->pointCount(); ++i) {
                    values.push_back(entry.second.floats()[i]);
                }
            }
        }
        return values;
    }

}
