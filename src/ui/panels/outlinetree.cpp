#include "curvy/ui/panels/outlinetree.h"

#include "curvy/document/imagenode.h"

#include "curvy/base/utf8.h"
#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pathediting.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <jitnodes/graph/network.h>

#include <newui/uicolormanager.h>

#include <algorithm>
#include <any>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <set>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kToggleSize = 14.0f;
        constexpr float kToggleStep = 20.0f;
        constexpr float kRightMargin = 6.0f;
        constexpr double kChipWidth = 22.0, kChipHeight = 12.0;

        std::string keyOf(const NodeRef& ref) {
            return std::to_string(ref.scope) + ":" + std::to_string(ref.id);
        }

        std::string itemKey(const NodeRef& item) {
            return "d/" + keyOf(item);
        }

        bool contains(const std::string& haystack, const char* needle) {
            return haystack.find(needle) != std::string::npos;
        }

        std::string iconForType(const std::string& type) {
            if (type == fillNodeType) {
                return "icons/node-fill.svg";
            }
            if (type == strokeNodeType) {
                return "icons/node-stroke.svg";
            }
            const std::string name = asciiLower(type);
            if (contains(name, "text") || contains(name, "glyphs")) {
                return "icons/node-text.svg";
            }
            if (contains(name, "image")) {
                return "icons/node-image.svg";
            }
            if (contains(name, "symbol") || contains(name, "instance")) {
                return "icons/node-symbol.svg";
            }
            if (contains(name, "path") || contains(name, "stroke") || contains(name, "line") || contains(name, "curve")) {
                return "icons/node-path.svg";
            }
            if (contains(name, "circle") || contains(name, "rect") || contains(name, "ellipse") || contains(name, "polygon") || contains(name, "star")) {
                return "icons/node-shape.svg";
            }
            return "icons/node-effect.svg";
        }

        const char* const shapeObjectIcon = "icons/node-object.svg";
        const char* const lightIcon = "icons/node-light.svg";
        const char* const symbolIcon = "icons/node-symbol.svg";

        // A layer or group; a shape object is listed as a shape (its row stands for the object, the rows under it for its chain).
        const ObjectNode* objectOf(SketchDocument& document, const NodeRef& ref) {
            return objecttree::asContainer(document.node(ref));
        }

        void describeObject(SketchDocument& document, const SelectionModel& selection, const NodeRef& ref, OutlineRow& row) {
            const jitnodes::Node& node = document.node(ref);
            const bool layer = node.hasTag(layerTag);
            row.kind = layer ? OutlineRow::Kind::Layer : OutlineRow::Kind::Group;
            row.icon = layer ? "icons/node-layer.svg" : "icons/node-group.svg";
            row.toggles = true;
            row.hidden = !document.objectVisible(ref);
            row.locked = document.objectLocked(ref);
            row.active = layer && ref == selection.activeLayer();
        }

        void addChip(SketchDocument& document, const NodeRef& shape, OutlineRow& row) {
            const bool light = document.isLight(shape);
            if (!light && !shapeOf(document, shape).valid()) {
                return;   // a chain the graph view left without a source (a fill with nothing wired in) has no shape colour
            }
            std::optional<newui::Color> color = light ? document.light(shape).colour : document.shapeColor(shape, SketchDocument::LookKind::Fill);
            if (!color) {
                color = document.shapeColor(shape, SketchDocument::LookKind::Stroke);
            }
            if (color) {
                const auto channel = [](float value) { return std::uint32_t(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
                row.chip = true;
                row.chipColor = (channel(color->r) << 16) | (channel(color->g) << 8) | channel(color->b);
                row.chipAlpha = std::clamp(double(color->a), 0.0, 1.0);
            }
        }

        void addDocumentItems(SketchDocument& document, const SelectionModel& selection, const NodeRef& parent, std::size_t depth, std::vector<OutlineRow>& rows) {
            const std::vector<NodeRef> items = document.itemsOf(parent);
            for (auto it = items.rbegin(); it != items.rend(); ++it) {
                std::vector<OutlineRow> own = outlineItemRows(document, selection, *it, depth);
                const bool container = own.front().toggles;
                std::move(own.begin(), own.end(), std::back_inserter(rows));
                if (container) {
                    addDocumentItems(document, selection, *it, depth + 1, rows);
                }
            }
        }

        // Flow rows of one network: each sink (a node nothing uses) and, under it, what feeds it.
        struct FlowWalk {
            SketchDocument& document;
            const SelectionModel& selection;
            std::vector<OutlineRow>& rows;
            std::set<NodeRef> shown;

            void network(std::uint32_t scope, std::size_t depth, const std::string& via) {
                const jitnodes::Network* net = document.findNetwork(scope);
                if (net == nullptr) {
                    return;
                }
                std::vector<jitnodes::NodeId> sinks;
                for (const jitnodes::NodeId id : net->nodeIds()) {
                    if (net->consumersOf(id).empty()) {
                        sinks.push_back(id);
                    }
                }
                std::sort(sinks.begin(), sinks.end());
                const jitnodes::NodeId display = net->displayNode();
                const auto first = std::find(sinks.begin(), sinks.end(), display);
                if (first != sinks.end()) {
                    std::rotate(sinks.begin(), first, first + 1);
                }
                for (const jitnodes::NodeId id : sinks) {
                    node(NodeRef(scope, id), depth, via);
                }
            }

            void node(const NodeRef& ref, std::size_t depth, const std::string& via) {
                const jitnodes::Node& n = document.node(ref);
                OutlineRow row;
                row.depth = depth;
                row.node = ref;
                row.key = via + "/" + keyOf(ref);
                row.text = objectLabel(n);
                row.summary = n.typeName();
                row.icon = objecttree::asShapeObject(n) != nullptr ? shapeObjectIcon : iconForType(row.summary);
                row.hidden = n.bypassed();
                const bool object =objectOf(document, ref) != nullptr;
                if (object) {
                    describeObject(document, selection, ref, row);
                    row.kind = n.hasTag(layerTag) ? OutlineRow::Kind::Layer : OutlineRow::Kind::Group;
                }
                if (shown.count(ref) != 0) {
                    row.kind = OutlineRow::Kind::Link;
                    row.text = "-> " + row.text;
                    row.toggles = false;
                    rows.push_back(row);
                    return;
                }
                shown.insert(ref);
                rows.push_back(row);
                if (object || objecttree::asShapeObject(n) != nullptr) {
                    network(document.scopeOfSubnet(ref), depth + 1, row.key);
                    return;
                }
                const jitnodes::Network& net = document.networkOf(ref.scope);
                for (int i = 0; i < n.inputCount(); ++i) {
                    const jitnodes::NodeId input = net.inputOf(ref.id, i);
                    if (input != jitnodes::invalidNodeId && net.hasNode(input)) {
                        node(NodeRef(ref.scope, input), depth + 1, row.key);
                    }
                }
            }
        };

        double baselineFor(const BLFont& font, double centerY) {
            const BLFontMetrics& metrics = font.metrics();
            return centerY - (metrics.ascent + metrics.descent) * 0.5 + metrics.ascent;
        }

        float lockLeft(float width) {
            return width - kRightMargin - kToggleSize;
        }

        float eyeLeft(float width) {
            return lockLeft(width) - kToggleStep;
        }

        // The mark of a missing font or picture, beside the chip.
        float missingLeft(const OutlineRow& row, float width) {
            return width - kRightMargin - (row.chip ? float(kChipWidth) + 6.0f : 0.0f) - kToggleSize;
        }
    }

    std::vector<OutlineRow> outlineItemRows(SketchDocument& document, const SelectionModel& selection, const NodeRef& item, std::size_t depth,
                                            const OutlineRow* was) {
        std::vector<OutlineRow> rows;
        OutlineRow row;
        row.depth = depth;
        row.key = itemKey(item);
        if (objectOf(document, item) != nullptr) {
            row.node = item;
            row.text = objectLabel(document.node(item));
            describeObject(document, selection, item, row);
            if (was != nullptr) {
                row.summary = was->summary;
            } else {
                const std::size_t count = document.itemsOf(item).size();
                row.summary = count == 0 ? std::string() : std::to_string(count);
            }
            rows.push_back(std::move(row));
            return rows;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, item);
        const NodeRef shape = findInShape(document, SelectionModel::Role::Shape, item);
        row.kind = OutlineRow::Kind::Shape;
        const bool shapeObject = objecttree::asShapeObject(document.node(item)) != nullptr;
        row.node = shapeObject || !shape.valid() ? item : shape;
        row.text = objectLabel(document.node(row.node));
        row.icon = document.isInstance(item) ? symbolIcon : document.isLight(item) ? lightIcon : document.isImage(item) ? iconForType(imageNodeType) : shapeObject ? shapeObjectIcon : iconForType(document.node(shape.valid() ? shape : item).typeName());
        row.hidden = document.node(item).bypassed();
        addChip(document, item, row);
        row.missing = !document.missingFontOf(item).empty() || !document.missingPictureOf(item).empty() ||
                      !pointEditHint(document, item).empty();
        rows.push_back(std::move(row));
        for (const NodeRef& link : chain) {
            OutlineRow step;
            step.depth = depth + 1;
            step.key = rows.front().key + "/" + keyOf(link);
            step.node = link;
            step.text = document.node(link).name();
            step.summary = document.node(link).typeName();
            step.icon = iconForType(step.summary);
            step.hidden = document.node(link).bypassed();
            rows.push_back(std::move(step));
            const jitnodes::Node& node = document.node(link);
            for (const char* channel : {"r", "g", "b", "alpha"}) {
                rows.front().follows = rows.front().follows || (node.hasFloat(channel) && node.isAnimated(channel));
            }
        }
        return rows;
    }

    std::vector<OutlineRow> outlineDocumentRows(SketchDocument& document, const SelectionModel& selection) {
        std::vector<OutlineRow> rows;
        addDocumentItems(document, selection, kNoNode, 0, rows);
        return rows;
    }

    std::vector<OutlineRow> outlineFlowRows(SketchDocument& document, const SelectionModel& selection) {
        std::vector<OutlineRow> rows;
        FlowWalk walk{document, selection, rows, {}};
        walk.network(0, 0, "f");
        return rows;
    }

    std::vector<OutlineRow> filterOutlineRows(const std::vector<OutlineRow>& rows, const std::string& filter) {
        if (filter.empty()) {
            return rows;
        }
        const std::string needle = asciiLower(filter);
        std::vector<bool> keep(rows.size(), false);
        std::vector<bool> match(rows.size(), false);
        std::vector<std::size_t> stack;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            stack.resize((std::min)(rows[i].depth, stack.size()));
            stack.push_back(i);
            match[i] = asciiLower(rows[i].text).find(needle) != std::string::npos || asciiLower(rows[i].summary).find(needle) != std::string::npos;
            if (match[i]) {
                for (const std::size_t k : stack) {
                    keep[k] = true;
                }
            }
        }
        std::vector<OutlineRow> out;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (keep[i]) {
                out.push_back(rows[i]);
                out.back().dim = !match[i];
            }
        }
        return out;
    }

    OutlineHit outlineHitAt(const OutlineRow& row, float width, float x) {
        const float pad = (kToggleStep - kToggleSize) * 0.5f;
        if (!row.toggles) {
            const float left = missingLeft(row, width);
            return row.missing && x >= left - pad && x < left + kToggleSize + pad ? OutlineHit::Missing : OutlineHit::Row;
        }
        if (x >= lockLeft(width) - pad && x < lockLeft(width) + kToggleSize + pad) {
            return OutlineHit::Lock;
        }
        if (x >= eyeLeft(width) - pad && x < eyeLeft(width) + kToggleSize + pad) {
            return OutlineHit::Eye;
        }
        return OutlineHit::Row;
    }

    // ---- The model ----

    void OutlineTreeModel::setRows(std::vector<OutlineRow> rows) {
        rows_ = std::move(rows);
        top_.clear();
        children_.assign(rows_.size(), {});
        parent_.assign(rows_.size(), rows_.size());
        position_.assign(rows_.size(), 0);
        std::vector<std::size_t> open;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const std::size_t depth = (std::min)(rows_[i].depth, open.size());
            rows_[i].depth = depth;
            open.resize(depth);
            if (depth == 0) {
                position_[i] = top_.size();
                top_.push_back(i);
            } else {
                parent_[i] = open[depth - 1];
                position_[i] = children_[open[depth - 1]].size();
                children_[open[depth - 1]].push_back(i);
            }
            open.push_back(i);
        }
        byKey_.clear();
        onChanged(*this);
    }

    const OutlineRow* OutlineTreeModel::rowOfItem(const NodeRef& item) {
        if (byKey_.empty()) {
            for (std::size_t i = 0; i < rows_.size(); ++i) {
                if (rows_[i].kind != OutlineRow::Kind::Node) {
                    byKey_.emplace(rows_[i].key, i);
                }
            }
        }
        const auto found = byKey_.find(itemKey(item));
        return found != byKey_.end() ? &rows_[found->second] : nullptr;
    }

    std::vector<OutlineRow> OutlineTreeModel::rowsAfter(SketchDocument& document, const SelectionModel& selection, const std::set<NodeRef>& changed) {
        std::vector<OutlineRow> rows;
        rows.reserve(rows_.size() + 16);
        const std::function<void(const NodeRef&, std::size_t)> add = [&](const NodeRef& parent, std::size_t depth) {
            const std::vector<NodeRef> items = document.itemsOf(parent);
            for (auto it = items.rbegin(); it != items.rend(); ++it) {
                const OutlineRow* was = changed.count(*it) == 0 ? rowOfItem(*it) : nullptr;
                if (was != nullptr && was->depth == depth) {
                    const auto from = rows_.begin() + (was - rows_.data());
                    rows.insert(rows.end(), from, std::find_if(from + 1, rows_.end(), [depth](const OutlineRow& row) { return row.depth <= depth; }));
                    continue;
                }
                std::vector<OutlineRow> own = outlineItemRows(document, selection, *it, depth);
                const bool container = own.front().toggles;
                std::move(own.begin(), own.end(), std::back_inserter(rows));
                if (container) {
                    add(*it, depth + 1);
                }
            }
        };
        add(kNoNode, 0);
        return rows;
    }

    bool OutlineTreeModel::replaceRows(const NodeRef& item, const std::vector<OutlineRow>& rows) {
        const OutlineRow* was = rowOfItem(item);
        const std::size_t first = was != nullptr ? std::size_t(was - rows_.data()) : rows_.size();
        if (rows.empty() || first + rows.size() > rows_.size()) {
            return false;
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows_[first + i].key != rows[i].key) {
                return false;
            }
        }
        const std::size_t end = first + rows.size();
        if (rows.front().kind != rows_[first].kind || (rows.front().kind == OutlineRow::Kind::Shape && end < rows_.size() && rows_[end].depth > rows_[first].depth)) {
            return false;
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const std::size_t depth = rows_[first + i].depth;
            rows_[first + i] = rows[i];
            rows_[first + i].depth = depth;
        }
        onRowsReplaced(*this);
        return true;
    }

    void OutlineTreeModel::setActive(const NodeRef& layer) {
        for (OutlineRow& row : rows_) {
            if (row.kind == OutlineRow::Kind::Layer) {
                row.active = row.node == layer;
            }
        }
        onRowsReplaced(*this);
    }

    std::size_t OutlineTreeModel::indexOf(const std::vector<std::size_t>& path, bool& valid) const {
        valid = true;
        std::size_t current = rows_.size();
        for (const std::size_t step : path) {
            const std::vector<std::size_t>& list = current == rows_.size() ? top_ : children_[current];
            if (step >= list.size()) {
                valid = false;
                return rows_.size();
            }
            current = list[step];
        }
        return current;
    }

    const OutlineRow* OutlineTreeModel::rowAt(const std::vector<std::size_t>& path) const {
        bool valid = false;
        const std::size_t index = indexOf(path, valid);
        return valid && index < rows_.size() ? &rows_[index] : nullptr;
    }

    std::vector<std::size_t> OutlineTreeModel::pathOf(std::size_t index) const {
        std::vector<std::size_t> path;
        while (index < rows_.size()) {
            path.insert(path.begin(), position_[index]);
            index = parent_[index];
        }
        return path;
    }

    std::size_t OutlineTreeModel::childCount(const std::vector<std::size_t>& path) const {
        bool valid = false;
        const std::size_t index = indexOf(path, valid);
        if (!valid) {
            return 0;
        }
        return index == rows_.size() ? top_.size() : children_[index].size();
    }

    std::any OutlineTreeModel::value(const std::any& key) {
        if (const auto* path = std::any_cast<std::vector<std::size_t>>(&key)) {
            if (const OutlineRow* row = rowAt(*path)) {
                return row->text;
            }
        }
        return std::any();
    }

    // ---- The row ----

    void OutlineTreeItem::paint(BLContext& ctx, const Rect& rect, const std::vector<std::size_t>& path, TreeController& controller) {
        Item::paint(ctx, rect);
        const auto* model = dynamic_cast<const OutlineTreeModel*>(controller.model());
        const OutlineRow* row = model != nullptr ? model->rowAt(path) : nullptr;
        if (row == nullptr) {
            TreeItem::paint(ctx, rect, path, controller);
            return;
        }
        const Rect bounds = clientBounds();
        const double left = bounds.left();
        const double top = bounds.top();
        const double width = bounds.size().width;
        const double height = bounds.size().height;
        const double centerY = top + height * 0.5;
        const Theme& theme = Theme::current();
        const bool faint = row->hidden || row->dim;

        double right = left + width - kRightMargin;
        if (row->toggles) {
            ctx.save();
            ctx.set_global_alpha(row->hidden ? 0.35 : 1.0);
            Item::paintItemIcon(ctx, left + eyeLeft(float(width)), centerY, std::string("icons/eye.svg"), kToggleSize, 0.0f);
            ctx.set_global_alpha(row->locked ? 1.0 : 0.25);
            Item::paintItemIcon(ctx, left + lockLeft(float(width)), centerY, std::string("icons/lock.svg"), kToggleSize, 0.0f);
            ctx.restore();
            right = left + eyeLeft(float(width)) - 6.0;
        }
        if (row->chip) {
            const double x = right - kChipWidth;
            const double y = centerY - kChipHeight * 0.5;
            ctx.save();
            ctx.fill_rect(BLRect(x, y, kChipWidth, kChipHeight), BLRgba32(0xFFBBBBBBu));
            ctx.fill_rect(BLRect(x, y, kChipWidth * 0.5, kChipHeight * 0.5), BLRgba32(0xFF777777u));
            ctx.fill_rect(BLRect(x + kChipWidth * 0.5, y + kChipHeight * 0.5, kChipWidth * 0.5, kChipHeight * 0.5), BLRgba32(0xFF777777u));
            ctx.fill_rect(BLRect(x, y, kChipWidth, kChipHeight), BLRgba32(Theme::argb(row->chipColor, std::uint32_t(std::lround(row->chipAlpha * 255.0)))));
            ctx.set_stroke_style(BLRgba32(Theme::argb(theme.border)));
            ctx.set_stroke_width(1.0);
            ctx.stroke_rect(BLRect(x + 0.5, y + 0.5, kChipWidth - 1.0, kChipHeight - 1.0));
            ctx.restore();
            right = x - 6.0;
        }
        if (row->missing) {
            const double x = left + missingLeft(*row, float(width));
            Item::paintItemIcon(ctx, x, centerY, std::string("icons/missing-font.svg"), kToggleSize, 0.0f);
            right = x - 6.0;
        }
        if (!row->summary.empty()) {
            const newui::Font font = uiFont(11.0f, controlSizeOf(controller));
            if (BLFont* base = font.blFont(); base != nullptr && base->is_valid()) {
                const double x = right - textWidth(*base, row->summary);
                ctx.save();
                ctx.set_fill_style(UIColorManager::colorFor(UIColorRole::MutedText).toBLRgba32());
                newui::fillText(ctx, pixelSnappedText(ctx, BLPoint(x, baselineFor(*base, centerY))), *base, row->summary);
                ctx.restore();
                right = x - 6.0;
            }
        }
        if (row->active) {
            ctx.save();
            ctx.fill_rect(BLRect(left, top + 2.0, 3.0, height - 4.0), BLRgba32(Theme::argb(theme.highlight)));
            ctx.restore();
        }

        ctx.save();
        ctx.clip_to_rect(BLRect(left, top, (std::max)(right - left, 0.0), height));
        if (faint) {
            ctx.set_global_alpha(0.45);
        }
        TreeItem::paint(ctx, rect, path, controller);
        ctx.restore();
    }

    // ---- The controller ----

    OutlineTreeController::OutlineTreeController() {
        setDefaultItemClassName("OutlineTreeItem");
        setDefaultItemHeight(22.0f);
    }

    std::optional<std::string> OutlineTreeController::iconFor(const std::vector<std::size_t>& path) const {
        const OutlineTreeModel* model = outlineModel();
        const OutlineRow* row = model != nullptr ? model->rowAt(path) : nullptr;
        if (row == nullptr || row->icon.empty()) {
            return std::nullopt;
        }
        return row->icon;
    }

}
