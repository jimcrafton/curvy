#include "curvy/document/timelinerows.h"

#include "curvy/document/appearancenode.h"

#include "curvy/document/keystate.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/animLayers.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <optional>
#include <tuple>

namespace curvy {

    namespace {
        constexpr std::uint32_t kLabelColours[] = {0xE8604C, 0x46B07A, 0xF2C14E, 0x6FA8DC, 0xB48CFF, 0xC9A27A, 0x7FD1B9, 0xD98EBF};

        void addFrames(std::vector<double>& to, const std::vector<double>& from) {
            to.insert(to.end(), from.begin(), from.end());
        }

        void sortUnique(std::vector<double>& frames) {
            std::sort(frames.begin(), frames.end());
            frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
        }

        std::string sheetCaptionOf(const std::string& param, bool camera) {
            static const char* const captions[][2] = {{"x", "X"}, {"y", "Y"}, {"width", "Width"}, {"height", "Height"}, {"bleed", "Bleed"},
                                                      {"zoom", "Zoom"}, {"rotation", "Rotation"}, {"outside", "Outside"},
                                                      {"distance", "Distance"}, {"focal", "Focal length"}, {"bgR", "Background R"},
                                                      {"bgG", "Background G"}, {"bgB", "Background B"}, {"bgAlpha", "Background alpha"},
                                                      {"haze", "Haze"}, {"hazeR", "Haze R"}, {"hazeG", "Haze G"}, {"hazeB", "Haze B"},
                                                      {"hazeDensity", "Haze density"}, {"hazeStart", "Haze start"}, {"hazeFill", "Haze fill"},
                                                      {"focus", "Focus"}, {"aperture", "Aperture"}, {"blades", "Blades"},
                                                      {"bladeRotation", "Blade rotation"}, {"blurLevel", "Blur level"},
                                                      {"motionBlur", "Motion blur"}, {"shutter", "Shutter"}, {"samples", "Samples"},
                                                      {"phase", "Shutter phase"}};
            for (const auto& caption : captions) {
                if (param == caption[0]) {
                    return camera && (param == "x" || param == "y") ? std::string("Centre ") + caption[1] : caption[1];
                }
            }
            return param;
        }
    }

    std::uint32_t labelColourOf(const jitnodes::Node& node) {
        return kLabelColours[node.uid() % std::size(kLabelColours)];
    }

    TimelineRowModel::TimelineRowModel(SketchDocument& document, const SelectionModel& selection) : document_(document), selection_(selection) {}

    std::string TimelineRowModel::captionOf(const std::string& param) {
        static const char* const captions[][2] = {{"tx", "Move X"}, {"ty", "Move Y"}, {"rot", "Rotate"}, {"sx", "Scale X"}, {"sy", "Scale Y"},
                                                  {"skew", "Skew"}, {"px", "Pivot X"}, {"py", "Pivot Y"}, {"opacity", "Opacity"}, {"blend", "Blend"},
                                                  {"depth", "Depth"}, {"brightness", "Brightness"}, {"intensity", "Intensity"}, {"pose", "Poses"}, {"stopsKey", "Stops"}, {"timeMode", "Time"},
                                                  {"timeOffset", "Offset"}, {"timeSpeed", "Speed"}, {"timeFrame", "Frame"}, {"r", "Red"}, {"g", "Green"}, {"b", "Blue"}};
        for (const auto& caption : captions) {
            if (param == caption[0]) {
                return caption[1];
            }
        }
        return param;
    }

    void TimelineRowModel::setScope(TimelineScope scope) {
        if (scope != scope_) {
            scope_ = scope;
            rebuild();
        }
    }

    void TimelineRowModel::setOpen(const NodeRef& object, bool open) {
        if (open == isOpen(object)) {
            return;
        }
        if (open) {
            closed_.erase(object);
        } else {
            closed_.insert(object);
        }
        rebuild();
    }

    void TimelineRowModel::setPinned(bool pinned) {
        if (pinned == isPinned()) {
            return;
        }
        if (pinned) {
            pinned_ = selectedObjects();
        } else {
            pinned_.reset();
        }
        rebuild();
    }

