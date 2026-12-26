#include "curvy/ui/timeline/animlayerlist.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/workspace/theme.h"

#include <jitnodes/graph/animLayers.h>
#include <jitnodes/graph/animation.h>
#include <newui/bundle.h>
#include <newui/keyboard_constants.h>
#include <newui/models.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 6.0f;
        constexpr float kGap = 4.0f;
        constexpr float kGripWidth = 10.0f;
        constexpr float kDotWidth = 10.0f;
        constexpr float kModeWidth = 76.0f;
        constexpr float kWeightWidth = 44.0f;
        constexpr float kSwitchWidth = 22.0f;
        constexpr float kHeadHeight = 22.0f;
        constexpr float kFootHeight = 32.0f;
        constexpr double kKeyTolerance = 1e-6;

        const char* const kModeNames[] = {"Auto", "Replace", "Add", "Subtract", "Multiply", "Divide", "Min", "Max", "Screen", "Overlay"};

        SubView* loadFragment(const char* name, const char* owner) {
            View* loaded = Bundle::instance().loadView(name);
            auto* root = dynamic_cast<SubView*>(loaded);
            if (root == nullptr) {
                if (loaded != nullptr) {
                    loaded->free();
                }
                throw std::runtime_error(std::string(owner) + ": Resources/" + name + ".newui did not load");
            }
            return root;
        }

        template <typename T>
        T* need(SubView& root, const char* name, const char* owner) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string(owner) + ": the resource has no view named \"" + name + "\"");
            }
            return found;
        }

        // The width the right-hand columns take: mode, weight, its diamond and the three switches.
        constexpr float columnsWidth() {
            return kModeWidth + kGap + kWeightWidth + 2.0f + KeyDiamond::kWidth + kGap + 3.0f * kSwitchWidth + 2.0f * 2.0f;
        }

        std::string weightText(float weight) {
            char text[16];
            std::snprintf(text, sizeof(text), "%.2f", double(weight));
            return text;
        }

        const jitnodes::Keyframe* weightKeyAt(const jitnodes::AnimLayer& layer, double time) {
            for (const jitnodes::Keyframe& key : layer.weightKeys) {
                if (std::fabs(key.time - time) < kKeyTolerance) {
                    return &key;
                }
            }
            return nullptr;
        }
    }

    // ---- AnimLayerRow ----

    AnimLayerRow::AnimLayerRow() {
        setVisible(true);
        SubView* loaded = loadFragment("animLayerRow", "AnimLayerRow");
        addChild(loaded);
        loaded->setLayout(nullptr);
        content_ = need<SubView>(*loaded, "animLayerRow", "AnimLayerRow");
        content_->setLayout(nullptr);
        grip_ = need<View>(*content_, "animLayerGrip", "AnimLayerRow");
        dot_ = need<SubView>(*content_, "animLayerDot", "AnimLayerRow");
        name_ = need<Label>(*content_, "animLayerName", "AnimLayerRow");
        mode_ = need<DropDownList>(*content_, "animLayerMode", "AnimLayerRow");
        weight_ = need<TextField>(*content_, "animLayerWeight", "AnimLayerRow");
        mute_ = need<ToolbarButton>(*content_, "animLayerMute", "AnimLayerRow");
        solo_ = need<ToolbarButton>(*content_, "animLayerSolo", "AnimLayerRow");
        lock_ = need<ToolbarButton>(*content_, "animLayerLock", "AnimLayerRow");
        View* placeholder = need<View>(*content_, "animLayerWeightKey", "AnimLayerRow");
        placeholder->free();
        weightKey_ = new KeyDiamond();
        weightKey_->setName("animLayerWeightKey");
        content_->addChild(weightKey_);

        auto* model = new StringListModel();
        for (const char* name : kModeNames) {
            model->addItem(name);
        }
        mode_->setModel(model);
        const std::pair<ToolbarButton*, const char*> switches[] = {{mute_, "M"}, {solo_, "S"}, {lock_, "L"}};
        for (const auto& [button, text] : switches) {
            button->setText(text);
            button->setToggleButton(true);
        }
        weight_->caret().setColor(Theme::current().textColor());

        connect(onSizeChanged, [this, loaded](View&, const Size& size) {
            loaded->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            const float h = size.height;
            float x = kPad;
            grip_->setBounds(Rect(x, 0.0f, kGripWidth, h));
            x += kGripWidth + kGap;
            dot_->setBounds(Rect(x, (h - kDotWidth) * 0.5f, kDotWidth, kDotWidth));
            x += kDotWidth + kGap;
            float right = size.width - kPad;
            const auto place = [&](View* view, float width) {
                right -= width;
                const float height = (std::min)(h - 4.0f, (std::max)(view->desiredSize().height, 18.0f));
                view->setBounds(Rect(right, (h - height) * 0.5f, width, height));
            };
            place(lock_, kSwitchWidth);
            right -= 2.0f;
            place(solo_, kSwitchWidth);
            right -= 2.0f;
            place(mute_, kSwitchWidth);
            right -= kGap;
            weightKey_->setBounds(Rect(right - KeyDiamond::kWidth, 0.0f, KeyDiamond::kWidth, h));
            right -= KeyDiamond::kWidth + 2.0f;
            place(weight_, kWeightWidth);
            right -= kGap;
            place(mode_, kModeWidth);
            right -= kGap;
            name_->setBounds(Rect(x, 0.0f, (std::max)(20.0f, (layer_ == 0 ? size.width - kPad : right) - x), h));
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void AnimLayerRow::show(const GraphDocument& document, std::uint32_t layer, bool active, const std::string& prefix) {
        layer_ = layer;
        active_ = active;
        colour_ = document.animLayerColour(layer);
        const jitnodes::AnimLayer* row = layer != 0 ? document.findAnimLayer(layer) : nullptr;
        const std::string title = document.animLayerName(layer);
        setName(prefix + "animLayerRow_" + title);
        const std::pair<View*, const char*> parts[] = {{name_, "animLayerName_"}, {mode_, "animLayerMode_"}, {weight_, "animLayerWeight_"},
                                                       {weightKey_, "animLayerWeightKey_"}, {mute_, "animLayerMute_"}, {solo_, "animLayerSolo_"},
                                                       {lock_, "animLayerLock_"}, {grip_, "animLayerGrip_"}};
        for (const auto& [view, name] : parts) {
            view->setName(prefix + name + title);
        }
        name_->setText(document.animLayerName(layer));
        name_->setTextRole(row == nullptr || row->muted ? "MutedText" : "ControlText");
        const bool layered = row != nullptr;
        for (View* view : std::initializer_list<View*>{grip_, mode_, weight_, weightKey_, mute_, solo_, lock_}) {
            view->setVisible(layered);
        }
        if (layered) {
            mode_->setSelectedIndex(static_cast<std::size_t>(row->mode));
            if (!weight_->isFocused()) {
                weight_->setText(utf8ToUtf16(weightText(jitnodes::animLayerWeightAt(*row, document.time()))));
            }
            weightKey_->setState(row->weightKeys.empty() ? KeyState::NotKeyed
                                                         : (weightKeyAt(*row, document.time()) != nullptr ? KeyState::OnKey : KeyState::Between));
            mute_->setChecked(row->muted);
            solo_->setChecked(row->solo);
            lock_->setChecked(row->locked);
        }
        style().markDirty();
    }

    void AnimLayerRow::setDropAbove(bool above) {
        if (above != dropAbove_) {
            dropAbove_ = above;
            style().markDirty();
        }
    }

    void AnimLayerRow::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        if (active_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(colour_, 40)));
            ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
            ctx.set_fill_style(BLRgba32(Theme::argb(colour_)));
            ctx.fill_rect(BLRect(client.left(), client.top(), 3.0, client.height()));
        }
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.border, 120)));
        ctx.fill_rect(BLRect(client.left(), client.top() + client.height() - 1.0, client.width(), 1.0));
        if (dropAbove_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent)));
            ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), 2.0));
        }
        const Rect dot = dot_->bounds();
        ctx.set_fill_style(BLRgba32(Theme::argb(colour_)));
        ctx.fill_circle(BLCircle(double(dot.left()) + double(dot.width()) * 0.5, double(dot.top()) + double(dot.height()) * 0.5, double(dot.width()) * 0.5));
        if (layer_ != 0) {
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.textMuted, 150)));
            const Rect grip = grip_->bounds();
            for (int column = 0; column < 2; ++column) {
                for (int dotRow = 0; dotRow < 3; ++dotRow) {
                    ctx.fill_circle(BLCircle(double(grip.left()) + 3.0 + 4.0 * column, double(grip.top()) + double(grip.height()) * 0.5 - 4.0 + 4.0 * dotRow, 1.0));
                }
            }
        }
        ctx.restore();
    }

    // ---- AnimLayerList ----

    AnimLayerList::AnimLayerList(SketchDocument& document, const std::string& prefix) : document_(document), prefix_(prefix) {
        setVisible(true);
        root_ = loadFragment("animLayerList", "AnimLayerList");
        addChild(root_);
        root_->setLayout(nullptr);
        head_ = need<View>(*root_, "animLayersHead", "AnimLayerList");
        rowsBox_ = need<SubView>(*root_, "animLayerRows", "AnimLayerList");
        foot_ = need<View>(*root_, "animLayersFoot", "AnimLayerList");
        rowsBox_->setLayout(nullptr);
        for (SubView* child : std::vector<SubView*>(rowsBox_->childViews())) {   // the mockup's sample rows
            child->free();
        }
        const std::pair<const char*, const char*> buttons[] = {{"animLayersAdd", "layers.add"}, {"animLayersRemove", "layers.remove"},
                                                               {"animLayersMerge", "layers.mergeDown"}};
        for (const auto& [name, command] : buttons) {
            auto* button = need<Control>(*root_, name, "AnimLayerList");
            const std::string id = command;
            connect(button->onClick, [this, id](Control&) {
                onCommand(*this, id);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        auto* more = need<Control>(*root_, "animLayersMore", "AnimLayerList");
        connect(more->onClick, [this, more](Control&) {
            onMenuRequested(*this, more->localToScreen(Point(0.0f, more->bounds().height())));
            return SyncReturn(SyncReturn::Handled);
        });

        if (!prefix_.empty()) {
            for (const char* name : {"animLayersAdd", "animLayersRemove", "animLayersMerge", "animLayersMore"}) {
                need<View>(*root_, name, "AnimLayerList")->setName(prefix_ + name);
            }
        }
        renameField_ = new TextField();
        renameField_->setName(prefix_ + "animLayerRename");
        renameField_->setVisible(false);
        renameField_->setTextRole("ControlText");
        renameField_->caret().setColor(Theme::current().textColor());
        addChild(renameField_);
        connect(renameField_->onReturnPressed, [this](TextField&) {
            endRename(true);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(renameField_->onKeyDown, [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            if (vk == vkEscape) {
                endRename(false);
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(renameField_->onLostFocus, [this](View&) {
            endRename(false);
            return SyncReturn(SyncReturn::Ignored);
        });

        connect(onSizeChanged, [this](View&, const Size&) {
            layoutRows();
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    std::vector<std::uint32_t> AnimLayerList::shownOrder() const {
        std::vector<std::uint32_t> order;
        const std::vector<jitnodes::AnimLayer>& table = document_.animLayers();
        for (auto it = table.rbegin(); it != table.rend(); ++it) {
            order.push_back(it->id);
        }
        order.push_back(0);
        return order;
    }

    void AnimLayerList::refresh() {
        const std::vector<std::uint32_t> order = shownOrder();
        if (order != order_) {
            if (renaming_) {
                endRename(false);
            }
            for (AnimLayerRow* row : rows_) {
                row->free();
            }
            rows_.clear();
            for (std::size_t i = 0; i < order.size(); ++i) {
                auto* row = new AnimLayerRow();
                rowsBox_->addChild(row);
                rows_.push_back(row);
                wire(*row);
            }
            order_ = order;
        }
        updating_ = true;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->show(document_, order_[i], order_[i] == document_.activeAnimLayer(), prefix_);
        }
        updating_ = false;
        layoutRows();
    }

    float AnimLayerList::preferredHeight() const {
        return kHeadHeight + AnimLayerRow::kHeight * float(rows_.size()) + kFootHeight;
    }

    AnimLayerRow* AnimLayerList::rowOf(std::uint32_t layer) const {
        for (AnimLayerRow* row : rows_) {
            if (row->layer() == layer) {
                return row;
            }
        }
        return nullptr;
    }

    void AnimLayerList::layoutRows() {
        const Rect own = bounds();
        const float width = own.width();
        root_->setBounds(Rect(0.0f, 0.0f, width, (std::max)(own.height(), preferredHeight())));
        head_->setBounds(Rect(0.0f, 0.0f, width, kHeadHeight));
        if (auto* head = dynamic_cast<SubView*>(head_)) {
            head->setLayout(nullptr);
            const std::vector<SubView*>& labels = head->childViews();
            if (labels.size() == 4) {
                float right = width - kPad;
                const float switches = 3.0f * kSwitchWidth + 4.0f;
                labels[3]->setBounds(Rect(right - switches, 0.0f, switches, kHeadHeight));
                right -= switches + kGap + KeyDiamond::kWidth + 2.0f;
                labels[2]->setBounds(Rect(right - kWeightWidth, 0.0f, kWeightWidth + KeyDiamond::kWidth, kHeadHeight));
                right -= kWeightWidth + kGap;
                labels[1]->setBounds(Rect(right - kModeWidth, 0.0f, kModeWidth, kHeadHeight));
                labels[0]->setBounds(Rect(kPad, 0.0f, (std::max)(20.0f, right - kModeWidth - kGap - kPad), kHeadHeight));
            }
        }
        const float rowsHeight = AnimLayerRow::kHeight * float(rows_.size());
        rowsBox_->setBounds(Rect(0.0f, kHeadHeight, width, rowsHeight));
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->setBounds(Rect(0.0f, AnimLayerRow::kHeight * float(i), width, AnimLayerRow::kHeight));
        }
        foot_->setBounds(Rect(0.0f, kHeadHeight + rowsHeight, width, kFootHeight));
        if (auto* foot = dynamic_cast<SubView*>(foot_)) {
            foot->setLayout(nullptr);
            float left = kPad;
            float right = width - kPad;
            for (SubView* child : foot->childViews()) {
                auto* control = dynamic_cast<Control*>(child);
                if (control == nullptr) {
                    continue;
                }
                const std::string& name = child->name();
                const float height = (std::max)(child->desiredSize().height, 20.0f);
                const float top = (kFootHeight - height) * 0.5f;
                if (name == "animLayersMore") {
                    child->setBounds(Rect(right - 28.0f, top, 28.0f, height));
                    right -= 28.0f + kGap;
                } else if (name == "animLayersMerge") {
                    child->setBounds(Rect(right - 84.0f, top, 84.0f, height));
                    right -= 84.0f + kGap;
                } else {
                    child->setBounds(Rect(left, top, 70.0f, height));
                    left += 70.0f + kGap;
                }
            }
        }
        if (renaming_) {
            if (AnimLayerRow* row = rowOf(*renaming_)) {
                const Rect name = row->name().mapTo(*this, Rect(0.0f, 0.0f, row->name().bounds().width(), row->name().bounds().height()));
                renameField_->setBounds(Rect(name.left(), name.top() + 3.0f, name.width(), name.height() - 6.0f));
            }
        }
        style().markDirty();
    }

    void AnimLayerList::wire(AnimLayerRow& row) {
        AnimLayerRow* target = &row;
        const auto press = [this, target](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) != 0) {
                chooseLayer(target->layer());
            }
            return SyncReturn(SyncReturn::Handled);
        };
        connect(row.onMouseDown, press);
        connect(row.name().onMouseDown, press);
        connect(row.name().onMouseDblClick, [this, target](View&, const Point&, std::uint32_t, std::uint32_t) {
            beginRename(target->layer());
            return SyncReturn(SyncReturn::Handled);
        });
        connect(row.mode().onSelectionChanged, [this, target](DropDownList& list) {
            if (!updating_ && list.selectedIndex()) {
                setMode(target->layer(), static_cast<jitnodes::AnimLayerMode>(*list.selectedIndex()));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(row.weight().onReturnPressed, [this, target](TextField& field) {
            typeWeight(target->layer(), utf16ToUtf8(field.text()));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(row.weightKey().onClicked, [this, target](KeyDiamond&) {
            toggleWeightKey(target->layer());
            return SyncReturn(SyncReturn::Handled);
        });
        const std::pair<ToolbarButton*, int> switches[] = {{&row.mute(), 0}, {&row.solo(), 1}, {&row.lock(), 2}};
        for (const auto& [button, which] : switches) {
            const int kind = which;
            connect(button->onClick, [this, target, kind](Control&) {
                if (!updating_) {
                    if (kind == 0) {
                        toggleMute(target->layer());
                    } else if (kind == 1) {
                        toggleSolo(target->layer());
                    } else {
                        toggleLock(target->layer());
                    }
                }
                return SyncReturn(SyncReturn::Handled);
            });
        }
        // A grip drag: the drop line follows the pointer; the release moves the layer.
        View& grip = row.grip();
        connect(grip.onMouseDown, [this, target](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) != 0 && target->layer() != 0) {
                dragging_ = target->layer();
                showDrop(std::nullopt);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(grip.onMouseMove, [this, &grip](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (dragging_) {
                showDrop(indexAt(grip.mapTo(*this, pt).y));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(grip.onMouseUp, [this, &grip](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (dragging_) {
                const std::uint32_t layer = *dragging_;
                const std::size_t index = indexAt(grip.mapTo(*this, pt).y);
                dragging_.reset();
                showDrop(std::nullopt);
                const auto from = std::find(order_.begin(), order_.end(), layer);
                const std::size_t was = static_cast<std::size_t>(from - order_.begin());
                if (index != was && index != was + 1) {
                    moveTo(layer, index > was ? index - 1 : index);
                }
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    // The gap between rows nearest to `y` (this view's coordinates): 0 above the top row, up to the place above the Base.
    std::size_t AnimLayerList::indexAt(float y) const {
        const float inRows = y - kHeadHeight;
        const std::size_t layers = rows_.empty() ? 0 : rows_.size() - 1;
        const long gap = std::lround(inRows / AnimLayerRow::kHeight);
        return static_cast<std::size_t>(std::clamp<long>(gap, 0, long(layers)));
    }

    void AnimLayerList::showDrop(std::optional<std::size_t> index) {
        dropIndex_ = index;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->setDropAbove(index && *index == i);
        }
    }

    bool AnimLayerList::attempt(const std::function<void()>& edit) {
        try {
            edit();
        } catch (const std::exception& problem) {
            onMessage(*this, problem.what());
            refresh();
            return false;
        }
        refresh();
        return true;
    }

    bool AnimLayerList::chooseLayer(std::uint32_t layer) {
        if (layer == document_.activeAnimLayer()) {
            onChosen(*this);
            return true;
        }
        const bool done = attempt([&] { document_.setActiveAnimLayer(layer); });
        if (done) {
            onMessage(*this, layer == 0 ? std::string("Keys and edits go to the Base")
                                        : "Keying layer " + document_.animLayerName(layer) + ": keys, and edits of parameters animated on it, go to it");
            onChosen(*this);
        }
        return done;
    }

    bool AnimLayerList::setMode(std::uint32_t layer, jitnodes::AnimLayerMode mode) {
        return attempt([&] { document_.setAnimLayerMode(layer, mode); });
    }

    bool AnimLayerList::typeWeight(std::uint32_t layer, const std::string& text) {
        char* end = nullptr;
        const double value = std::strtod(text.c_str(), &end);
        if (end == text.c_str()) {
            onMessage(*this, "'" + text + "' is not a weight: type a number from 0 to 1");
            refresh();
            return false;
        }
        return attempt([&] { document_.setAnimLayerWeight(layer, float(value)); });
    }

    bool AnimLayerList::toggleWeightKey(std::uint32_t layer) {
        const jitnodes::AnimLayer* row = document_.findAnimLayer(layer);
        if (row == nullptr) {
            return false;
        }
        const double time = document_.time();
        if (weightKeyAt(*row, time) != nullptr) {
            std::vector<jitnodes::Keyframe> keys = row->weightKeys;
            keys.erase(std::remove_if(keys.begin(), keys.end(), [time](const jitnodes::Keyframe& key) { return std::fabs(key.time - time) < kKeyTolerance; }),
                       keys.end());
            return attempt([&] { document_.setAnimLayerWeightKeys(layer, std::move(keys)); });
        }
        const float weight = jitnodes::animLayerWeightAt(*row, time);
        return attempt([&] { document_.keyAnimLayerWeight(layer, weight); });
    }

    bool AnimLayerList::toggleMute(std::uint32_t layer) {
        const jitnodes::AnimLayer* row = document_.findAnimLayer(layer);
        return row != nullptr && attempt([&, on = !row->muted] { document_.setAnimLayerMuted(layer, on); });
    }

    bool AnimLayerList::toggleSolo(std::uint32_t layer) {
        const jitnodes::AnimLayer* row = document_.findAnimLayer(layer);
        return row != nullptr && attempt([&, on = !row->solo] { document_.setAnimLayerSolo(layer, on); });
    }

    bool AnimLayerList::toggleLock(std::uint32_t layer) {
        const jitnodes::AnimLayer* row = document_.findAnimLayer(layer);
        return row != nullptr && attempt([&, on = !row->locked] { document_.setAnimLayerLocked(layer, on); });
    }

    bool AnimLayerList::moveTo(std::uint32_t layer, std::size_t index) {
        const std::size_t count = document_.animLayers().size();
        if (layer == 0 || count == 0) {
            return false;
        }
        const int tableIndex = int(count) - 1 - int((std::min)(index, count - 1));
        return attempt([&] { document_.moveAnimLayer(layer, tableIndex); });
    }

    bool AnimLayerList::beginRename(std::uint32_t layer) {
        AnimLayerRow* row = rowOf(layer);
        if (layer == 0 || row == nullptr) {
            return false;
        }
        renaming_ = layer;
        renameField_->setText(utf8ToUtf16(document_.animLayerName(layer)));
        renameField_->setVisible(true);
        layoutRows();
        if (RootView* root = rootView()) {
            root->setFocusedSubView(renameField_);
        }
        renameField_->selectAll();
        return true;
    }

    bool AnimLayerList::rename(std::uint32_t layer, const std::string& name) {
        if (name == document_.animLayerName(layer)) {
            return true;
        }
        return attempt([&] { document_.renameAnimLayer(layer, name); });
    }

    std::optional<std::uint32_t> AnimLayerList::renaming() const {
        return renaming_;
    }

    void AnimLayerList::endRename(bool keep) {
        if (!renaming_) {
            return;
        }
        const std::uint32_t layer = *renaming_;
        renaming_.reset();
        renameField_->setVisible(false);
        if (keep) {
            rename(layer, utf16ToUtf8(renameField_->text()));
        }
    }

}
