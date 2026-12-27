#include "curvy/ui/workspace/scrubdesigner.h"

#include "curvy/base/utf8.h"
#include "curvy/document/appearancenode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/selectscrub.h"
#include "curvy/ui/workspace/theme.h"

#include <jitnodes/graph/network.h>
#include <newui/bundle.h>
#include <newui/models.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr int tabProblemsPage = 0, tabCoveragePage = 1;

        const char* const textFields[] = {"typeFilter", "entryKey", "entryName", "entryLow", "entryHigh", "entryRate",
                                          "entryScale", "entryUnit", "entryDigits", "entrySnaps"};
        const ScrubParts partChoices[] = {ScrubParts::Default, ScrubParts::Outline, ScrubParts::Fill, ScrubParts::Both,
                                          ScrubParts::Gap,     ScrubParts::Glyph,   ScrubParts::Text};

        std::string number(double value) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%g", value);
            return buffer;
        }

        // "" is nullopt; false when the text is not a number.
        bool parseNumber(const std::string& text, std::optional<double>& out) {
            const std::size_t first = text.find_first_not_of(' ');
            if (first == std::string::npos) {
                out.reset();
                return true;
            }
            const char* begin = text.c_str() + first;
            char* end = nullptr;
            const double value = std::strtod(begin, &end);
            while (end != nullptr && *end == ' ') {
                ++end;
            }
            if (end == begin || end == nullptr || *end != 0) {
                return false;
            }
            out = value;
            return true;
        }

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        std::string channelName(ScrubEntry::Channel channel) {
            switch (channel) {
            case ScrubEntry::Channel::Hue:
                return "hue";
            case ScrubEntry::Channel::Saturation:
                return "saturation";
            case ScrubEntry::Channel::Brightness:
                return "brightness";
            default:
                return "";
            }
        }

        // Where an entry of `type` shows: its own part, else as the chain gives it.
        ScrubParts shownOn(const std::string& type, const ScrubTemplate& t) {
            return t.part != ScrubParts::Default ? t.part : defaultScrubParts(type);
        }

        const char* partText(ScrubParts part) {
            switch (part) {
            case ScrubParts::Default:
                return "the node's own";
            case ScrubParts::Gap:
                return "gap (of a text)";
            case ScrubParts::Glyph:
                return "glyph (of a text)";
            case ScrubParts::Text:
                return "text (gap and glyph)";
            default:
                return scrubPartsName(part);
            }
        }
    }

    NodeRef buildScrubSample(SketchDocument& document, const std::string& type) {
        document.newBlank("Scrub sample", 240.0f, 160.0f);
        const NodeRef layer = document.addLayer();
        if (type == textNodeType) {
            SketchDocument::PathLook look;
            look.hasFill = true;
            look.fill = Color(0.36f, 0.55f, 0.86f, 1.0f);
            look.hasStroke = false;
            const NodeRef text = document.addText(layer, "Curvy", 120.0f, 104.0f, std::string(), 72.0f, look);
            document.setGraphParam(document.textNodeOf(text), "align", 1.0f);
            return document.textNodeOf(text);
        }
        const NodeRef fill = document.addCircle(layer, 120.0f, 80.0f, 48.0f, Color(0.36f, 0.55f, 0.86f, 1.0f));
        document.setShapesColor({fill}, SketchDocument::LookKind::Stroke, Color(0.94f, 0.94f, 0.94f, 1.0f));
        const NodeRef stroke = findInShape(document, SelectionModel::Role::Stroke, fill);
        if (stroke.valid()) {
            document.setGraphParam(stroke, "width", 6.0f);
        }
        if (type == fillNodeType || type == strokeNodeType) {
            return fill;
        }
        const std::vector<NodeRef> chain = shapeChainOf(document, fill);
        const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
        if (chain.size() < 2 || !registry.has(type)) {
            return NodeRef();
        }
        const NodeRef circle = chain[0];
        const NodeRef consumer = chain[1];
        const jitnodes::GraphSnapshot before = document.snapshotGraph();
        try {
            const NodeRef added = document.addGraphNode(type, std::string(), circle.scope);
            if (document.node(added).inputCount() == 0) {
                document.connectGraphNodes(added, consumer, 0);
                document.removeGraphNode(circle);
            } else {
                document.moveGraphWire(consumer, 0, added, 0);
                document.connectGraphNodes(added, consumer, 0);
            }
        } catch (const std::exception&) {
            document.restoreGraph(before);
            return NodeRef();
        }
        return fill;
    }

    ScrubDesigner::ScrubDesigner(const jitnodes::NodeRegistry& nodeTypes) : nodeTypes_(nodeTypes) {
        setName("scrubDesignerView");
        setVisible(true);
        View* loaded = Bundle::instance().loadView("scrubDesigner");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("ScrubDesigner: Resources/scrubDesigner.newui did not load");
        }
        typeList_ = control<ListView>("typeList");
        entryList_ = control<ListView>("entryList");
        problemList_ = control<ListView>("problemList");
        coverageList_ = control<ListView>("coverageList");
        addWhat_ = control<DropDownList>("addWhat");
        part_ = control<DropDownList>("entryPart");
        SubView* previewHost = control<SubView>("scrubPreview");
        if (typeList_ == nullptr || entryList_ == nullptr || problemList_ == nullptr || coverageList_ == nullptr || addWhat_ == nullptr ||
            part_ == nullptr || previewHost == nullptr) {
            content_->free();   // not a child yet, so nothing else frees it
            content_ = nullptr;
            throw std::runtime_error("ScrubDesigner: scrubDesigner.newui is missing a list, a drop-down or the preview");
        }
        content_->setVisible(true);
        addChild(content_);
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            return SyncReturn::Handled;
        });
        for (const char* field : textFields) {
            if (auto* edit = control<TextField>(field)) {
                edit->caret().setColor(Theme::current().textColor());
            }
        }
        auto* parts = new StringListModel();
        for (const ScrubParts part : partChoices) {
            parts->addItem(partText(part));
        }
        part_->setModel(parts);

        model_ = createOwned<ScrubDesignModel>(nodeTypes_);
        sample_ = createOwned<SketchDocument>();
        selection_ = createOwned<SelectionModel>();
        selection_->setDocument(sample_);
        canvas_ = new CanvasView();
        canvas_->setName("scrubDesignerCanvas");
        previewHost->addChild(canvas_);
        sample_->addView(canvas_);
        canvas_->setDocument(sample_);
        connect(previewHost->onSizeChanged, [this](View&, const Size& size) {
            canvas_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            canvas_->zoomToFit(4.0f);
            return SyncReturn::Handled;
        });
        canvas_->setBounds(Rect(0.0f, 0.0f, previewHost->bounds().size().width, previewHost->bounds().size().height));

        settings_.scrubKeys = true;
        ToolContext context{*sample_, *selection_, *canvas_, settings_};
        context.say = [this](const std::string& line) { say(line); };
        context.saveSettings = [] {};
        context.openRing = [] {};
        context.showSelection = [] {};
        context.documentOpen = [] { return true; };
        context.graphShown = [] { return false; };
        context.menuOpen = [] { return false; };
        context.showSelectBy = [] {};
        context.selectSimilar = [] {};
        context.strokeRecorded = [](const StrokeData&) {};
        context.editInputAsset = [](const std::string&) {};
        context.pickPerspective = [] {};
        scrub_ = std::make_unique<SelectScrub>(context);

        connect(model_->onChanged, [this](Model&) {
            refresh();
            return SyncReturn::Handled;
        });
        wireLists();
        wireButtons();
        wireInspector();
        wireFooter();
        wirePreview();
        showTab(tabProblemsPage);
        setShapeAdds(std::nullopt, {});
    }

    void ScrubDesigner::setShapeAdds(const std::optional<std::string>& shape, const std::vector<std::string>& rows) {
        shapeAdds_ = shape ? rows : std::vector<std::string>();
        auto* section = control<SubView>("shapeAdds");
        if (section == nullptr) {
            return;
        }
        if (section->isVisible() != shape.has_value()) {
            section->setVisible(shape.has_value());
            content_->updateLayout();
        }
        if (!shape) {
            return;
        }
        if (auto* list = control<ListView>("shapeAddsList")) {
            auto* model = new StringListModel();
            for (const std::string& row : shapeAdds_) {
                model->addItem(row);
            }
            list->setModel(model);
        }
        setLabel("shapeAddsNote", shapeAdds_.empty() ? *shape + " adds no keys of its own. A number's key field in the Node panel gives it one."
                                                     : "Keys " + *shape + "'s own nodes add, set in the Node panel.");
    }

    void ScrubDesigner::beforeDestruction() {
        if (scrub_ != nullptr) {
            scrub_->cancel();
            scrub_.reset();
        }
        if (sample_ != nullptr && canvas_ != nullptr) {
            sample_->removeView(canvas_);
            canvas_->setDocument(nullptr);
        }
        SubView::beforeDestruction();
    }

    View* ScrubDesigner::find(const char* name) const {
        return content_->findView(name);
    }

    std::string ScrubDesigner::text(const char* name) const {
        const auto* edit = control<TextField>(name);
        return edit == nullptr ? std::string() : utf16ToUtf8(edit->text());
    }

    void ScrubDesigner::setText(const char* name, const std::string& value) {
        if (auto* edit = control<TextField>(name); edit != nullptr && utf16ToUtf8(edit->text()) != value) {
            edit->setText(utf8ToUtf16(value));
        }
    }

    void ScrubDesigner::setPlaceholder(const char* name, const std::string& value) {
        if (auto* edit = control<TextField>(name)) {
            edit->setPlaceholder(value);
        }
    }

    void ScrubDesigner::setLabel(const char* name, const std::string& value) {
        if (auto* label = control<Label>(name)) {
            label->setText(value);
        }
    }

    void ScrubDesigner::click(const char* name, void (ScrubDesigner::*handler)()) {
        if (auto* button = control<Button>(name)) {
            connect(button->onClick, [this, handler](Control&) {
                (this->*handler)();
                return SyncReturn::Handled;
            });
        }
    }

    void ScrubDesigner::say(const std::string& line) {
        setLabel("saveStatus", line);
    }

    void ScrubDesigner::act(const std::string& error) {
        if (!error.empty()) {
            say(error);
        }
    }

    void ScrubDesigner::wireLists() {
        connect(typeList_->onSelectionChanged, [this](ListView& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (updating_ || !row || *row >= typeIds_.size()) {
                return SyncReturn::Handled;
            }
            if (typeIds_[*row].empty()) {
                refreshTypes();   // a heading: the type picked stays picked
            } else {
                model_->pickType(typeIds_[*row]);
            }
            return SyncReturn::Handled;
        });
        connect(entryList_->onSelectionChanged, [this](ListView& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (!updating_ && row) {
                model_->pick(int(*row));
            }
            return SyncReturn::Handled;
        });
        entryList_->setRowDragEnabled(true);
        connect(entryList_->onRowMoved, [this](ListView&, std::size_t from, std::size_t to) {
            act(model_->moveEntry(int(from), int(to)));
            return SyncReturn::Handled;
        });
        connect(problemList_->onSelectionChanged, [this](ListView& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (!updating_ && row && *row < problemTypes_.size() && !problemTypes_[*row].empty()) {
                model_->pickType(problemTypes_[*row]);
            }
            return SyncReturn::Handled;
        });
        if (auto* filter = control<TextField>("typeFilter")) {
            connect(filter->onKeyUp, [this, filter](View&, std::uint32_t, int, int, std::uint32_t) {
                setFilter(utf16ToUtf8(filter->text()));
                return SyncReturn::Ignored;
            });
        }
    }

    void ScrubDesigner::wireButtons() {
        click("designerUndo", &ScrubDesigner::undo);
        click("designerRedo", &ScrubDesigner::redo);
        click("typeReset", &ScrubDesigner::resetType);
        click("showAllTypes", &ScrubDesigner::toggleShowAll);
        click("entryAdd", &ScrubDesigner::addEntry);
        click("entryUp", &ScrubDesigner::moveUp);
        click("entryDown", &ScrubDesigner::moveDown);
        click("entryRemove", &ScrubDesigner::removeEntry);
        click("entryKeyless", &ScrubDesigner::toggleKey);
        click("entryReset", &ScrubDesigner::resetEntry);
        click("tryIt", &ScrubDesigner::toggleTry);
        click("hintsFull", &ScrubDesigner::hintsFull);
        click("hintsKeys", &ScrubDesigner::hintsKeys);
        click("tabProblems", &ScrubDesigner::tabProblems);
        click("tabCoverage", &ScrubDesigner::tabCoverage);
        for (const auto& [name, field] : {std::pair<const char*, const char*>{"resetKey", "key"}, {"resetName", "name"}, {"resetPart", "part"},
                                          {"resetRange", "range"}, {"resetRate", "rate"}, {"resetUnit", "unit"}, {"resetSnaps", "snaps"}}) {
            if (auto* button = control<Button>(name)) {
                connect(button->onClick, [this, field = std::string(field)](Control&) {
                    act(model_->resetField(field));
                    return SyncReturn::Handled;
                });
            }
        }
    }

    void ScrubDesigner::wireInspector() {
        for (const char* field : textFields) {
            if (std::string(field) == "typeFilter") {
                continue;
            }
            if (auto* edit = control<TextField>(field)) {
                connect(edit->onReturnPressed, [this](TextField&) {
                    act(applyInspector());
                    return SyncReturn::Handled;
                });
                connect(edit->onLostFocus, [this](View&) {
                    act(applyInspector());
                    return SyncReturn::Ignored;
                });
            }
        }
        connect(part_->onSelectionChanged, [this](DropDownList& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (!updating_ && row && *row < std::size(partChoices)) {
                const ScrubParts part = partChoices[*row];
                const ScrubTemplate* entry = model_->entry();
                if (entry != nullptr && entry->part != part) {
                    act(model_->change([part](ScrubTemplate& t) { t.part = part; }));
                }
            }
            return SyncReturn::Handled;
        });
    }

    void ScrubDesigner::wireFooter() {
        const auto fire = [this](const char* name, Delegate<ScrubDesigner>& event) {
            if (auto* button = control<Button>(name)) {
                connect(button->onClick, [this, &event](Control&) {
                    event(*this);
                    return SyncReturn::Handled;
                });
            }
        };
        fire("save", onSave);
        fire("revert", onRevert);
        fire("showFile", onShowFile);
        fire("saveDefault", onSaveDefault);
#ifdef NDEBUG
        if (View* button = find("saveDefault")) {
            button->setVisible(false);   // the shipped file is only written from a developer build
        }
#endif
    }

    // The sample canvas: hovering shows the real chip; with Try it on, a held key of the chip scrubs the sample.
    void ScrubDesigner::wirePreview() {
        connect(canvas_->onMouseMove, [this](View&, const Point& pt, std::uint32_t, std::uint32_t keys) {
            if (scrub_->scrubbing()) {
                scrub_->move(pt, keys);
            } else {
                scrub_->hover(pt);
            }
            return SyncReturn::Handled;
        });
        connect(canvas_->onMouseLeft, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            if (!scrub_->scrubbing()) {
                scrub_->hide();
            }
            return SyncReturn::Ignored;
        });
        connect(canvas_->onPressFilter, [this](CanvasView&, const Point&, std::uint32_t, std::uint32_t) {
            scrub_->cancel();
            return SyncReturn::Handled;   // nothing on the sample is selected or moved
        });
        connect(canvas_->onKeyFilter, [this](CanvasView&, std::uint32_t mask, std::uint32_t vk) {
            const ToolKeyEvent key{vk, mask};
            if (trying_ && (scrub_->scrubbing() || scrub_->claims(key))) {
                return scrub_->keyDown(key) ? SyncReturn::Handled : SyncReturn::Ignored;
            }
            return SyncReturn::Ignored;
        });
        connect(canvas_->onKeyUp, [this](View&, std::uint32_t mask, int, int, std::uint32_t vk) {
            return scrub_->keyUp(ToolKeyEvent{vk, mask}) ? SyncReturn::Handled : SyncReturn::Ignored;
        });
        connect(canvas_->onPaintTop, [this](CanvasView&, BLContext& ctx) {
            scrub_->paint(ctx);
            return SyncReturn::Handled;
        });
    }

    void ScrubDesigner::showTab(int tab) {
        tab_ = tab;
        if (View* page = find("problemsPage")) {
            page->setVisible(tab == tabProblemsPage);
        }
        if (View* page = find("coveragePage")) {
            page->setVisible(tab == tabCoveragePage);
        }
        if (View* column = find("rightColumn")) {
            column->updateLayout();
        }
        if (auto* button = control<Button>("tabProblems")) {
            button->setEnabled(tab != tabProblemsPage);
        }
        if (auto* button = control<Button>("tabCoverage")) {
            button->setEnabled(tab != tabCoveragePage);
        }
        if (tab == tabCoveragePage) {
            refreshCoverage();
        } else {
            refreshProblems();
        }
    }

    void ScrubDesigner::refresh() {
        refreshTypes();
        refreshSample();
        refreshEntries();
        refreshInspector();
        refreshProblems();
        if (tab_ == tabCoveragePage) {
            refreshCoverage();
        }
        refreshFooter();
    }

    void ScrubDesigner::refreshTypes() {
        const ScrubSet& draft = model_->draft();
        typeIds_.clear();
        auto* rows = new StringListModel();
        std::optional<std::size_t> picked;
        const std::string wanted = lower(filter_);
        for (const ScrubTypeGroup& group : scrubTypeGroups(draft, showAll_)) {
            bool headed = false;
            for (const std::string& type : group.types) {
                if (!wanted.empty() && lower(type).find(wanted) == std::string::npos) {
                    continue;
                }
                if (!headed) {
                    std::string heading = group.title;
                    std::transform(heading.begin(), heading.end(), heading.begin(), [](unsigned char c) { return char(std::toupper(c)); });
                    rows->addItem(heading);
                    typeIds_.emplace_back();
                    headed = true;
                }
                const std::vector<ScrubTemplate>* entries = draft.entries(type);
                const std::size_t count = entries == nullptr ? 0 : entries->size();
                rows->addItem("   " + type + "   " + std::to_string(count) + (draft.isOverridden(type) ? "   * changed" : ""));
                if (type == model_->type()) {
                    picked = typeIds_.size();
                }
                typeIds_.push_back(type);
            }
        }
        updating_ = true;
        typeList_->setModel(rows);
        typeList_->setSelectedIndex(picked);
        updating_ = false;
        if (auto* button = control<Button>("typeReset")) {
            button->setEnabled(draft.isOverridden(model_->type()));
        }
        if (auto* button = control<Button>("showAllTypes")) {
            button->setText(showAll_ ? "Types with keys" : "Types without keys");
        }
    }

    void ScrubDesigner::refreshSample() {
        const std::string type = model_->type();
        if (type != sampleType_) {
            scrub_->cancel();
            sampleType_ = type;
            const NodeRef fill = buildScrubSample(*sample_, type);
            setLabel("previewCrumb", type == textNodeType ? type + " > fill: hover a letter or the gap between two"
                                     : fill.valid()       ? "circle" + (type == fillNodeType || type == strokeNodeType ? std::string() : " > " + type) +
                                                        " > stroke > fill: hover the outline or the fill"
                                                  : type + " has no place in a shape: no sample");
            canvas_->zoomToFit(4.0f);
        }
        sample_->setScrubTypes(model_->draft().shared());
        if (scrub_->chipShown()) {
            scrub_->settle();   // the chip reads the draft's entries again
        }
        canvas_->style().markDirty();
    }

    void ScrubDesigner::refreshEntries() {
        const std::vector<ScrubTemplate>& entries = model_->entries();
        const std::string& type = model_->type();
        const ScrubSet& draft = model_->draft();
        const std::vector<ScrubTemplate>* shipped = draft.defaultEntries(type);
        auto* rows = new StringListModel();
        for (const ScrubTemplate& t : entries) {
            const std::string id = t.id();
            const bool fromFile =
                shipped != nullptr && std::any_of(shipped->begin(), shipped->end(), [&id](const ScrubTemplate& s) { return s.id() == id; });
            const bool clash = t.key != 0 && !draft.chainTypesUsing(type, t.key).empty();
            const std::string key = t.key == 0 ? std::string("-") : std::string(1, t.key);
            const std::string name = t.name.value_or(t.channel == ScrubEntry::Channel::Value ? t.param : channelName(t.channel));
            const std::string what = t.channel == ScrubEntry::Channel::Value ? t.param : t.param + " " + channelName(t.channel);
            std::string mark = !fromFile ? "   (yours)" : draft.isOverridden(type, id) ? "   * changed" : "";
            rows->addItem(" " + key + (clash ? "!" : " ") + "  " + name + "   " + what + "   " + partText(shownOn(type, t)) + mark +
                          (t.key == 0 ? "   (no key)" : ""));
        }
        updating_ = true;
        entryList_->setModel(rows);
        entryList_->setSelectedIndex(model_->picked() >= 0 ? std::optional<std::size_t>(std::size_t(model_->picked())) : std::nullopt);
        updating_ = false;

        addIds_ = draft.availableIds(type);
        auto* choices = new StringListModel();
        for (const std::string& id : addIds_) {
            choices->addItem(id);
        }
        updating_ = true;
        addWhat_->setModel(choices);
        addWhat_->setSelectedIndex(addIds_.empty() ? std::nullopt : std::optional<std::size_t>(0));
        updating_ = false;
        const int picked = model_->picked();
        const auto enable = [this](const char* name, bool enabled) {
            if (auto* button = control<Button>(name)) {
                button->setEnabled(enabled);
            }
        };
        enable("entryAdd", !addIds_.empty());
        enable("entryUp", picked > 0);
        enable("entryDown", picked >= 0 && picked + 1 < int(entries.size()));
        enable("entryRemove", picked >= 0);
    }

    void ScrubDesigner::refreshInspector() {
        const ScrubTemplate* entry = model_->entry();
        for (const char* field : textFields) {
            if (std::string(field) != "typeFilter") {
                if (auto* edit = control<TextField>(field)) {
                    edit->setEnabled(entry != nullptr);
                }
            }
        }
        part_->setEnabled(entry != nullptr);
        for (const char* name : {"entryKeyless", "entryReset"}) {
            if (auto* button = control<Button>(name)) {
                button->setEnabled(entry != nullptr);
            }
        }
        for (const auto& [name, field] : {std::pair<const char*, const char*>{"resetKey", "key"}, {"resetName", "name"}, {"resetPart", "part"},
                                          {"resetRange", "range"}, {"resetRate", "rate"}, {"resetUnit", "unit"}, {"resetSnaps", "snaps"}}) {
            if (View* button = find(name)) {
                button->setVisible(entry != nullptr && model_->isChanged(field));
            }
        }
        if (entry == nullptr) {
            setLabel("entryHeading", model_->entries().empty() ? "No entries: add one from the type's parameters" : "No entry picked");
            setLabel("entryState", "");
            setLabel("entryShows", "");
            setLabel("keyWarning", "");
            for (const char* field : textFields) {
                if (std::string(field) != "typeFilter") {
                    setText(field, "");
                }
            }
            return;
        }
        const std::string& type = model_->type();
        const std::unique_ptr<jitnodes::Node> node = nodeTypes_.create(type);
        // What a field left out falls back to: the entry as the chip would make it with the template's own field cleared.
        ScrubTemplate bare;
        bare.param = entry->param;
        bare.channel = entry->channel;
        const ScrubEntry fallback = scrubEntryFrom(*node, bare);
        const ScrubEntry made = scrubEntryFrom(*node, *entry);

        const std::optional<ScrubTemplate> shipped = model_->shippedEntry();
        setLabel("entryHeading", made.label + " (" + entry->id() + ")");
        setLabel("entryState", !shipped ? "yours" : model_->draft().isOverridden(type, entry->id()) ? "changed" : "shipped");
        setText("entryKey", entry->key == 0 ? std::string() : std::string(1, entry->key));
        setPlaceholder("entryKey", "none");
        setText("entryName", entry->name.value_or(""));
        setPlaceholder("entryName", fallback.label);
        setText("entryLow", entry->hasRange && entry->low ? number(*entry->low) : "");
        setText("entryHigh", entry->hasRange && entry->high ? number(*entry->high) : "");
        const double scale = fallback.scale != 0.0 ? fallback.scale : 1.0;
        setPlaceholder("entryLow", fallback.minimum ? number(*fallback.minimum / scale) : "low");
        setPlaceholder("entryHigh", fallback.maximum ? number(*fallback.maximum / scale) : "high");
        setText("entryRate", entry->rate ? number(*entry->rate) : "");
        setPlaceholder("entryRate", number(fallback.rate / scale));
        setText("entryScale", entry->scale ? number(*entry->scale) : "");
        setPlaceholder("entryScale", number(fallback.scale));
        setText("entryUnit", entry->unit.value_or(""));
        setPlaceholder("entryUnit", fallback.unit.empty() ? "none" : fallback.unit);
        setText("entryDigits", entry->digits ? std::to_string(*entry->digits) : "");
        setPlaceholder("entryDigits", std::to_string(fallback.digits));
        std::string snaps;
        if (entry->snaps) {
            for (const double snap : *entry->snaps) {
                snaps += (snaps.empty() ? "" : ", ") + number(snap);
            }
        }
        setText("entrySnaps", snaps);
        setPlaceholder("entrySnaps", "none");
        updating_ = true;
        const auto at = std::find(std::begin(partChoices), std::end(partChoices), entry->part);
        part_->setSelectedIndex(std::size_t(at - std::begin(partChoices)));
        updating_ = false;
        if (auto* button = control<Button>("entryKeyless")) {
            button->setText(entry->key == 0 ? "Give a key" : "No key");
        }
        if (auto* button = control<Button>("entryReset")) {
            button->setEnabled(shipped.has_value() && model_->draft().isOverridden(type, entry->id()));
        }
        setLabel("entryShows", "Shows " + (made.minimum && made.maximum ? made.format(*made.minimum) + " to " + made.format(*made.maximum) : std::string("any value")) +
                                   ", " + number(made.rate) + made.unit + " a pixel.");
        std::string warning;
        if (entry->key != 0) {
            const std::vector<std::string> users = model_->draft().chainTypesUsing(type, entry->key);
            for (const std::string& user : users) {
                warning += (warning.empty() ? std::string(1, entry->key) + " is also " : ", ") + user + "'s";
            }
            if (!warning.empty()) {
                warning += " in one chain: the later one hides the other.";
            }
        }
        setLabel("keyWarning", warning);
    }

    std::string ScrubDesigner::applyInspector() {
        const ScrubTemplate* entry = model_->entry();
        if (entry == nullptr || updating_) {
            return std::string();
        }
        ScrubTemplate next = *entry;
        std::string key = text("entryKey");
        key.erase(std::remove(key.begin(), key.end(), ' '), key.end());
        if (key.size() > 1 || (key.size() == 1 && !std::isalnum(static_cast<unsigned char>(key[0])))) {
            refreshInspector();
            return "A key is one letter or digit";
        }
        next.key = key.empty() ? char(0) : char(std::toupper(static_cast<unsigned char>(key[0])));
        const std::string name = text("entryName");
        next.name = name.empty() ? std::nullopt : std::optional<std::string>(name);
        std::optional<double> low, high, rate, scale, digits;
        if (!parseNumber(text("entryLow"), low) || !parseNumber(text("entryHigh"), high) || !parseNumber(text("entryRate"), rate) ||
            !parseNumber(text("entryScale"), scale) || !parseNumber(text("entryDigits"), digits)) {
            refreshInspector();
            return "Range, rate, scale and digits take numbers";
        }
        next.hasRange = low.has_value() || high.has_value();
        next.low = low;
        next.high = high;
        next.rate = rate;
        next.scale = scale;
        next.digits = digits ? std::optional<int>(int(*digits)) : std::nullopt;
        const std::string unit = text("entryUnit");
        next.unit = unit.empty() ? std::nullopt : std::optional<std::string>(unit);
        const std::string snapsText = text("entrySnaps");
        if (snapsText.find_first_not_of(' ') == std::string::npos) {
            next.snaps.reset();
        } else {
            std::vector<double> snaps;
            std::size_t start = 0;
            while (start <= snapsText.size()) {
                const std::size_t comma = std::min(snapsText.find(',', start), snapsText.size());
                std::optional<double> snap;
                if (!parseNumber(snapsText.substr(start, comma - start), snap) || !snap) {
                    refreshInspector();
                    return "Snaps are numbers with commas between them";
                }
                snaps.push_back(*snap);
                start = comma + 1;
            }
            next.snaps = snaps;
        }
        const ScrubTemplate before = *entry;
        if (next.key == before.key && next.name == before.name && next.hasRange == before.hasRange && next.low == before.low &&
            next.high == before.high && next.rate == before.rate && next.scale == before.scale && next.unit == before.unit &&
            next.digits == before.digits && next.snaps == before.snaps) {
            return std::string();
        }
        const std::string error = model_->change([&next](ScrubTemplate& t) { t = next; });
        if (!error.empty()) {
            refreshInspector();
            setLabel("keyWarning", error);
        }
        return error;
    }

    void ScrubDesigner::refreshProblems() {
        const std::vector<ScrubSet::Problem>& problems = model_->draft().problems();
        problemTypes_.clear();
        auto* rows = new StringListModel();
        if (problems.empty()) {
            rows->addItem("Nothing: every entry is used.");
            problemTypes_.emplace_back();
        }
        for (const ScrubSet::Problem& p : problems) {
            rows->addItem(std::string(p.warning ? "warning " : "error ") + p.type + ": " + p.message);
            problemTypes_.push_back(p.type);
        }
        updating_ = true;
        problemList_->setModel(rows);
        updating_ = false;
        if (auto* button = control<Button>("tabProblems")) {
            button->setText(problems.empty() ? std::string("Problems") : "Problems (" + std::to_string(problems.size()) + ")");
        }
    }

    // A typical chain for each shape type and each other type with entries (a shape, the type, a stroke and a fill): the keys each part
    // shows, the later one in the chain winning; a key two of its types give one part is marked !.
    void ScrubDesigner::refreshCoverage() {
        const ScrubSet& draft = model_->draft();
        auto* rows = new StringListModel();
        rows->addItem("What each part of a typical chain shows; ! marks a key two types give one part.");
        const std::vector<ScrubTypeGroup> groups = scrubTypeGroups(draft, false);
        std::vector<std::vector<std::string>> chains;
        for (const ScrubTypeGroup& group : groups) {
            for (const std::string& type : group.types) {
                if (type == fillNodeType || type == strokeNodeType) {
                    continue;
                }
                if (group.title == "Shapes") {
                    chains.push_back({type, strokeNodeType, fillNodeType});
                } else {
                    chains.push_back({"circle", type, strokeNodeType, fillNodeType});
                }
            }
        }
        if (chains.empty()) {
            chains.push_back({"circle", strokeNodeType, fillNodeType});
        }
        for (const std::vector<std::string>& chain : chains) {
            std::string head;
            for (const std::string& type : chain) {
                head += (head.empty() ? "" : " > ") + type;
            }
            rows->addItem(head);
            const std::vector<std::pair<ShapePart, const char*>> parts =
                chain.front() == textNodeType ? std::vector<std::pair<ShapePart, const char*>>{{ShapePart::Gap, "gap"}, {ShapePart::Glyph, "glyph"}}
                                              : std::vector<std::pair<ShapePart, const char*>>{{ShapePart::Outline, "outline"}, {ShapePart::Fill, "fill"}};
            for (const auto& [part, partLabel] : parts) {
                std::string keys;
                std::string seen;
                std::string twice;
                for (auto type = chain.rbegin(); type != chain.rend(); ++type) {
                    const std::vector<ScrubTemplate>* entries = draft.entries(*type);
                    if (entries == nullptr) {
                        continue;
                    }
                    for (const ScrubTemplate& t : *entries) {
                        if (t.key == 0 || !scrubShowsOn(shownOn(*type, t), part)) {
                            continue;
                        }
                        if (seen.find(t.key) != std::string::npos) {
                            twice += t.key;
                        } else {
                            seen += t.key;
                        }
                    }
                }
                for (const char key : seen) {
                    keys += std::string(" ") + key + (twice.find(key) != std::string::npos ? "!" : "");
                }
                rows->addItem(std::string("     ") + partLabel + ":" + (keys.empty() ? std::string(" nothing") : keys));
            }
        }
        coverageList_->setModel(rows);
    }

    void ScrubDesigner::refreshFooter() {
        const ScrubSet& draft = model_->draft();
        std::size_t changed = 0;
        for (const std::string& type : draft.nodeTypes().typeNames()) {
            if (draft.isOverridden(type)) {
                ++changed;
            }
        }
        const bool unsaved = model_->unsaved();
        say((changed == 0 ? std::string("No changes from the shipped file")
                          : std::to_string(changed) + (changed == 1 ? " type" : " types") + " changed from the shipped file") +
            (unsaved ? ", not saved yet." : "."));
        if (auto* button = control<Button>("designerUndo")) {
            button->setEnabled(model_->canUndo());
        }
        if (auto* button = control<Button>("designerRedo")) {
            button->setEnabled(model_->canRedo());
        }
        if (auto* button = control<Button>("save")) {
            button->setEnabled(unsaved);
        }
        if (auto* button = control<Button>("revert")) {
            button->setEnabled(unsaved);
        }
        if (auto* button = control<Button>("hintsFull")) {
            button->setEnabled(settings_.scrubHints != Settings::ScrubHints::Full);
        }
        if (auto* button = control<Button>("hintsKeys")) {
            button->setEnabled(settings_.scrubHints != Settings::ScrubHints::KeysOnly);
        }
        if (auto* button = control<Button>("tryIt")) {
            button->setText(trying_ ? "Stop trying" : "Try it");
        }
    }

    void ScrubDesigner::setFilter(const std::string& text) {
        if (text != filter_) {
            filter_ = text;
            refreshTypes();
        }
    }

    void ScrubDesigner::setShowAll(bool all) {
        showAll_ = all;
        refreshTypes();
    }

    void ScrubDesigner::setTrying(bool trying) {
        if (!trying) {
            scrub_->cancel();
        }
        trying_ = trying;
        focusSample();
        say(trying ? "Hover the sample, then hold a key of the chip and move: the draft's entries are used, the shape is only a sample"
                   : "Try it is off: the chip only shows");
        if (auto* button = control<Button>("tryIt")) {
            button->setText(trying_ ? "Stop trying" : "Try it");
        }
    }

    void ScrubDesigner::setHints(Settings::ScrubHints hints) {
        settings_.scrubHints = hints;
        refreshFooter();
        focusSample();
        canvas_->style().markDirty();
    }

    // The sample hears the held keys only while it has the focus; the Try it, Full and Keys only buttons take it when clicked.
    void ScrubDesigner::focusSample() {
        if (!trying_) {
            return;
        }
        if (RootView* root = canvas_->rootView()) {
            root->setFocusedSubView(canvas_);
        }
    }

    void ScrubDesigner::undo() {
        model_->undo();
    }

    void ScrubDesigner::redo() {
        model_->redo();
    }

    void ScrubDesigner::resetType() {
        act(model_->resetType());
    }

    void ScrubDesigner::addEntry() {
        const std::optional<std::size_t> row = addWhat_->selectedIndex();
        if (row && *row < addIds_.size()) {
            act(model_->addEntry(addIds_[*row]));
        }
    }

    void ScrubDesigner::moveUp() {
        act(model_->moveEntry(model_->picked(), model_->picked() - 1));
    }

    void ScrubDesigner::moveDown() {
        act(model_->moveEntry(model_->picked(), model_->picked() + 1));
    }

    void ScrubDesigner::removeEntry() {
        act(model_->removeEntry());
    }

    void ScrubDesigner::toggleKey() {
        act(model_->toggleKey());
    }

    void ScrubDesigner::resetEntry() {
        act(model_->resetEntry());
    }

    void ScrubDesigner::toggleShowAll() {
        setShowAll(!showAll_);
    }

    void ScrubDesigner::toggleTry() {
        setTrying(!trying_);
    }

    void ScrubDesigner::hintsFull() {
        setHints(Settings::ScrubHints::Full);
    }

    void ScrubDesigner::hintsKeys() {
        setHints(Settings::ScrubHints::KeysOnly);
    }

    void ScrubDesigner::tabProblems() {
        showTab(tabProblemsPage);
    }

    void ScrubDesigner::tabCoverage() {
        showTab(tabCoveragePage);
    }

}