    std::set<NodeRef> TimelineRowModel::selectedObjects() const {
        std::set<NodeRef> objects;
        for (const NodeRef& item : selection_.items()) {
            if (!document_.hasNode(item)) {
                continue;
            }
            if (isSheet(item)) {
                objects.insert(item);
                continue;
            }
            const bool isObject = objecttree::asContainer(document_.node(item)) != nullptr;
            const NodeRef object = isObject ? item : selection_.enclosing(item);
            if (object.valid()) {
                objects.insert(object);
            }
        }
        return objects;
    }

    void TimelineRowModel::rebuild() {
        readChanges();
        rows_.clear();
        std::set<NodeRef> selected;
        if (scope_ == TimelineScope::Selected) {
            if (pinned_) {
                for (const NodeRef& object : *pinned_) {
                    if (document_.hasNode(object)) {
                        selected.insert(object);
                    }
                }
            } else {
                selected = selectedObjects();
            }
        }
        std::set<NodeRef> shown;   // the selected objects and the layers and groups around them
        for (const NodeRef& object : selected) {
            for (NodeRef at = object; at.valid(); at = selection_.enclosing(at)) {
                shown.insert(at);
            }
        }

        TimelineRow document;
        document.kind = TimelineRowKind::Document;
        document.label = "Document";
        std::vector<NodeRef> layers = childrenOf(kNoNode);
        std::reverse(layers.begin(), layers.end());
        const NodeRef edited = selection_.editedSymbol();
        if (edited.valid() && document_.hasNode(edited)) {
            layers.insert(layers.begin(), edited);
        }
        for (const NodeRef& layer : layers) {
            addFrames(document.keyFrames, keyFramesUnder(layer));
        }
        for (const NodeRef& sheet : sheets()) {
            addFrames(document.keyFrames, keyFramesUnder(sheet));
        }
        sortUnique(document.keyFrames);
        rows_.push_back(std::move(document));
        addSheetRows(selected);

        // Walks the tree; `inside` is true under an object that was selected, where everything is listed.
        struct Walk {
            TimelineRowModel& model;
            const std::set<NodeRef>& selected;
            const std::set<NodeRef>& shown;
            void operator()(const NodeRef& object, int depth, bool inside) {
                const bool listAll = selected.empty() || inside;
                if (!listAll && shown.count(object) == 0) {
                    return;
                }
                const bool open = model.isOpen(object);
                const auto& node = model.document_.node(object);
                TimelineRow row;
                row.kind = node.hasTag(layerTag) ? TimelineRowKind::Layer : TimelineRowKind::Group;
                row.depth = depth;
                row.label = objectLabel(node);
                row.object = object;
                row.open = open;
                row.colour = labelColourOf(node);
                row.keyFrames = model.keyFramesUnder(object);
                model.rows_.push_back(std::move(row));
                if (!open) {
                    return;
                }
                const std::uint32_t colour = model.rows_.back().colour;
                for (TimelineRow& param : model.paramRowsOf(object, depth + 1, true)) {
                    param.colour = colour;
                    model.rows_.push_back(std::move(param));
                }
                model.addInstanceRows(object, depth + 1, colour);
                std::vector<NodeRef> groups = model.childrenOf(object);
                std::reverse(groups.begin(), groups.end());
                for (const NodeRef& group : groups) {
                    (*this)(group, depth + 1, inside || selected.count(object) != 0);
                }
            }
        };
        Walk walk{*this, selected, shown};
        for (const NodeRef& layer : layers) {
            walk(layer, 1, false);
        }
        addWeightRows();
        onChanged(*this);
    }

    void TimelineRowModel::addInstanceRows(const NodeRef& object, int depth, std::uint32_t colour) {
        const auto found = instancesIn_.find(object);
        if (found == instancesIn_.end()) {
            return;
        }
        std::set<NodeRef> selected;
        if (scope_ == TimelineScope::Selected && !pinned_) {
            for (const NodeRef& item : selection_.items()) {
                selected.insert(document_.hasNode(item) ? document_.itemOf(item) : item);
            }
        }
        const bool some = std::any_of(found->second.begin(), found->second.end(), [&selected](const NodeRef& ref) { return selected.count(ref) != 0; });
        const FrameRange range = document_.frameRange();
        for (const NodeRef& instance : found->second) {
            if (some && selected.count(instance) == 0) {
                continue;
            }
            const SketchDocument::InstanceCycle& cycle = cycleOf(instance, range);
            if (cycle.length <= 0.0 || cycle.mode == jitnodes::InstanceTime::frame) {
                continue;
            }
            TimelineRow row;
            row.kind = TimelineRowKind::Instance;
            row.depth = depth;
            row.label = objectLabel(document_.node(instance));
            row.object = instance;
            row.colour = colour;
            row.loops = cycle.mode == jitnodes::InstanceTime::loop;
            row.starts = cycle.starts;
            row.begins = cycle.begins;
            row.ends = cycle.ends;
            rows_.push_back(std::move(row));
        }
    }

