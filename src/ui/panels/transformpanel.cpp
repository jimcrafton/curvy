#include "curvy/ui/panels/transformpanel.h"

#include <jitnodes/graph/network.h>

#include "curvy/base/utf8.h"
#include "curvy/ui/widgets/referencemenu.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/mouse_constants.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 10.0f;
        constexpr float kLine = 26.0f;
        constexpr float kLabelWidth = 80.0f;

        struct Param {
            const char* name;
            const char* caption;
            double unit;
            Quantity quantity;
        };
        const Param kParams[] = {{"tx", "Move X", 1.0, Quantity::Length}, {"ty", "Move Y", 1.0, Quantity::Length}, {"rot", "Rotate", 1.0, Quantity::Angle},
                                 {"sx", "Scale X", 0.01, Quantity::None}, {"sy", "Scale Y", 0.01, Quantity::None}, {"skew", "Skew", 1.0, Quantity::Angle},
                                 {"px", "Pivot X", 1.0, Quantity::Length}, {"py", "Pivot Y", 1.0, Quantity::Length}};

        Quantity quantityOf(const std::string& param) {
            for (const Param& p : kParams) {
                if (param == p.name) {
                    return p.quantity;
                }
            }
            return Quantity::None;
        }
    }

    std::string TransformPanel::numberText(const std::string& param, double stored) const {
        char text[48];
        std::snprintf(text, sizeof(text), "%g", units::toDisplay(stored, quantityOf(param), document_.units(), double(document_.ppi())));
        return text;
    }

    TransformPanel::TransformPanel(SketchDocument& document, SelectionModel& selection) : Panel("transform", "Transform"), document_(document), selection_(selection) {
        tabs_ = new TabControl();
        tabs_->setName("transformTabs");
        body().addChild(tabs_);
        buildPage(Part::Object, "Object");
        buildPage(Part::Local, "Local");
        tabs_->onTabChanged += [this](TabControl&, std::size_t) {
            layoutParts();   // a page gets its size as it is shown, after the panel last laid out
            return SyncReturn::Handled;
        };
        body().onSizeChanged += [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        };
        // The tab strip, then a note, the Add button's line, the offset's line and its two lines of buttons, and the eight rows: what a page
        // needs to show everything without scrolling.
        setPreferredBodyHeight(Panel::kTabStripHeight + 2.0f * kPad + (5.0f + float(sizeof(kParams) / sizeof(kParams[0]))) * kLine);
        refresh();
    }

    void TransformPanel::buildPage(Part part, const char* title) {
        Page& page = pages_[index(part)];
        page.tab = new TabPage();
        page.tab->setTitle(title);
        tabs_->addTab(title, page.tab);
        const Theme& theme = Theme::current();
        page.scroll = new ScrollView();
        page.tab->addChild(page.scroll);

        page.note = new Label();
        page.note->setTextAlignment(TextAlignment::Left);
        page.note->setTextColor(BLRgba32(Theme::argb(theme.textMuted)));
        page.scroll->addChild(page.note);

        if (part == Part::Local) {
            page.add = new Button();
            page.add->setName("addLocalTransform");
            page.add->setText("Add local transform");
            page.add->onClick += [this](Control&) {
                addLocalTransform();
                return SyncReturn::Handled;
            };
            page.scroll->addChild(page.add);
        }

        const std::string prefix = part == Part::Object ? "objectOffset_" : "localOffset_";
        page.offset = new Label();
        page.offset->setName(prefix + "text");
        page.offset->setTextAlignment(TextAlignment::Left);
        page.scroll->addChild(page.offset);
        const auto addButton = [&](std::vector<Button*>& into, const char* what, const char* text) {
            Button* button = new Button();
            button->setName(prefix + what);
            button->setText(text);
            const std::string action = what;
            connect(button->onClick, [this, part, action](Control&) {
                offsetAction(part, action);
                return SyncReturn::Handled;
            });
            page.scroll->addChild(button);
            into.push_back(button);
        };
        addButton(page.zero, "all", "Zero");
        addButton(page.zero, "move", "Move");
        addButton(page.zero, "rotate", "Rotate");
        addButton(page.zero, "scale", "Scale");
        addButton(page.offsetButtons, "extract", "Extract");
        addButton(page.offsetButtons, "reset", "Reset");

        for (const Param& param : kParams) {
            Row row;
            row.param = param.name;
            const std::size_t at = page.rows.size();
            row.key = new KeyDiamond();
            row.key->setName(std::string(part == Part::Object ? "objectXformKey_" : "localXformKey_") + param.name);
            row.key->onClicked += [this, part, at](KeyDiamond&) {
                toggleKey(part, at);
                return SyncReturn::Handled;
            };
            page.scroll->addChild(row.key);
            row.caption = new Label();
            row.caption->setText(param.caption);
            row.caption->setTextAlignment(TextAlignment::Left);
            page.scroll->addChild(row.caption);
            row.goes = new Label();
            row.goes->setName(std::string(part == Part::Object ? "objectXformGoes_" : "localXformGoes_") + param.name);
            row.goes->setTextAlignment(TextAlignment::Left);
            row.goes->setVisible(false);
            page.scroll->addChild(row.goes);
            row.field = new TextField();
            row.field->setName(std::string(part == Part::Object ? "objectXform_" : "localXform_") + param.name);
            row.field->caret().setColor(theme.textColor());
            page.scroll->addChild(row.field);

            row.field->onReturnPressed += [this, part, at](TextField&) {
                commit(part, at);
                return SyncReturn::Handled;
            };
            const std::string name = param.name;
            connect(row.field->onGotFocus, [this, part, name](View&) {
                hasLastField_ = true;
                lastPart_ = part;
                lastParam_ = name;
                onFieldFocused(*this);
                return SyncReturn::Handled;
            });
            connect(row.field->onMouseDown, [this, part, name](View& field, const Point&, std::uint32_t buttons, std::uint32_t) {
                if ((buttons & mbmRightButton) == 0 || !pages_[index(part)].shown) {
                    return SyncReturn(SyncReturn::Ignored);
                }
                hasLastField_ = true;
                lastPart_ = part;
                lastParam_ = name;
                ReferenceMenu menu;
                menu.copy = [this, part, name] { copyReference(part, name); };
                menu.paste = [this, part, name] { pasteReference(part, name, false); };
                menu.pasteAbsolute = [this, part, name] { pasteReference(part, name, true); };
                menu.canPaste = SketchDocument::isParameterReference(clipboardText());
                showReferenceMenu(field, menu);
                return SyncReturn(SyncReturn::Handled);
            });
            row.scrubber = NumberScrubber::attach(*row.caption, param.unit, -1e9, 1e9);
            row.scrubber->onBegin += [this, part, at](NumberScrubber&, double& value) {
                Page& p = pages_[index(part)];
                if (!p.shown || !document_.hasNode(p.node)) {
                    return SyncReturn(SyncReturn::Ignored);
                }
                scrubBefore_ = document_.snapshotGraph();
                const double shown = double(document_.networkOf(p.node.scope).paramValue(p.node.id, p.rows[at].param));
                value = units::toDisplay(shown, quantityOf(p.rows[at].param), document_.units(), double(document_.ppi()));
                return SyncReturn(SyncReturn::Handled);
            };
            row.scrubber->onChange += [this, part, at](NumberScrubber&, double value) {
                Page& p = pages_[index(part)];
                if (p.shown && document_.hasNode(p.node)) {
                    const double stored = value / units::displayScale(quantityOf(p.rows[at].param), document_.units(), double(document_.ppi()));
                    document_.setGraphFloatLive(p.node, p.rows[at].param, float(stored));
                    p.rows[at].field->setText(utf8ToUtf16(numberText(p.rows[at].param, stored)));
                    onEdited(*this);
                }
                return SyncReturn::Handled;
            };
            row.scrubber->onEnd += [this, part, at](NumberScrubber&, bool changed) {
                if (changed && scrubBefore_) {
                    document_.commitGraphEdit(*scrubBefore_, std::string("Change ") + pages_[index(part)].rows[at].param);
                }
                scrubBefore_.reset();
                return SyncReturn::Handled;
            };
            page.rows.push_back(std::move(row));
        }
    }

    NodeRef TransformPanel::nodeFor(Part part) const {
        if (part == Part::Local) {
            return selection_.localTransform();
        }
        const NodeRef primary = selection_.primary();
        return primary.valid() && document_.hasNode(primary) ? transformObjectOf(document_, primary, TransformMode::Object) : NodeRef();
    }

    void TransformPanel::refresh() {
        for (Part part : {Part::Object, Part::Local}) {
            Page& page = pages_[index(part)];
            const NodeRef node = nodeFor(part);
            page.shown = node.valid() && document_.hasNode(node);
            page.node = page.shown ? node : NodeRef();
            for (Row& row : page.rows) {
                if (page.shown) {
                    row.field->setText(utf8ToUtf16(fieldText(page.node, row.param)));
                }
            }
            showKeys(page);
            const jitnodes::Matrix2D offset = page.shown ? document_.node(page.node).transformOffset() : jitnodes::Matrix2D();
            page.hasOffset = !(offset == jitnodes::Matrix2D());
            page.offset->setText(page.hasOffset ? describeOffset(offset) : std::string());
            if (page.shown) {
                const bool active = (part == Part::Object) == (selection_.transformMode() == TransformMode::Object);
                page.note->setText((part == Part::Object ? "Object transform: " : "Local transform: ") + document_.node(node).name() +
                                   (active ? " (the Select tool's mode)" : ""));
            } else if (selection_.empty()) {
                page.note->setText("Nothing selected");
            } else if (part == Part::Object) {
                page.note->setText("This shape has no object around it");
            } else {
                page.note->setText(selection_.shape().valid() ? "This shape has no local transform" : "Select a shape to give it a local transform");
            }
        }
        layoutParts();
    }

    void TransformPanel::followTime() {
        if (scrubBefore_) {
            return;
        }
        for (Page& page : pages_) {
            if (!page.shown || !document_.hasNode(page.node)) {
                continue;
            }
            for (Row& row : page.rows) {
                if (driveOf(document_, page.node, row.param) != ParamDrive::Keyed || row.field->isFocused()) {
                    continue;   // an expression's field shows its text, which the time does not change
                }
                row.field->setText(utf8ToUtf16(fieldText(page.node, row.param)));
            }
            showKeys(page);
        }
    }

    std::string TransformPanel::fieldText(const NodeRef& node, const std::string& param) {
        return paramFieldText(document_, node, param, [this, &param](double value) { return numberText(param, value); });
    }

    void TransformPanel::showKeys(Page& page) {
        bool targets = false;
        for (Row& row : page.rows) {
            if (page.shown) {
                showKeyState(*row.key, document_, page.node, row.param);
                targets = showEditTarget(*row.key, row.goes, document_, page.node, row.param) || targets;
            } else {
                row.goes->setVisible(false);
            }
            row.key->setVisible(page.shown && row.key->isVisible());
            colourParamField(*row.field, page.shown ? driveOf(document_, page.node, row.param) : ParamDrive::Plain);
        }
        if (targets != page.targets) {
            page.targets = targets;
            layoutParts();
        }
    }

    void TransformPanel::themeChanged() {
        Panel::themeChanged();
        for (Page& page : pages_) {
            showKeys(page);
        }
    }

    void TransformPanel::toggleKey(Part part, std::size_t row) {
        Page& page = pages_[index(part)];
        if (!page.shown || row >= page.rows.size() || !document_.hasNode(page.node) ||
            !keyStateOf(document_, page.node, page.rows[row].param).has_value()) {
            return;
        }
        try {
            document_.toggleGraphKey(page.node, page.rows[row].param);
            onEdited(*this);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        refresh();
    }

    KeyDiamond& TransformPanel::keyDiamond(Part part, const std::string& param) {
        for (Row& row : pages_[index(part)].rows) {
            if (param == row.param) {
                return *row.key;
            }
        }
        throw std::out_of_range("no transform parameter " + param);
    }

    void TransformPanel::layoutParts() {
        const Rect own = body().bounds();
        body().setContentSize(Size(own.width(), own.height()));
        tabs_->setBounds(Rect(0.0f, 0.0f, own.width(), own.height()));
        for (Part part : {Part::Object, Part::Local}) {
            Page& page = pages_[index(part)];
            const Rect area = page.tab->bounds();
            const float pageWidth = area.width() > 0.0f ? area.width() : own.width();
            const float pageHeight = area.height() > 0.0f ? area.height() : own.height();
            const float width = (std::max)(pageWidth - 2.0f * kPad, 60.0f);
            page.scroll->setBounds(Rect(0.0f, 0.0f, pageWidth, pageHeight));
            float y = kPad;
            page.note->setBounds(Rect(kPad, y, width, kLine));
            y += kLine;
            const bool offerAdd = page.add != nullptr && !page.shown && selection_.shape().valid();
            if (page.add != nullptr) {
                page.add->setVisible(offerAdd);
                const float addHeight = page.add->desiredSize().height;
                page.add->setBounds(Rect(kPad, y + (kLine - addHeight) * 0.5f, width, addHeight));
            }
            if (offerAdd) {
                y += kLine;
            }
            page.offset->setVisible(page.shown && page.hasOffset);
            if (page.offset->isVisible()) {
                page.offset->setBounds(Rect(kPad, y, width, kLine));
                y += kLine;
            }
            const auto buttonRow = [&](std::vector<Button*>& buttons, bool visible) {
                const float each = (width - 4.0f * float(buttons.size() - 1)) / float(buttons.size());
                float x = kPad;
                for (Button* button : buttons) {
                    button->setVisible(visible);
                    const float height = button->desiredSize().height;
                    button->setBounds(Rect(x, y + (kLine - height) * 0.5f, each, height));
                    x += each + 4.0f;
                }
                if (visible) {
                    y += kLine;
                }
            };
            buttonRow(page.zero, page.shown);
            buttonRow(page.offsetButtons, page.shown && page.hasOffset);
            constexpr float keyWidth = KeyDiamond::kWidth + 2.0f;
            const float goesWidth = page.targets ? kEditTargetWidth + 4.0f : 0.0f;
            for (Row& row : page.rows) {
                row.caption->setVisible(page.shown);
                row.field->setVisible(page.shown);
                row.key->setBounds(Rect(kPad, y, KeyDiamond::kWidth, kLine - 4.0f));
                row.caption->setBounds(Rect(kPad + keyWidth, y, kLabelWidth, kLine));
                const float fieldWidth = (std::max)(width - keyWidth - kLabelWidth - goesWidth, 40.0f);
                row.field->setBounds(Rect(kPad + keyWidth + kLabelWidth, y, fieldWidth, kLine - 4.0f));
                row.goes->setBounds(Rect(kPad + keyWidth + kLabelWidth + fieldWidth + 4.0f, y, kEditTargetWidth, kLine));
                y += kLine;
            }
            page.contentHeight = y + kPad;
            page.scroll->setContentSize(Size(pageWidth, (std::max)(page.contentHeight, pageHeight)));
        }
    }

    bool TransformPanel::scrollHasSize(Part part) const {
        const Rect box = pages_[index(part)].scroll->bounds();
        return box.width() > 0.0f && box.height() > 0.0f;
    }

    void TransformPanel::commit(Part part, std::size_t row) {
        Page& page = pages_[index(part)];
        if (!page.shown || row >= page.rows.size() || !document_.hasNode(page.node)) {
            return;
        }
        const std::string param = page.rows[row].param;
        const std::string text = utf16ToUtf8(page.rows[row].field->text());
        if (text == fieldText(page.node, param)) {
            refresh();   // unchanged text: parsing it back would round the stored value
            return;
        }
        const auto parse = [this, &param](const std::string& typed, double& number) {
            return units::parseQuantity(typed, quantityOf(param), document_.units(), double(document_.ppi()), number);
        };
        try {
            const std::string refused = applyParamText(document_, page.node, param, text, parse);
            if (refused.empty()) {
                onEdited(*this);
            } else {
                onRefused(*this, refused);
            }
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        refresh();
    }

    std::string TransformPanel::clipboardText() {
        std::string text;
        if (!getClipboard.syncCallFirst(*this, text).handled()) {
            text = systemClipboardText();
        }
        return text;
    }

    void TransformPanel::copyReference(Part part, const std::string& param) {
        const Page& page = pages_[index(part)];
        if (!page.shown || !document_.hasNode(page.node)) {
            return;
        }
        const std::string reference = document_.parameterReference(page.node, param);
        if (!setClipboard.syncCallFirst(*this, reference).handled()) {
            setSystemClipboardText(reference);
        }
        onMessage(*this, "Copied the reference " + reference);
    }

    void TransformPanel::pasteReference(Part part, const std::string& param, bool absolute) {
        const NodeRef node = pages_[index(part)].node;
        if (!pages_[index(part)].shown || !document_.hasNode(node)) {
            return;
        }
        const std::string refused = document_.pasteReference(node, param, clipboardText(), absolute);
        if (!refused.empty()) {
            onRefused(*this, "Could not paste the reference: " + refused);
            return;
        }
        refresh();
        onEdited(*this);
        onMessage(*this, param + " now reads " + document_.node(node).expression(param));
    }

    bool TransformPanel::lastField(Part& part, std::string& param) const {
        if (!hasLastField_) {
            return false;
        }
        part = lastPart_;
        param = lastParam_;
        return true;
    }

    bool TransformPanel::addButtonShown() const {
        const Page& page = pages_[index(Part::Local)];
        return page.add != nullptr && page.add->isVisible();
    }

    std::string TransformPanel::note(Part part) const {
        return pages_[index(part)].note->text();
    }

    std::string TransformPanel::value(Part part, const std::string& param) const {
        for (const Row& row : pages_[index(part)].rows) {
            if (param == row.param) {
                return utf16ToUtf8(row.field->text());
            }
        }
        return "";
    }

    void TransformPanel::setValue(Part part, const std::string& param, const std::string& text) {
        Page& page = pages_[index(part)];
        for (std::size_t i = 0; i < page.rows.size(); ++i) {
            if (param == page.rows[i].param) {
                page.rows[i].field->setText(utf8ToUtf16(text));
                commit(part, i);
                return;
            }
        }
    }

    std::string TransformPanel::describeOffset(const jitnodes::Matrix2D& offset) const {
        jitnodes::TransformValues v;
        if (!jitnodes::decomposeTransform(offset, 0.0, 0.0, 0.0, v)) {
            return "Offset: flattened";
        }
        std::string text = "Offset:";
        const auto same = [](double a, double b) { return std::fabs(a - b) < 1e-4; };
        if (!same(v.tx, 0.0) || !same(v.ty, 0.0)) {
            text += " move " + numberText("tx", v.tx) + ", " + numberText("ty", v.ty) + ";";
        }
        if (!same(v.rot, 0.0)) {
            text += " rotate " + numberText("rot", v.rot) + ";";
        }
        if (!same(v.sx, 1.0) || !same(v.sy, 1.0)) {
            char scale[64];
            std::snprintf(scale, sizeof(scale), " scale %g%% x %g%%;", v.sx * 100.0, v.sy * 100.0);
            text += scale;
        }
        if (!same(v.skew, 0.0)) {
            text += " skew " + numberText("skew", v.skew) + ";";
        }
        if (text.back() == ';') {
            text.pop_back();
        }
        return text;
    }

    std::string TransformPanel::offsetText(Part part) const {
        const Page& page = pages_[index(part)];
        return page.hasOffset ? std::string(page.offset->text()) : std::string();
    }

    bool TransformPanel::offsetAction(Part part, const std::string& what) {
        Page& page = pages_[index(part)];
        const NodeRef item = part == Part::Object ? page.node : selection_.shape();
        const TransformMode mode = part == Part::Object ? TransformMode::Object : TransformMode::Local;
        if (!page.shown || !item.valid() || !document_.hasNode(item)) {
            return false;
        }
        SketchDocument::OffsetResult result;
        try {
            if (what == "extract") {
                result = document_.extractOffsets({item}, mode);
            } else if (what == "reset") {
                result = document_.resetOffsets({item}, mode);
            } else if (const auto zeroPart = SketchDocument::transformPartFromName(what)) {
                result = document_.zeroTransforms({item}, *zeroPart, mode);
            } else {
                return false;
            }
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
            refresh();
            return false;
        }
        for (const std::string& line : result.refused) {
            onRefused(*this, "Left as it was: " + line);
        }
        if (result.changed > 0) {
            onEdited(*this);
        }
        refresh();
        return true;
    }

    bool TransformPanel::addLocalTransform() {
        const NodeRef shape = selection_.shape();
        if (!shape.valid() || !document_.hasNode(shape) || selection_.localTransform().valid()) {
            return false;
        }
        document_.addLocalTransform(shape);
        onEdited(*this);
        refresh();
        return true;
    }

}
