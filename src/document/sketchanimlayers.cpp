#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/animation.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <vector>

namespace curvy {

    namespace {

        // Beyond this many frames the check (and a key on every frame) would take too long.
        constexpr int kMostCheckedFrames = 20000;

        bool sameValue(double a, double b) {
            return std::fabs(a - b) <= 1e-4 * (std::max)(1.0, (std::max)(std::fabs(a), std::fabs(b)));
        }

        const jitnodes::Keyframe* keyAtTime(const std::vector<jitnodes::Keyframe>& keys, double t) {
            for (const jitnodes::Keyframe& key : keys) {
                if (std::fabs(key.time - t) < 1e-9) {
                    return &key;
                }
            }
            return nullptr;
        }

        void sortUnique(std::vector<double>& times) {
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return std::fabs(a - b) < 1e-9; }), times.end());
        }

        // One parameter's new animation on the layer below.
        struct Folded {
            jitnodes::Network* net = nullptr;
            jitnodes::NodeId id = jitnodes::invalidNodeId;
            std::string name;
            std::vector<jitnodes::Keyframe> keys;
            bool everyFrame = false;
        };

    }

    SketchDocument::MergeResult SketchDocument::mergeAnimLayer(std::uint32_t id) {
        const std::string name = animLayerName(id);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        MergeResult result;
        try {
            result = foldAnimLayer(id);
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, "Merge Layer " + name);
        return result;
    }

    SketchDocument::MergeResult SketchDocument::bakeAnimLayer(std::uint32_t id) {
        const std::string name = animLayerName(id);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        MergeResult total;
        try {
            std::uint32_t layer = id;
            do {
                const MergeResult step = foldAnimLayer(layer);
                total.params += step.params;
                total.everyFrame += step.everyFrame;
                layer = step.into;
            } while (layer != 0);
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, "Bake Layer " + name + " into Base");
        return total;
    }

    SketchDocument::MergeResult SketchDocument::foldAnimLayer(std::uint32_t id) {
        jitnodes::Network& root = network();
        const jitnodes::AnimLayer* found = root.findAnimLayer(id);
        if (found == nullptr) {
            throw std::runtime_error("no animation layer with id " + std::to_string(id));
        }
        const jitnodes::AnimLayer upper = *found;
        const std::vector<jitnodes::AnimLayer>& table = root.animLayers();
        const auto at = std::find_if(table.begin(), table.end(), [id](const jitnodes::AnimLayer& layer) { return layer.id == id; });
        const std::uint32_t into = at == table.begin() ? 0 : (at - 1)->id;
        const std::uint32_t above = at + 1 == table.end() ? 0 : (at + 1)->id;
        const jitnodes::AnimLayer* lower = into != 0 ? root.findAnimLayer(into) : nullptr;
        const std::string lowerName = lower != nullptr ? "layer '" + lower->name + "'" : std::string("the base");
        const auto refuse = [&](const std::string& why) {
            throw std::runtime_error("Layer '" + upper.name + "' cannot be merged into " + lowerName + ": " + why);
        };
        if (upper.locked || (lower != nullptr && lower->locked)) {
            refuse(std::string(upper.locked ? "it" : "that layer") + " is locked");
        }
        if (!root.animLayerApplies(id)) {
            refuse(upper.muted ? "it is muted" : "another layer is soloed");
        }
        if (lower != nullptr && !root.animLayerApplies(into)) {
            refuse(lower->muted ? "that layer is muted" : "another layer is soloed");
        }

        // Every node that has animation on the layer, in every network.
        std::vector<std::pair<jitnodes::Network*, jitnodes::NodeId>> users;
        const std::function<void(jitnodes::Network&)> collect = [&](jitnodes::Network& net) {
            for (const jitnodes::NodeId nodeId : net.nodeIds()) {
                jitnodes::Node& n = net.node(nodeId);
                if (n.usesAnimLayer(id)) {
                    users.emplace_back(&net, nodeId);
                }
                if (jitnodes::Network* child = n.childNetwork()) {
                    collect(*child);
                }
            }
        };
        collect(root);

        const double fps = frameRate() > 0.0 ? frameRate() : 24.0;
        std::vector<Folded> folded;
        for (const auto& [net, nodeId] : users) {
            const jitnodes::Node& n = net->node(nodeId);
            for (const std::string& name : n.floatNames()) {
                const std::vector<std::uint32_t> layers = n.animLayersOf(name);
                if (std::find(layers.begin(), layers.end(), id) == layers.end()) {
                    continue;
                }
                const jitnodes::ParamCombine combine = net->paramCombine(nodeId, name);
                const std::vector<jitnodes::Keyframe>& upperKeys = n.layerKeyframes(name, id);
                const bool upperExpression = !n.layerExpression(name, id).empty();
                const std::vector<jitnodes::Keyframe>& lowerKeys = keysOnLayer(n, name, into);
                const bool lowerExpression = !expressionOnLayer(n, name, into).empty();

                // The times to check: every frame of the frame range and of the keys (both layers' and both weights'), every key and the
                // middle between keys, and the current time.
                std::vector<double> keyTimes;
                for (const std::vector<jitnodes::Keyframe>* keys : {&upperKeys, &lowerKeys, &upper.weightKeys}) {
                    for (const jitnodes::Keyframe& key : *keys) {
                        keyTimes.push_back(key.time);
                    }
                }
                if (lower != nullptr) {
                    for (const jitnodes::Keyframe& key : lower->weightKeys) {
                        keyTimes.push_back(key.time);
                    }
                }
                sortUnique(keyTimes);
                int firstFrame = frameRange().first, lastFrame = frameRange().last;
                if (!keyTimes.empty()) {
                    firstFrame = (std::min)(firstFrame, int(std::floor(keyTimes.front() * fps)));
                    lastFrame = (std::max)(lastFrame, int(std::ceil(keyTimes.back() * fps)));
                }
                if (lastFrame - firstFrame > kMostCheckedFrames) {
                    refuse("the animation of " + n.name() + " " + name + " spans too many frames to check every one");
                }
                std::vector<double> frames;
                for (int frame = firstFrame; frame <= lastFrame; ++frame) {
                    frames.push_back(double(frame) / fps);
                }
                std::vector<double> times = frames;
                times.insert(times.end(), keyTimes.begin(), keyTimes.end());
                for (std::size_t k = 1; k < keyTimes.size(); ++k) {
                    times.push_back((keyTimes[k - 1] + keyTimes[k]) * 0.5);
                }
                times.push_back(root.time());
                sortUnique(times);

                // What the parameter is right above the merged layer, and what the layer below must be to give it.
                const auto wantedAt = [&](double t) {
                    return above != 0 ? net->paramValueBelowLayer(nodeId, name, above, t) : net->paramValueAt(nodeId, name, t);
                };
                const auto lowerValueFor = [&](double t, float wanted) {
                    if (lower == nullptr) {
                        return wanted;
                    }
                    float value = 0.0f;
                    std::string why;
                    const float below = net->paramValueBelowLayer(nodeId, name, into, t);
                    if (!jitnodes::invertAnimLayer(lower->mode, combine, below, wanted, jitnodes::animLayerWeightAt(*lower, t), value, why)) {
                        refuse(n.name() + " " + name + " at frame " + std::to_string(int(std::lround(t * fps))) + ": " + why);
                    }
                    return value;
                };
                const auto resultWith = [&](const std::vector<jitnodes::Keyframe>& keys, double t) {
                    const float value = jitnodes::evaluateKeyframes(keys, t);
                    if (lower == nullptr) {
                        return value;
                    }
                    return jitnodes::combineAnimLayer(lower->mode, combine, net->paramValueBelowLayer(nodeId, name, into, t), value,
                                                      jitnodes::animLayerWeightAt(*lower, t));
                };
                std::vector<float> wanted;
                for (const double t : times) {
                    wanted.push_back(wantedAt(t));
                }
                const auto holds = [&](const std::vector<jitnodes::Keyframe>& keys) {
                    for (std::size_t i = 0; i < times.size(); ++i) {
                        if (!sameValue(resultWith(keys, times[i]), wanted[i])) {
                            return false;
                        }
                    }
                    return true;
                };

                Folded fold;
                fold.net = net;
                fold.id = nodeId;
                fold.name = name;
                const jitnodes::AnimLayerMode upperMode = jitnodes::effectiveAnimLayerMode(upper.mode, combine);
                const jitnodes::AnimLayerMode lowerMode = lower != nullptr ? jitnodes::effectiveAnimLayerMode(lower->mode, combine) : jitnodes::AnimLayerMode::add;
                const bool additive = [](jitnodes::AnimLayerMode mode) {
                    return mode == jitnodes::AnimLayerMode::add || mode == jitnodes::AnimLayerMode::subtract;
                }(upperMode);
                const bool lowerLinear = lower == nullptr || ((lowerMode == jitnodes::AnimLayerMode::add || lowerMode == jitnodes::AnimLayerMode::subtract) &&
                                                              lower->weightKeys.empty());
                bool kept = false;
                if (additive && upper.weightKeys.empty() && !upperExpression && !lowerExpression && lowerLinear) {
                    std::vector<double> union_;
                    for (const std::vector<jitnodes::Keyframe>* keys : {&upperKeys, &lowerKeys}) {
                        for (const jitnodes::Keyframe& key : *keys) {
                            union_.push_back(key.time);
                        }
                    }
                    sortUnique(union_);
                    for (const double t : union_) {
                        jitnodes::Keyframe key;
                        if (const jitnodes::Keyframe* there = keyAtTime(lowerKeys, t)) {
                            key = *there;
                        } else if (const jitnodes::Keyframe* other = keyAtTime(upperKeys, t)) {
                            key = *other;
                        }
                        key.time = t;
                        key.value = lowerValueFor(t, wantedAt(t));
                        key.tangent = jitnodes::KeyTangent::free;
                        if (key.interp == jitnodes::KeyInterp::bezier) {
                            key.interp = jitnodes::KeyInterp::linear;
                        }
                        fold.keys.push_back(key);
                    }
                    kept = holds(fold.keys);
                }
                if (!kept) {
                    fold.keys.clear();
                    std::vector<double> at = frames;
                    at.insert(at.end(), keyTimes.begin(), keyTimes.end());
                    sortUnique(at);
                    for (const double t : at) {
                        fold.keys.push_back({t, lowerValueFor(t, wantedAt(t)), jitnodes::KeyInterp::linear});
                    }
                    fold.everyFrame = true;
                    if (!holds(fold.keys)) {
                        refuse("the animation of " + n.name() + " " + name + " cannot be kept the same with keys");
                    }
                }
                folded.push_back(std::move(fold));
            }
        }

        MergeResult result;
        result.into = into;
        const bool wasActive = root.activeAnimLayer() == id;
        for (Folded& fold : folded) {
            jitnodes::Node& n = fold.net->node(fold.id);
            if (into == 0 && !n.expression(fold.name).empty()) {
                n.setExpression(fold.name, "");
            }
            jitnodes::sortKeyframes(fold.keys);
            setKeysOnLayer(n, fold.name, into, std::move(fold.keys));
            n.clearLayerAnimation(fold.name, id);
            fold.net->markDirty(fold.id);
            ++result.params;
            result.everyFrame += fold.everyFrame ? 1 : 0;
        }
        root.removeAnimLayer(id);
        if (wasActive) {
            root.setActiveAnimLayer(into);
        }
        return result;
    }

}