    const SketchDocument::InstanceCycle& TimelineRowModel::cycleOf(const NodeRef& instance, const FrameRange& range) {
        const double fps = document_.network().fps();
        if (range.first != cyclesRange_.first || range.last != cyclesRange_.last || fps != cyclesFps_) {
            cycles_.clear();
            cyclesRange_ = range;
            cyclesFps_ = fps;
        }
        const auto kept = cycles_.find(instance);
        // Keys and expressions on the timing can follow anything, the animation layers too.
        if (kept != cycles_.end() && animated_.count(document_.instanceNodeOf(instance)) == 0) {
            return kept->second.cycle;
        }
        KeptCycle& made = cycles_[instance];
        made.symbol = document_.definitionOf(instance);
        made.cycle = document_.instanceCycle(instance, range);
        return made.cycle;
    }

    bool TimelineRowModel::isSheet(const NodeRef& node) const {
        if (document_.isCamera(node)) {
            return true;
        }
        if (!document_.isArtboard(node)) {
            return false;
        }
        const jitnodes::Node& artboard = document_.node(node);
        const std::vector<std::string>& names = artboard.floatNames();
        return std::any_of(names.begin(), names.end(), [&artboard](const std::string& name) { return artboard.isAnimated(name); });
    }

    std::vector<NodeRef> TimelineRowModel::sheets() const {
        std::vector<NodeRef> found = document_.cameras();
        for (const NodeRef& artboard : document_.artboards()) {
            if (isSheet(artboard)) {
                found.push_back(artboard);
            }
        }
        return found;
    }

    void TimelineRowModel::addSheetRows(const std::set<NodeRef>& selected) {
        for (const NodeRef& sheet : sheets()) {
            if (!selected.empty() && selected.count(sheet) == 0) {
                continue;
            }
            const jitnodes::Node& node = document_.node(sheet);
            TimelineRow row;
            row.kind = document_.isCamera(sheet) ? TimelineRowKind::Camera : TimelineRowKind::Artboard;
            row.depth = 1;
            row.label = objectLabel(node);
            row.object = sheet;
            row.open = isOpen(sheet);
            row.colour = labelColourOf(node);
            row.keyFrames = keyFramesUnder(sheet);
            const bool open = row.open;
            const std::uint32_t colour = row.colour;
            rows_.push_back(std::move(row));
            if (!open) {
                continue;
            }
            for (TimelineRow& param : paramRowsOf(sheet, 2, true)) {
                param.colour = colour;
                rows_.push_back(std::move(param));
            }
        }
    }

    void TimelineRowModel::addWeightRows() {
        const double fps = document_.network().fps();
        bool any = false;
        const std::vector<jitnodes::AnimLayer>& table = document_.animLayers();
        for (auto layer = table.rbegin(); layer != table.rend(); ++layer) {
            if (layer->weightKeys.empty()) {
                continue;
            }
            if (!any) {
                any = true;
                TimelineRow group;
                group.kind = TimelineRowKind::Weights;
                group.label = "Layer weights";
                group.colour = kBaseLayerColour;
                rows_.push_back(std::move(group));
            }
            TimelineRow row;
            row.kind = TimelineRowKind::Weight;
            row.depth = 1;
            row.label = layer->name + " weight";
            row.layer = layer->id;
            row.colour = document_.animLayerColour(layer->id);
            row.layerColour = row.colour;
            row.muted = layer->muted;
            row.keyframes = layer->weightKeys;
            for (const jitnodes::Keyframe& key : row.keyframes) {
                row.keys.push_back(TimelineKey{key.time * fps, key.time, key.value, key.interp});
                row.keyFrames.push_back(key.time * fps);
            }
            rows_.push_back(std::move(row));
        }
    }

