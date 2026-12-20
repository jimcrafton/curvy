#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/animation.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace curvy {

    using jitnodes::Matrix2D;
    using jitnodes::TransformValues;

    namespace {

        constexpr double kRadians = 3.14159265358979323846 / 180.0;
        // Beyond this many frames the check (and a key on every frame) would take too long.
        constexpr int kMostCheckedFrames = 20000;

        const char* const valueNames[] = {"tx", "ty", "rot", "sx", "sy", "skew"};
        const char* const valueCaptions[] = {"move X", "move Y", "rotation", "scale X", "scale Y", "skew"};
        constexpr int kValueCount = 6;

        double& valueAt(TransformValues& v, int index) {
            switch (index) {
                case 0: return v.tx;
                case 1: return v.ty;
                case 2: return v.rot;
                case 3: return v.sx;
                case 4: return v.sy;
                default: return v.skew;
            }
        }

        double valueAt(const TransformValues& v, int index) {
            return valueAt(const_cast<TransformValues&>(v), index);
        }

        // How far a value may move and still count as unchanged: lengths are in points, the rest in degrees or scale.
        double changeTolerance(int index) {
            return index < 2 ? 1e-3 : 1e-4;
        }

        TransformValues valuesAt(jitnodes::Network& net, jitnodes::NodeId id, double t) {
            TransformValues v;
            v.tx = net.paramValueAt(id, "tx", t);
            v.ty = net.paramValueAt(id, "ty", t);
            v.rot = net.paramValueAt(id, "rot", t);
            v.sx = net.paramValueAt(id, "sx", t);
            v.sy = net.paramValueAt(id, "sy", t);
            v.skew = net.paramValueAt(id, "skew", t);
            v.px = net.paramValueAt(id, "px", t);
            v.py = net.paramValueAt(id, "py", t);
            return v;
        }

        // Two matrices draw the same: the turn and scale within 1e-4 (relative above 1), the move within 0.01 points.
        bool sameMatrix(const Matrix2D& x, const Matrix2D& y) {
            const auto close = [](double a, double b) { return std::fabs(a - b) <= 1e-4 * (std::max)(1.0, (std::max)(std::fabs(a), std::fabs(b))); };
            return close(x.a, y.a) && close(x.b, y.b) && close(x.c, y.c) && close(x.d, y.d) && std::fabs(x.e - y.e) <= 0.01 && std::fabs(x.f - y.f) <= 0.01;
        }

        // The offset as the transform node keeps it (float precision).
        Matrix2D asKept(const Matrix2D& m) {
            const auto single = [](double value) { return double(float(value)); };
            return Matrix2D{single(m.a), single(m.b), single(m.c), single(m.d), single(m.e), single(m.f)};
        }

        bool isIdentity(const Matrix2D& m) {
            return m == Matrix2D();
        }

        void sortUnique(std::vector<double>& times) {
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return std::fabs(a - b) < 1e-9; }), times.end());
        }

    }

    bool SketchDocument::rewriteTransform(const NodeRef& xform, const Matrix2D& wantedOffset, const std::function<Matrix2D(double)>& wanted,
                                          const std::function<double(double)>& rotationShift, const std::set<double>& moreKeyTimes, bool wantedAnimated,
                                          std::string& why) {
        jitnodes::Network& net = networkOf(xform.scope);
        jitnodes::Node& node = net.node(xform.id);
        const Matrix2D offset = asKept(wantedOffset);
        if (!offset.invertible()) {
            why = "the offset would flatten it to nothing";
            return false;
        }
        const Matrix2D inverseOffset = offset.inverse();
        const double fps = frameRate() > 0.0 ? frameRate() : 24.0;

        std::set<double> keyTimes;
        const bool animated = transformAnimation(xform, keyTimes) || !moreKeyTimes.empty() || wantedAnimated;
        keyTimes.insert(moreKeyTimes.begin(), moreKeyTimes.end());

        // Every frame of the frame range, every key and the middle between keys; the current time in any case.
        std::vector<double> times;
        int firstFrame = frameRange().first, lastFrame = frameRange().last;
        if (animated) {
            if (!keyTimes.empty()) {
                firstFrame = (std::min)(firstFrame, int(std::floor(*keyTimes.begin() * fps)));
                lastFrame = (std::max)(lastFrame, int(std::ceil(*keyTimes.rbegin() * fps)));
            }
            if (lastFrame - firstFrame > kMostCheckedFrames) {
                why = "its animation spans too many frames to check every one";
                return false;
            }
            for (int frame = firstFrame; frame <= lastFrame; ++frame) {
                times.push_back(double(frame) / fps);
            }
            double previous = 0.0;
            bool first = true;
            for (const double t : keyTimes) {
                times.push_back(t);
                if (!first) {
                    times.push_back((previous + t) * 0.5);
                }
                previous = t;
                first = false;
            }
        }
        times.push_back(net.time());
        sortUnique(times);

        struct Sample {
            TransformValues old;
            TransformValues now;
        };
        // The new values at t, the rotation picked nearest the old one moved by the shift.
        // Rounding leaves a zeroed value at -4e-7, not 0: what is that close to 0 (1 for a scale) is taken as it.
        const auto newValuesAt = [&](double t, const TransformValues& old, TransformValues& out) {
            if (!jitnodes::decomposeTransform(wanted(t).then(inverseOffset), old.px, old.py, old.rot + rotationShift(t), out)) {
                return false;
            }
            for (int i = 0; i < kValueCount; ++i) {
                double& v = valueAt(out, i);
                const double rest = i == 3 || i == 4 ? (v < 0.0 ? -1.0 : 1.0) : 0.0;
                if (std::fabs(v - rest) < 1e-5) {
                    v = rest;
                }
            }
            return true;
        };
        std::map<double, Sample> samples;
        for (const double t : times) {
            Sample sample;
            sample.old = valuesAt(net, xform.id, t);
            if (!newValuesAt(t, sample.old, sample.now)) {
                why = "it would be flattened to nothing";
                return false;
            }
            samples[t] = sample;
        }

        bool changed[kValueCount] = {};
        bool constant[kValueCount] = {};
        bool any = false;
        for (int i = 0; i < kValueCount; ++i) {
            double low = 0.0, high = 0.0;
            bool first = true;
            for (const auto& [t, sample] : samples) {
                const double now = valueAt(sample.now, i);
                changed[i] = changed[i] || std::fabs(now - valueAt(sample.old, i)) > changeTolerance(i);
                low = first ? now : (std::min)(low, now);
                high = first ? now : (std::max)(high, now);
                first = false;
            }
            constant[i] = high - low <= changeTolerance(i);
            any = any || changed[i];
        }
        if (!any) {
            node.setTransformOffset(offset);
            return true;
        }
        // A changed value with animation on animation layers is baked into the base (its layers' animation of it goes), which a locked
        // layer does not allow.
        bool layered[kValueCount] = {};
        for (int i = 0; i < kValueCount; ++i) {
            if (changed[i] && !node.expression(valueNames[i]).empty()) {
                why = std::string("its ") + valueCaptions[i] + " is driven by an expression";
                return false;
            }
            for (const std::uint32_t id : changed[i] ? node.animLayersOf(valueNames[i]) : std::vector<std::uint32_t>()) {
                layered[i] = true;
                const jitnodes::AnimLayer* layer = net.findAnimLayer(id);
                if (layer != nullptr && layer->locked) {
                    why = std::string("its ") + valueCaptions[i] + " is animated on locked layer '" + layer->name + "'";
                    return false;
                }
            }
        }

        // What each changed value becomes: one number, or keys.
        std::map<int, double> plain;
        std::map<int, std::vector<jitnodes::Keyframe>> keyed;
        const double current = net.time();
        const Sample& now = samples.at(*std::find_if(times.begin(), times.end(), [&](double t) { return std::fabs(t - current) < 1e-9; }));
        for (int i = 0; i < kValueCount; ++i) {
            if (!changed[i]) {
                continue;
            }
            if (node.keyframes(valueNames[i]).empty() && constant[i]) {
                plain[i] = valueAt(now.now, i);
            } else {
                keyed[i] = {};
            }
        }

        // The key a new key at t copies its easing from: the value's own key there, else the first transform value keyed there.
        const auto templateKey = [&](int index, double t, jitnodes::Keyframe& out) {
            const auto at = [&](const char* name) {
                for (const jitnodes::Keyframe& key : node.keyframes(name)) {
                    if (std::fabs(key.time - t) < 1e-9) {
                        out = key;
                        return true;
                    }
                }
                return false;
            };
            if (at(valueNames[index])) {
                return true;
            }
            for (const char* name : {"tx", "ty", "rot", "sx", "sy", "skew", "px", "py"}) {
                if (at(name)) {
                    return true;
                }
            }
            return false;
        };
        const auto newValue = [&](int index, double t, double nearRot) {
            TransformValues old = valuesAt(net, xform.id, t);
            old.rot = nearRot - rotationShift(t);
            TransformValues out;
            if (!newValuesAt(t, old, out)) {
                return std::nan("");
            }
            return valueAt(out, index);
        };
        const auto keysAtKeyTimes = [&](int index) {
            std::vector<jitnodes::Keyframe> keys;
            for (const double t : keyTimes) {
                const Sample& sample = samples.at(t);
                jitnodes::Keyframe key;
                templateKey(index, t, key);
                key.time = t;
                key.value = float(valueAt(sample.now, index));
                if (key.tangent == jitnodes::KeyTangent::free) {
                    const double h = 1e-4;
                    const double v = valueAt(sample.now, index);
                    key.inSlope = float((v - newValue(index, t - h, sample.now.rot)) / h);
                    key.outSlope = float((newValue(index, t + h, sample.now.rot) - v) / h);
                }
                keys.push_back(key);
            }
            return keys;
        };
        const auto keysEveryFrame = [&](int index) {
            std::vector<double> at;
            for (int frame = firstFrame; frame <= lastFrame; ++frame) {
                at.push_back(double(frame) / fps);
            }
            at.insert(at.end(), keyTimes.begin(), keyTimes.end());
            sortUnique(at);
            std::vector<jitnodes::Keyframe> keys;
            for (const double t : at) {
                const TransformValues old = valuesAt(net, xform.id, t);
                TransformValues out;
                newValuesAt(t, old, out);
                jitnodes::Keyframe key;
                key.time = t;
                key.value = float(valueAt(out, index));
                key.interp = jitnodes::KeyInterp::linear;
                keys.push_back(key);
            }
            return keys;
        };
        const auto check = [&]() {
            for (const auto& [t, sample] : samples) {
                TransformValues v = sample.old;
                for (int i = 0; i < kValueCount; ++i) {
                    if (const auto found = plain.find(i); found != plain.end()) {
                        valueAt(v, i) = double(float(found->second));
                    } else if (const auto keys = keyed.find(i); keys != keyed.end()) {
                        valueAt(v, i) = jitnodes::evaluateKeyframes(keys->second, t);
                    }
                }
                if (!sameMatrix(jitnodes::transformValuesMatrix(v).then(offset), wanted(t))) {
                    return false;
                }
            }
            return true;
        };

        bool kept = false;
        if (keyed.empty() || !keyTimes.empty()) {
            for (auto& [index, keys] : keyed) {
                keys = layered[index] ? keysEveryFrame(index) : keysAtKeyTimes(index);
            }
            kept = check();
        }
        if (!kept && !keyed.empty()) {
            for (auto& [index, keys] : keyed) {
                keys = keysEveryFrame(index);
            }
            kept = check();
        }
        if (!kept) {
            why = "its animation cannot be kept the same with keys";
            return false;
        }

        for (int i = 0; i < kValueCount; ++i) {
            for (const std::uint32_t id : layered[i] ? node.animLayersOf(valueNames[i]) : std::vector<std::uint32_t>()) {
                node.clearLayerAnimation(valueNames[i], id);
            }
        }
        for (const auto& [index, value] : plain) {
            node.setFloat(valueNames[index], float(value));
        }
        for (auto& [index, keys] : keyed) {
            jitnodes::sortKeyframes(keys);
            node.setKeyframes(valueNames[index], keys);
        }
        node.setTransformOffset(offset);
        return true;
    }

    Matrix2D SketchDocument::transformMatrixAt(const NodeRef& xform, double t) {
        jitnodes::Network& net = networkOf(xform.scope);
        return jitnodes::transformValuesMatrix(valuesAt(net, xform.id, t)).then(net.node(xform.id).transformOffset());
    }

    bool SketchDocument::transformAnimation(const NodeRef& xform, std::set<double>& keyTimes) {
        const jitnodes::Node& found = node(xform);
        const jitnodes::Network& net = networkOf(xform.scope);
        bool animated = false;
        for (const char* name : {"tx", "ty", "rot", "sx", "sy", "skew", "px", "py"}) {
            // The base's keys and those of the animation layers that animate the value, with the keys of their weights.
            for (const std::uint32_t layer : animatedLayersOf(net, found, name)) {
                for (const jitnodes::Keyframe& key : keysOnLayer(found, name, layer)) {
                    keyTimes.insert(key.time);
                }
                if (const jitnodes::AnimLayer* row = layer != 0 ? net.findAnimLayer(layer) : nullptr) {
                    for (const jitnodes::Keyframe& key : row->weightKeys) {
                        keyTimes.insert(key.time);
                    }
                }
                animated = true;
            }
        }
        return animated;
    }

    SketchDocument::OffsetResult SketchDocument::editOffsets(const std::vector<NodeRef>& items, const std::string& description, TransformMode mode,
                                                            const std::function<bool(const NodeRef&, std::string&)>& edit) {
        requireUnlocked();
        OffsetResult result;
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::set<NodeRef> done;
        for (const NodeRef& item : items) {
            if (!hasNode(item)) {
                continue;
            }
            const NodeRef xform = itemTransform(item, mode);
            if (!xform.valid() || !hasNode(xform) || !done.insert(xform).second) {
                continue;
            }
            const std::string name = node(item).name();
            const NodeRef owner = itemOf(item);
            if (owner.valid() && lockedWithin(owner)) {
                result.refused.push_back(name + ": it is locked");
                continue;
            }
            const std::unique_ptr<jitnodes::Node> was = node(xform).clone();
            std::string why;
            if (!edit(xform, why)) {
                result.refused.push_back(name + ": " + why);
                continue;
            }
            if (!node(xform).hasSameStateAs(*was)) {
                ++result.changed;
            }
        }
        if (result.changed > 0) {
            commitGraphEdit(before, description);
        }
        return result;
    }

    Matrix2D SketchDocument::transformOffset(const NodeRef& item) {
        const NodeRef xform = hasNode(item) ? itemTransform(item) : NodeRef();
        return xform.valid() && hasNode(xform) ? node(xform).transformOffset() : Matrix2D();
    }

    SketchDocument::OffsetResult SketchDocument::zeroTransforms(const std::vector<NodeRef>& items, TransformPart part, TransformMode mode) {
        const char* description = part == TransformPart::Move     ? "Zero Move"
                                  : part == TransformPart::Rotate ? "Zero Rotation"
                                  : part == TransformPart::Scale  ? "Zero Scale"
                                                                  : "Zero Transform";
        return editOffsets(items, description, mode, [&](const NodeRef& xform, std::string& why) {
            jitnodes::Network& net = networkOf(xform.scope);
            const TransformValues c = valuesAt(net, xform.id, net.time());
            const double qx = c.px + c.tx, qy = c.py + c.ty;   // where the pivot shows
            Matrix2D taken;
            double shift = 0.0;
            switch (part) {
                case TransformPart::All:
                    taken = jitnodes::transformValuesMatrix(c);
                    shift = -c.rot;
                    break;
                case TransformPart::Move:
                    taken = Matrix2D::translation(c.tx, c.ty);
                    break;
                case TransformPart::Rotate:
                    taken = Matrix2D::translation(-qx, -qy).then(Matrix2D::rotation(c.rot * kRadians)).then(Matrix2D::translation(qx, qy));
                    shift = -c.rot;
                    break;
                case TransformPart::Scale: {
                    TransformValues linear = c;
                    linear.tx = linear.ty = linear.px = linear.py = 0.0;
                    taken = Matrix2D::translation(-qx, -qy)
                                .then(Matrix2D::rotation(-c.rot * kRadians))
                                .then(jitnodes::transformValuesMatrix(linear))
                                .then(Matrix2D::translation(qx, qy));
                    break;
                }
            }
            // What is left after an earlier zero is float rounding, not something to zero.
            const bool nothing = std::fabs(taken.a - 1.0) < 1e-6 && std::fabs(taken.b) < 1e-6 && std::fabs(taken.c) < 1e-6 &&
                                 std::fabs(taken.d - 1.0) < 1e-6 && std::fabs(taken.e) < 1e-4 && std::fabs(taken.f) < 1e-4;
            if (nothing) {
                return true;
            }
            const Matrix2D offset = net.node(xform.id).transformOffset();
            const auto wanted = [&net, &xform, offset](double t) { return jitnodes::transformValuesMatrix(valuesAt(net, xform.id, t)).then(offset); };
            return rewriteTransform(xform, taken.then(offset), wanted, [shift](double) { return shift; }, {}, false, why);
        });
    }

    SketchDocument::OffsetResult SketchDocument::extractOffsets(const std::vector<NodeRef>& items, TransformMode mode) {
        return editOffsets(items, "Extract Offset", mode, [&](const NodeRef& xform, std::string& why) {
            jitnodes::Network& net = networkOf(xform.scope);
            const Matrix2D offset = net.node(xform.id).transformOffset();
            if (isIdentity(offset)) {
                return true;
            }
            const double shift = std::atan2(offset.b, offset.a) / kRadians;
            const auto wanted = [&net, &xform, offset](double t) { return jitnodes::transformValuesMatrix(valuesAt(net, xform.id, t)).then(offset); };
            return rewriteTransform(xform, Matrix2D(), wanted, [shift](double) { return shift; }, {}, false, why);
        });
    }

    SketchDocument::OffsetResult SketchDocument::resetOffsets(const std::vector<NodeRef>& items, TransformMode mode) {
        return editOffsets(items, "Reset Offset", mode, [&](const NodeRef& xform, std::string&) {
            node(xform).setTransformOffset(Matrix2D());
            return true;
        });
    }

    std::optional<SketchDocument::TransformPart> SketchDocument::transformPartFromName(const std::string& name) {
        if (name == "all") {
            return TransformPart::All;
        }
        if (name == "move") {
            return TransformPart::Move;
        }
        if (name == "rotate") {
            return TransformPart::Rotate;
        }
        if (name == "scale") {
            return TransformPart::Scale;
        }
        return std::nullopt;
    }

}
