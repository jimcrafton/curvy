#include "curvy/ui/panels/effectspanel.h"

#include "curvy/document/effectnodes.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPad = 6.0f;
        constexpr float kGripWidth = 14.0f;
        constexpr float kTickSize = 18.0f;
        constexpr float kButton = 22.0f;
        constexpr float kEnd = 22.0f;
        constexpr float kNote = 36.0f;
        constexpr float kAddWidth = 70.0f;
        constexpr float kAddHeight = 24.0f;
        constexpr float kMostHeight = 320.0f;

        SubView* loadFragment(const char* name) {
            View* loaded = Bundle::instance().loadView(name);
            auto* root = dynamic_cast<SubView*>(loaded);
            if (root == nullptr) {
                if (loaded != nullptr) {
                    loaded->free();
                }
                throw std::runtime_error(std::string("Resources/") + name + ".newui did not load");
            }
            return root;
        }

        template <typename T>
        T* need(SubView& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("the Effects panel has no view named \"") + name + "\"");
            }
            return found;
        }

    }

    // ---- EffectRow ----

    EffectRow::EffectRow(std::size_t index) {
        setVisible(true);
        SubView* loaded = loadFragment("effectRow");
        addChild(loaded);
        loaded->setLayout(nullptr);
        loaded->style().backgroundFill().setKind(gfx::PaintKind::None);   // paint() draws below it
        auto* box = need<SubView>(*loaded, "effectRowBox");
        box->setLayout(nullptr);
        grip_ = need<View>(*box, "effectGrip");
        tick_ = need<Toggle>(*box, "effectTick");
        name_ = need<Label>(*box, "effectName");
        summary_ = need<Label>(*box, "effectSummary");
        remove_ = need<ToolbarButton>(*box, "effectRemove");
        remove_->setIcon("icons/panel-close.svg");
        remove_->setIconSize(14.0f);
        summary_->setTextRole("MutedText");
        const std::string number = std::to_string(index);
        setName("effectRow" + number);
        for (View* part : std::initializer_list<View*>{grip_, tick_, name_, summary_, remove_}) {
            part->setName(part->name() + number);
        }
        connect(onSizeChanged, [this, loaded, box](View&, const Size& size) {
            const Rect whole(0.0f, 0.0f, size.width, size.height);
            loaded->setBounds(whole);
            box->setBounds(whole);
            float x = kPad;
            grip_->setBounds(Rect(x, 0.0f, kGripWidth, size.height));
            x += kGripWidth + 4.0f;
            tick_->setBounds(Rect(x, (size.height - kTickSize) * 0.5f, kTickSize, kTickSize));
            x += kTickSize + kPad;
            const float right = size.width - kPad - kButton;
            remove_->setBounds(Rect(right, (size.height - kButton) * 0.5f, kButton, kButton));
            const float width = (std::max)(20.0f, right - kPad - x);
            name_->setBounds(Rect(x, 3.0f, width, 17.0f));
            summary_->setBounds(Rect(x, 20.0f, width, 16.0f));
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void EffectRow::show(SketchDocument& document, const NodeRef& effect, bool selected) {
        effect_ = effect;
        selected_ = selected;
        const jitnodes::Node& node = document.node(effect);
        name_->setText(objectLabel(node));
        name_->setTextRole(node.bypassed() ? "MutedText" : "ControlText");
        summary_->setText(node.bypassed() ? "off" : effectSummary(document.networkOf(effect.scope), effect.id));
        tick_->setChecked(!node.bypassed());
        style().markDirty();
    }

    void EffectRow::setDrop(std::optional<int> side) {
        if (side != drop_) {
            drop_ = side;
            style().markDirty();
        }
    }

    void EffectRow::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        const double left = client.left(), top = client.top(), width = client.width(), height = client.height();
        ctx.save();
        if (selected_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent, 40)));
            ctx.fill_rect(BLRect(left, top, width, height));
        }
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent, tick_->isChecked() ? 255u : 70u)));
        ctx.fill_rect(BLRect(left, top, 2.0, height));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.border, 120)));
        ctx.fill_rect(BLRect(left, top + height - 1.0, width, 1.0));
        if (drop_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent)));
            ctx.fill_rect(BLRect(left, *drop_ == 0 ? top : top + height - 2.0, width, 2.0));
        }
        ctx.restore();
    }

    // ---- EffectsPanel ----

    EffectsPanel::EffectsPanel(SketchDocument& document, SelectionModel& selection)
        : Panel("effects", "Effects"), document_(document), selection_(selection) {
        content_ = loadFragment("effectsPanel");
        body().addChild(content_);
        box_ = need<SubView>(*content_, "effectsBox");
        from_ = need<Label>(*box_, "effectsFrom");
        rowsBox_ = need<SubView>(*box_, "effectRows");
        note_ = need<Label>(*box_, "effectsNote");
        to_ = need<Label>(*box_, "effectsTo");
        add_ = need<Button>(*box_, "effectsAdd");
        for (SubView* each : {content_, box_, rowsBox_}) {
            each->setLayout(nullptr);
        }
        for (Label* each : {from_, note_, to_}) {
            each->setTextRole("MutedText");
        }
        connect(add_->onClick, [this](Control&) {
            onAddRequested(*this, add_->localToScreen(Point(0.0f, add_->bounds().height())));
            return SyncReturn::Handled;
        });
        connect(document_.onGraphChanged, [this](GraphDocument&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(document_.onTimeMoved, [this](GraphDocument&) {
            if (!shown_.empty()) {
                refresh();
            }
            return SyncReturn::Ignored;
        });
        connect(selection_.onChanged, [this](Model&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(onCollapsedChanged, [this](Panel&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(body().onSizeChanged, [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        });
        refresh();
    }

    void EffectsPanel::refresh() {
        if (collapsed() || document_.isLocked() || updating_) {
            return;
        }
        updating_ = true;
        shown_ = document_.imageEffects();
        while (rows_.size() < shown_.size()) {
            auto* row = new EffectRow(rows_.size());
            rowsBox_->addChild(row);
            rows_.push_back(row);
            wire(*row, rows_.size() - 1);
        }
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->setVisible(i < shown_.size());
            if (i < shown_.size()) {
                rows_[i]->show(document_, shown_[i], selection_.contains(shown_[i]));
            }
        }
        std::string note;
        if (!document_.imageDisplay().valid() && !document_.graphIsEmpty()) {
            note = "There is no render node, so there is no picture.";
        } else if (!document_.imageEffectsJoined() && !document_.graphIsEmpty()) {
            note = "The wires do not lead from the render node to the image display node: the picture is shown as it is drawn.";
        } else if (shown_.empty()) {
            note = "No effects: the picture is shown as it is drawn.";
        }
        note_->setText(note);
        note_->setVisible(!note.empty());
        add_->setEnabled(document_.imageEffectsJoined() || document_.graphIsEmpty());
        updating_ = false;
        layoutParts();
    }

    void EffectsPanel::setEffectsShown(bool shown) {
        effectsShown_ = shown;
        to_->setText(effectsShown_ ? "Output: Camera view, Preview, renders" : "Output: Preview, renders (off in Camera view)");
    }

    void EffectsPanel::layoutParts() {
        const float width = body().bounds().width();
        const float rowsHeight = EffectRow::kHeight * float(shown_.size());
        const float noteHeight = note_->isVisible() ? kNote : 0.0f;
        const float height = kEnd + rowsHeight + noteHeight + kEnd + kAddHeight + 2.0f * kPad;
        content_->setBounds(Rect(0.0f, 0.0f, width, height));
        box_->setBounds(Rect(0.0f, 0.0f, width, height));
        const float inner = (std::max)(20.0f, width - 2.0f * kPad);
        float y = 0.0f;
        from_->setBounds(Rect(kPad, y, inner, kEnd));
        y += kEnd;
        rowsBox_->setBounds(Rect(0.0f, y, width, rowsHeight));
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            rows_[i]->setBounds(Rect(0.0f, EffectRow::kHeight * float(i), width, EffectRow::kHeight));
        }
        y += rowsHeight;
        note_->setBounds(Rect(kPad, y, inner, noteHeight));
        y += noteHeight;
        to_->setBounds(Rect(kPad, y, inner, kEnd));
        y += kEnd + kPad;
        add_->setBounds(Rect(kPad, y, kAddWidth, kAddHeight));
        body().setContentSize(Size(width, height));
        setPreferredBodyHeight((std::min)(kMostHeight, height));
        content_->style().markDirty();
    }

    std::size_t EffectsPanel::gapAt(float y) const {
        return std::size_t(std::clamp<long>(std::lround(y / EffectRow::kHeight), 0, long(shown_.size())));
    }

    void EffectsPanel::showDrop(std::optional<std::size_t> gap) {
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            std::optional<int> side;
            if (gap && *gap == i) {
                side = 0;
            } else if (gap && *gap == shown_.size() && i + 1 == shown_.size()) {
                side = 1;
            }
            rows_[i]->setDrop(side);
        }
    }

    void EffectsPanel::wire(EffectRow& row, std::size_t index) {
        const auto press = [this, index](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) != 0) {
                pick(index);
            }
            return SyncReturn(SyncReturn::Handled);
        };
        connect(row.onMouseDown, press);
        connect(row.name().onMouseDown, press);
        connect(row.summary().onMouseDown, press);
        connect(row.tick().onCheckedChanged, [this, index](Toggle& tick) {
            if (!updating_) {
                setEffectOn(index, tick.isChecked());
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(row.remove().onClick, [this, index](Control&) {
            removeEffect(index);
            return SyncReturn(SyncReturn::Handled);
        });
        View* grip = &row.grip();
        connect(grip->onMouseDown, [this, index](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) != 0) {
                dragging_ = index;
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(grip->onMouseMove, [this, grip](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (dragging_) {
                showDrop(gapAt(grip->mapTo(*rowsBox_, pt).y));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(grip->onMouseUp, [this, grip](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (dragging_) {
                const std::size_t from = *dragging_;
                const std::size_t gap = gapAt(grip->mapTo(*rowsBox_, pt).y);
                dragging_.reset();
                showDrop(std::nullopt);
                if (gap != from && gap != from + 1) {
                    moveEffect(from, gap > from ? gap - 1 : gap);
                }
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    bool EffectsPanel::attempt(const std::function<void()>& edit) {
        bool done = true;
        try {
            edit();
        } catch (const std::exception& problem) {
            onMessage(*this, problem.what());
            done = false;
        }
        refresh();
        return done;
    }

    bool EffectsPanel::addEffect(const std::string& type) {
        return attempt([&] {
            const NodeRef made = document_.addImageEffect(type);
            selection_.set(made);
            onMessage(*this, "Added " + objectLabel(document_.node(made)) + ": its settings are in the Node panel");
        });
    }

    bool EffectsPanel::removeEffect(std::size_t index) {
        if (index >= shown_.size()) {
            return false;
        }
        return attempt([&, effect = shown_[index]] {
            const std::string name = objectLabel(document_.node(effect));
            document_.removeImageEffect(effect);
            onMessage(*this, "Removed " + name);
        });
    }

    bool EffectsPanel::moveEffect(std::size_t from, std::size_t to) {
        if (from >= shown_.size()) {
            return false;
        }
        return attempt([&, effect = shown_[from]] { document_.moveImageEffect(effect, to); });
    }

    bool EffectsPanel::setEffectOn(std::size_t index, bool on) {
        if (index >= shown_.size()) {
            return false;
        }
        return attempt([&, effect = shown_[index]] { document_.setNodeBypassed(effect, !on); });
    }

    void EffectsPanel::pick(std::size_t index) {
        if (index < shown_.size()) {
            selection_.set(shown_[index]);
        }
    }

}