    std::vector<std::pair<double, float>> TimelineRowModel::sampleExpression(const NodeRef& node, const std::string& param) {
        constexpr int kMostSamples = 1000;
        const double fps = document_.network().fps();
        const FrameRange range = document_.frameRange();
        const int count = range.last - range.first + 1;
        const int step = (std::max)(1, (count + kMostSamples - 1) / kMostSamples);
        jitnodes::Network& network = document_.networkOf(node.scope);
        std::vector<std::pair<double, float>> samples;
        try {
            for (int frame = range.first; frame <= range.last; frame += step) {
                samples.emplace_back(double(frame), network.paramValueAt(node.id, param, double(frame) / fps));
            }
            if (!samples.empty() && samples.back().first < double(range.last)) {
                samples.emplace_back(double(range.last), network.paramValueAt(node.id, param, double(range.last) / fps));
            }
        } catch (const std::exception&) {
            samples.clear();   // a broken expression draws nothing; its row still shows the text
        }
        return samples;
    }

    std::vector<TimelineRow> TimelineRowModel::paramRowsOf(const NodeRef& object, int depth, bool sample) {
        const double fps = document_.network().fps();
        std::vector<TimelineRow> rows;
        const auto addNode = [&](const NodeRef& ref, bool captionOnly) {
            const jitnodes::Node& node = document_.node(ref);
            const jitnodes::Network& net = document_.networkOf(ref.scope);
            std::set<std::string> following;   // an instance's values that are the symbol's: they show in the symbol
            if (node.typeName() == jitnodes::instanceNodeType) {
                for (const SketchDocument::InstanceParam& param : document_.instanceParams(ref)) {
                    if (!param.own) {
                        following.insert(param.params.begin(), param.params.end());
                    }
                }
            }
            for (const std::string& name : node.floatNames()) {
                if (!node.isAnimated(name)) {
                    continue;
                }
                for (const std::uint32_t layer : animatedLayersOf(net, node, name)) {
                    if (layer == 0 && following.count(name) != 0) {
                        continue;
                    }
                    TimelineRow row;
                    row.kind = TimelineRowKind::Param;
                    row.depth = depth;
                    row.label = isSheet(ref) ? sheetCaptionOf(name, document_.isCamera(ref))
                                             : captionOnly ? captionOf(name)
                                             : objectLabel(node.typeName() == jitnodes::instanceNodeType ? document_.node(document_.parentOfScope(ref.scope)) : node) +
                                                   " " + captionOf(name);
                    if (layer != 0) {
                        row.label += " [" + document_.animLayerName(layer) + "]";
                        row.layerColour = document_.animLayerColour(layer);
                        const jitnodes::AnimLayer* found = document_.findAnimLayer(layer);
                        row.muted = found != nullptr && found->muted;
                    }
                    row.object = object;
                    row.node = ref;
                    row.param = name;
                    row.layer = layer;
                    row.expression = expressionOnLayer(node, name, layer);
                    if (sample && !row.expression.empty()) {
                        row.samples = sampleExpression(ref, name);
                    }
                    bool allHeld = true;
                    row.keyframes = keysOnLayer(node, name, layer);
                    row.poses = isPoseParam(node, name);
                    if (row.poses) {
                        row.keyframes = posesByOrder(std::move(row.keyframes));
                        for (jitnodes::Keyframe& key : row.keyframes) {
                            key.value += 1.0f;
                        }
                    }
                    for (const jitnodes::Keyframe& key : row.keyframes) {
                        row.keys.push_back(TimelineKey{key.time * fps, key.time, key.value, key.interp});
                        row.keyFrames.push_back(key.time * fps);
                        allHeld = allHeld && key.interp == jitnodes::KeyInterp::constant;
                    }
                    row.stepped = !row.keys.empty() && allHeld;
                    rows.push_back(std::move(row));
                }
            }
        };
        addNode(object, true);   // its own parameters, its transform among them
        if (isSheet(object)) {
            return rows;
        }
        const auto inside = animatedIn_.find(object);
        if (inside != animatedIn_.end()) {
            for (const NodeRef& ref : inside->second) {
                addNode(ref, false);
            }
        }
        return rows;
    }

    void TimelineRowModel::readAnimated(const NodeRef& ref) {
        const jitnodes::Node& node = document_.node(ref);
        if (node.typeName() == jitnodes::instanceNodeType) {
            instances_.insert(ref);
        } else {
            instances_.erase(ref);
        }
        const std::vector<std::string> names = node.floatNames();
        if (std::any_of(names.begin(), names.end(), [&node](const std::string& name) { return node.isAnimated(name); })) {
            animated_.insert(ref);
        } else {
            animated_.erase(ref);
        }
    }

    void TimelineRowModel::readAllAnimated(const jitnodes::Network& network, std::uint32_t scope) {
        for (const jitnodes::NodeId id : network.nodeIds()) {
            const NodeRef ref(scope, id);
            readAnimated(ref);
            if (const auto* object = dynamic_cast<const ObjectNode*>(&network.node(id))) {
                readAllAnimated(object->network(), document_.scopeOfSubnet(ref));
            }
        }
    }

    void TimelineRowModel::readChanges() {
        const GraphChanges changes = document_.changesSince(mark_);
        mark_ = changes.mark;
        if (changes.everything) {
            animated_.clear();
            instances_.clear();
            children_.clear();
            cycles_.clear();
            readAllAnimated(document_.network(), 0);
            groupAnimated();
            return;
        }
        if (changes.nodes.empty()) {
            return;
        }
        if (!changes.rewired.empty()) {
            children_.clear();
            for (std::set<NodeRef>* kept : {&animated_, &instances_}) {
                for (auto at = kept->begin(); at != kept->end();) {
                    at = document_.hasNode(*at) ? std::next(at) : kept->erase(at);
                }
            }
        }
        for (auto at = cycles_.begin(); at != cycles_.end();) {
            const bool stale = changes.nodes.count(at->first) != 0 || !at->second.symbol.valid() || changes.nodes.count(at->second.symbol) != 0;
            at = stale ? cycles_.erase(at) : std::next(at);
        }
        for (const NodeRef& ref : changes.nodes) {
            if (!document_.hasNode(ref)) {
                continue;
            }
            readAnimated(ref);
            // A node added with its contents made before the last mark: they are in no log.
            const auto* object = dynamic_cast<const ObjectNode*>(&document_.node(ref));
            if (object != nullptr && changes.rewired.count(ref.scope) != 0) {
                readAllAnimated(object->network(), document_.scopeOfSubnet(ref));
            }
        }
        groupAnimated();
    }

    const std::vector<NodeRef>& TimelineRowModel::childrenOf(const NodeRef& parent) {
        const auto found = children_.find(parent);
        return found != children_.end() ? found->second : children_.emplace(parent, document_.childrenOf(parent)).first->second;
    }

    void TimelineRowModel::groupAnimated() {
        // By object, then by the node of the object's own network it is or is in, that node first.
        std::map<NodeRef, std::map<std::tuple<jitnodes::NodeId, bool, NodeRef>, NodeRef>> found;
        for (const NodeRef& ref : animated_) {
            const NodeRef owner = document_.parentOfScope(ref.scope);
            if (!owner.valid() || objecttree::asContainer(document_.node(ref)) != nullptr) {
                continue;
            }
            if (objecttree::asContainer(document_.node(owner)) != nullptr) {
                found[owner][{ref.id, false, ref}] = ref;
            } else if (objecttree::asShapeObject(document_.node(owner)) != nullptr) {
                found[document_.parentOfScope(owner.scope)][{owner.id, true, ref}] = ref;
            }
        }
        animatedIn_.clear();
        for (const auto& [object, refs] : found) {
            for (const auto& entry : refs) {
                animatedIn_[object].push_back(entry.second);
            }
        }
        instancesIn_.clear();
        for (const NodeRef& ref : instances_) {
            const NodeRef holder = document_.parentOfScope(ref.scope);
            if (holder.valid() && objecttree::asShapeObject(document_.node(holder)) != nullptr) {
                instancesIn_[document_.parentOfScope(holder.scope)].push_back(holder);
            }
        }
    }

    std::vector<TimelineRowValue> TimelineRowModel::values() {
        std::vector<TimelineRowValue> values(rows_.size());
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const TimelineRow& row = rows_[i];
            if (row.kind == TimelineRowKind::Weight) {
                if (const jitnodes::AnimLayer* layer = document_.findAnimLayer(row.layer)) {
                    char text[32];
                    std::snprintf(text, sizeof(text), "%.2f", double(jitnodes::animLayerWeightAt(*layer, document_.time())));
                    values[i].text = text;
                }
                continue;
            }
            if (row.kind != TimelineRowKind::Param || !document_.hasNode(row.node)) {
                continue;
            }
            if (!row.expression.empty()) {
                values[i].text = "= " + row.expression;
                continue;
            }
            if (row.poses) {
                const std::string one = row.param == AppearanceNode::stopsKeyParam ? " key" : " pose";
                values[i].text = std::to_string(row.keys.size()) + one + (row.keys.size() == 1 ? "" : "s");
            } else {
                const float value = document_.networkOf(row.node.scope).paramValue(row.node.id, row.param);
                char text[32];
                std::snprintf(text, sizeof(text), std::fabs(value) < 10.0f ? "%.2f" : "%.1f", double(value));
                values[i].text = text;
            }
            // The row's own layer's keys, not the active layer's.
            const std::vector<jitnodes::Keyframe>& keys = keysOnLayer(document_.node(row.node), row.param, row.layer);
            const bool onKey = std::any_of(keys.begin(), keys.end(), [this](const jitnodes::Keyframe& key) { return std::fabs(key.time - document_.time()) < 1e-6; });
            values[i].keyState = int(keys.empty() ? KeyState::NotKeyed : onKey ? KeyState::OnKey : KeyState::Between);
        }
        return values;
    }

    std::vector<KeyRef> TimelineRowModel::keysOf(const TimelineRow& row, std::optional<double> frame) {
        readChanges();
        std::vector<KeyRef> keys;
        const auto addRow = [&keys, &frame](const TimelineRow& param) {
            for (const TimelineKey& key : param.keys) {
                if (!frame || std::fabs(key.frame - *frame) < 1e-6) {
                    keys.push_back(KeyRef{param.node, param.param, key.time, param.layer});
                }
            }
        };
        if (row.kind == TimelineRowKind::Param) {
            addRow(row);
            return keys;
        }
        if (row.kind == TimelineRowKind::Weights || row.kind == TimelineRowKind::Weight || row.kind == TimelineRowKind::Instance) {
            return keys;
        }
        std::vector<NodeRef> objects;
        if (row.kind == TimelineRowKind::Document) {
            objects = childrenOf(kNoNode);
            const std::vector<NodeRef> beside = sheets();
            objects.insert(objects.end(), beside.begin(), beside.end());
        } else {
            objects.push_back(row.object);
        }
        while (!objects.empty()) {
            const NodeRef object = objects.back();
            objects.pop_back();
            if (!document_.hasNode(object)) {
                continue;
            }
            for (const TimelineRow& param : paramRowsOf(object, 0)) {
                addRow(param);
            }
            if (isSheet(object)) {
                continue;
            }
            for (const NodeRef& group : childrenOf(object)) {
                objects.push_back(group);
            }
        }
        return keys;
    }

    bool TimelineRowModel::hasKey(const KeyRef& key) const {
        if (!document_.hasNode(key.node)) {
            return false;
        }
        const jitnodes::Node& node = document_.node(key.node);
        if (!node.hasFloat(key.param)) {
            return false;
        }
        if (key.layer != 0 && document_.findAnimLayer(key.layer) == nullptr) {
            return false;
        }
        const std::vector<jitnodes::Keyframe>& keys = keysOnLayer(node, key.param, key.layer);
        return std::any_of(keys.begin(), keys.end(), [&key](const jitnodes::Keyframe& at) { return std::fabs(at.time - key.time) < 1e-6; });
    }

    std::vector<double> TimelineRowModel::keyFramesUnder(const NodeRef& object) {
        std::vector<double> frames;
        for (const TimelineRow& row : paramRowsOf(object, 0)) {
            addFrames(frames, row.keyFrames);
        }
        if (!isSheet(object)) {
            for (const NodeRef& group : childrenOf(object)) {
                addFrames(frames, keyFramesUnder(group));
            }
        }
        sortUnique(frames);
        return frames;
    }

}
