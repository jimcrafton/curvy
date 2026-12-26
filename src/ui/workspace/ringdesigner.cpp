#include "curvy/ui/workspace/ringdesigner.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/keyboard_constants.h>
#include <newui/models.h>

#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr int tabCommands = 0, tabCoverage = 1, tabProblems = 2;

        bool containsWords(const std::string& haystack, const std::string& words) {
            std::string lower = haystack;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            std::string word;
            for (std::size_t i = 0; i <= words.size(); ++i) {
                if (i == words.size() || words[i] == ' ') {
                    if (!word.empty() && lower.find(word) == std::string::npos) {
                        return false;
                    }
                    word.clear();
                } else {
                    word += char(std::tolower(static_cast<unsigned char>(words[i])));
                }
            }
            return true;
        }

        // A slot's short name from a command's title: the part before " / " or " on / off" ("Show / hide rulers" gives "Show").
        std::string shortLabel(const CommandRegistry::Entry& entry) {
            if (entry.label) {
                if (std::string label = entry.label(); !label.empty()) {
                    return label;
                }
            }
            std::string title = entry.title;
            for (const char* cut : {" on / off", " / "}) {
                if (const std::size_t at = title.find(cut); at != std::string::npos && at > 0) {
                    title = title.substr(0, at);
                }
            }
            return title.size() > 16 ? title.substr(0, 16) : title;
        }
    }

    RingDesigner::RingDesigner(const CommandRegistry& commands) : commands_(commands) {
        setName("ringDesignerView");
        setVisible(true);
        View* loaded = Bundle::instance().loadView("ringDesigner");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("RingDesigner: Resources/ringDesigner.newui did not load");
        }
        ringList_ = control<ListView>("ringList");
        contextList_ = control<ListView>("contextList");
        commandList_ = control<ListView>("commandList");
        coverageList_ = control<ListView>("coverageList");
        problemList_ = control<ListView>("problemList");
        category_ = control<DropDownList>("commandCategory");
        contextRing_ = control<DropDownList>("contextRing");
        SubView* previewHost = control<SubView>("ringPreview");
        if (ringList_ == nullptr || contextList_ == nullptr || commandList_ == nullptr || coverageList_ == nullptr || problemList_ == nullptr ||
            category_ == nullptr || contextRing_ == nullptr || previewHost == nullptr) {
            content_->free();   // not a child yet, so nothing else frees it
            content_ = nullptr;
            throw std::runtime_error("RingDesigner: ringDesigner.newui is missing a list, a drop-down or the ring preview");
        }
        content_->setVisible(true);
        addChild(content_);
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            refreshPreview();
            return SyncReturn::Handled;
        });
        if (View* sample = find("sampleState")) {
            sample->setVisible(false);
        }
        model_ = createOwned<RingDesignModel>();
        preview_ = createOwned<RadialMenu>();
        preview_->setName("ringDesignerPreview");
        previewHost->addChild(preview_);
        connect(previewHost->onSizeChanged, [this](View&, const Size& size) {
            preview_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            refreshPreview();
            return SyncReturn::Handled;
        });
        preview_->setBounds(Rect(0.0f, 0.0f, previewHost->bounds().size().width, previewHost->bounds().size().height));
        for (const char* field : {"hubTitle", "hubCaption", "hubCommand", "slotLabel", "slotKey", "slotCommand", "slotOptions", "commandSearch"}) {
            if (auto* edit = control<TextField>(field)) {
                edit->caret().setColor(Theme::current().textColor());
            }
        }
        connect(model_->onChanged, [this](Model&) {
            refresh();
            return SyncReturn::Handled;
        });
        wireLists();
        wireRingButtons();
        wireInspector();
        wireCommands();
        wireFooter();
        wirePreview();
        showTab(tabCommands);
    }

    View* RingDesigner::find(const char* name) const {
        return content_->findView(name);
    }

    std::string RingDesigner::text(const char* name) const {
        const auto* edit = control<TextField>(name);
        return edit == nullptr ? std::string() : utf16ToUtf8(edit->text());
    }

    void RingDesigner::setText(const char* name, const std::string& value) {
        if (auto* edit = control<TextField>(name); edit != nullptr && utf16ToUtf8(edit->text()) != value) {
            edit->setText(utf8ToUtf16(value));
        }
    }

    void RingDesigner::setLabel(const char* name, const std::string& value) {
        if (auto* label = control<Label>(name)) {
            label->setText(value);
        }
    }

    void RingDesigner::click(const char* name, void (RingDesigner::*handler)()) {
        if (auto* button = control<Button>(name)) {
            connect(button->onClick, [this, handler](Control&) {
                (this->*handler)();
                return SyncReturn::Handled;
            });
        }
    }

    void RingDesigner::say(const std::string& text) {
        setLabel("saveStatus", text);
    }

    void RingDesigner::act(const std::string& error) {
        if (!error.empty()) {
            say(error);
        }
    }

    void RingDesigner::wireLists() {
        connect(ringList_->onSelectionChanged, [this](ListView& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (updating_ || !row || *row >= ringIds_.size()) {
                return SyncReturn::Handled;
            }
            if (ringIds_[*row].empty()) {
                refreshRings();   // a heading: the ring picked stays picked
            } else {
                model_->selectRing(ringIds_[*row]);
            }
            return SyncReturn::Handled;
        });
        // The drop-down and Reset under the context list act on the context picked in it.
        connect(contextList_->onSelectionChanged, [this](ListView& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (!updating_ && row && *row < RingSet::contexts().size()) {
                context_ = *row;
                refreshContextPicker();
            }
            return SyncReturn::Handled;
        });
        connect(contextRing_->onSelectionChanged, [this](DropDownList& list) {
            const std::optional<std::size_t> row = list.selectedIndex();
            if (!updating_ && row && *row < contextRingIds_.size()) {
                act(model_->setContext(RingSet::contexts()[context_], contextRingIds_[*row]));
            }
            return SyncReturn::Handled;
        });
        click("contextReset", &RingDesigner::resetContext);
    }

    void RingDesigner::resetContext() {
        act(model_->resetContext(RingSet::contexts()[context_]));
    }

    void RingDesigner::pickContext(std::size_t index) {
        if (index < RingSet::contexts().size()) {
            context_ = index;
            refreshContexts();
        }
    }

    void RingDesigner::setContextRing(const std::string& ring) {
        act(model_->setContext(RingSet::contexts()[context_], ring));
    }

    void RingDesigner::wireRingButtons() {
        click("ringNew", &RingDesigner::newRing);
        click("ringDuplicate", &RingDesigner::duplicateRing);
        click("ringDelete", &RingDesigner::deleteRing);
        click("ringReset", &RingDesigner::resetRing);
        click("slotAdd", &RingDesigner::addSlot);
        click("slotGap", &RingDesigner::makeGap);
        click("slotReset", &RingDesigner::resetSlot);
        click("liveState", &RingDesigner::toggleLive);
        click("tryIt", &RingDesigner::toggleTry);
        click("designerUndo", &RingDesigner::undo);
        click("designerRedo", &RingDesigner::redo);
    }

    void RingDesigner::wireInspector() {
        for (const char* field : {"hubTitle", "hubCaption", "hubCommand"}) {
            if (auto* edit = control<TextField>(field)) {
                connect(edit->onReturnPressed, [this](TextField&) {
                    applyHub();
                    return SyncReturn::Handled;
                });
                connect(edit->onLostFocus, [this](View&) {
                    applyHub();
                    return SyncReturn::Ignored;
                });
            }
        }
        for (const char* field : {"slotLabel", "slotKey", "slotCommand", "slotOptions"}) {
            if (auto* edit = control<TextField>(field)) {
                connect(edit->onReturnPressed, [this](TextField&) {
                    applySlot();
                    return SyncReturn::Handled;
                });
                connect(edit->onLostFocus, [this](View&) {
                    applySlot();
                    return SyncReturn::Ignored;
                });
            }
        }
    }

    void RingDesigner::wireCommands() {
        if (auto* search = control<TextField>("commandSearch")) {
            connect(search->onKeyUp, [this, search](View&, std::uint32_t, int, int, std::uint32_t) {
                setSearch(utf16ToUtf8(search->text()));
                return SyncReturn::Ignored;
            });
        }
        connect(category_->onSelectionChanged, [this](DropDownList&) {
            if (!updating_) {
                refreshCommands();
            }
            return SyncReturn::Handled;
        });
        connect(commandList_->onMouseDblClick, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            if (const std::optional<std::size_t> row = commandList_->selectedIndex()) {
                act(putListedCommand(*row));
            }
            return SyncReturn::Handled;
        });
        // Dragging a command out of the list onto a slot or gap of the preview puts it there.
        connect(commandList_->onMouseDown, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            dragRow_.reset();
            if (const std::optional<std::size_t> row = commandList_->selectedIndex(); row && *row < listed_.size()) {
                dragRow_ = row;
            }
            return SyncReturn::Ignored;
        });
        connect(commandList_->onMouseMove, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
            if (!dragRow_ || buttons == 0 || trying_) {
                return SyncReturn::Ignored;
            }
            const int over = preview_->slotAtPoint(commandList_->mapTo(*preview_, pt));
            preview_->setDropTarget(over >= 0 ? over : radiallayout::outside);
            return SyncReturn::Ignored;
        });
        connect(commandList_->onMouseUp, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            const std::optional<std::size_t> row = dragRow_;
            dragRow_.reset();
            preview_->setDropTarget(radiallayout::outside);
            if (!row || trying_) {
                return SyncReturn::Ignored;
            }
            const int over = preview_->slotAtPoint(commandList_->mapTo(*preview_, pt));
            const Rect list = commandList_->getClientBounds();
            if (over >= 0 && !list.contains(pt)) {
                model_->selectSlot(over);
                act(putListedCommand(*row));
            }
            return SyncReturn::Ignored;
        });
        for (const auto& [name, tab] : {std::pair<const char*, int>{"tabCommands", tabCommands}, {"tabCoverage", tabCoverage}, {"tabProblems", tabProblems}}) {
            if (auto* button = control<Button>(name)) {
                connect(button->onClick, [this, tab = tab](Control&) {
                    showTab(tab);
                    return SyncReturn::Handled;
                });
            }
        }
    }

    void RingDesigner::wireFooter() {
        const auto fire = [this](const char* name, Delegate<RingDesigner>& event) {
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

    void RingDesigner::wirePreview() {
        connect(preview_->onPicked, [this](RadialMenu&, int slot) {
            model_->selectSlot(slot);
            return SyncReturn::Handled;
        });
        connect(preview_->onMoved, [this](RadialMenu&, int from, int to) {
            act(model_->moveSlot(from, to));
            return SyncReturn::Handled;
        });
        connect(preview_->onDraggedOut, [this](RadialMenu&, int slot) {
            act(model_->setSlot(slot, RadialSlot()));
            return SyncReturn::Handled;
        });
        // A double click on a slot or hub that opens a ring of the draft goes to that ring.
        connect(preview_->onDoubleClicked, [this](RadialMenu&, int slot) {
            const RadialRing shown = model_->shownRing();
            std::string command;
            if (slot == radiallayout::hub) {
                command = shown.hubCommand;
            } else if (slot >= 0 && slot < int(shown.slots.size())) {
                command = shown.slots[std::size_t(slot)].command;
            }
            if (command.rfind("ring.", 0) == 0 && model_->draft().find(command) != nullptr) {
                model_->selectRing(command);
            }
            return SyncReturn::Handled;
        });
        // Try it: what a slot would run is said, a sub-ring of the draft opens in its place, and the ring opens again after anything else.
        connect(preview_->onCommand, [this](RadialMenu&, const std::string& command) {
            if (!trying_) {
                return SyncReturn::Handled;
            }
            if (command.rfind("ring.", 0) == 0 && model_->draft().find(command) != nullptr) {
                model_->selectRing(command);
                say("Opened " + command);
            } else {
                const CommandRegistry::Entry* entry = commands_.find(command);
                say("Would run " + command + (entry != nullptr ? " (" + entry->title + ")" : ""));
            }
            refreshPreview();
            return SyncReturn::Handled;
        });
        // A click outside closes the ring while trying it (RadialMenu's own handler runs first): it opens again.
        connect(preview_->onMouseDown, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            if (trying_ && !preview_->isOpen()) {
                refreshPreview();
            }
            return SyncReturn::Ignored;
        });
        connect(preview_->isEnabled,[this](RadialMenu&, const std::string& command, bool& enabled) {
            const CommandRegistry::Entry* entry = commands_.find(command);
            enabled = (entry != nullptr && !entry->planned) || model_->draft().find(command) != nullptr;
            return SyncReturn::Handled;
        });
    }

    void RingDesigner::showTab(int tab) {
        tab_ = tab;
        const char* pages[] = {"commandsPage", "coveragePage", "problemsPage"};
        for (int i = 0; i < 3; ++i) {
            if (View* page = find(pages[i])) {
                page->setVisible(i == tab);
            }
        }
        if (View* column = find("rightColumn")) {
            column->updateLayout();
        }
        if (tab == tabCoverage) {
            refreshCoverage();
        } else if (tab == tabProblems) {
            refreshProblems();
        }
    }

    void RingDesigner::refresh() {
        refreshRings();
        refreshContexts();
        refreshPreview();
        refreshInspector();
        refreshCommands();
        if (tab_ == tabCoverage) {
            refreshCoverage();
        } else if (tab_ == tabProblems) {
            refreshProblems();
        }
        if (auto* undo = control<Button>("designerUndo")) {
            undo->setEnabled(model_->canUndo());
        }
        if (auto* redo = control<Button>("designerRedo")) {
            redo->setEnabled(model_->canRedo());
        }
        if (auto* remove = control<Button>("ringDelete")) {
            remove->setEnabled(model_->draft().isUserRing(model_->selectedRing()));
        }
        if (!trying_) {
            say(model_->unsaved() ? "Not saved" : "Saved");
        }
    }

    void RingDesigner::refreshRings() {
        const RingSet& rings = model_->draft();
        ringIds_.clear();
        auto* rows = new StringListModel();
        std::optional<std::size_t> picked;
        for (const RingOutlineRow& row : ringOutline(rings)) {
            if (!row.heading.empty()) {
                rows->addItem(row.heading == "nothing opens these" ? "NOTHING OPENS THESE" : "WHEN " + row.heading);
                ringIds_.emplace_back();
                continue;
            }
            const RadialRing* ring = rings.find(row.ring);
            const std::string title = ring == nullptr || ring->title.empty() ? row.ring : ring->title;
            const std::string mark = rings.isUserRing(row.ring) ? "  (yours)" : rings.isOverridden(row.ring) ? "  * changed" : "";
            rows->addItem(std::string(std::size_t(row.depth + 1) * 3, ' ') + title + "   " + row.ring + mark + (row.again ? "  (also above)" : ""));
            if (row.ring == model_->selectedRing() && !picked) {
                picked = ringIds_.size();
            }
            ringIds_.push_back(row.ring);
        }
        updating_ = true;
        ringList_->setModel(rows);
        ringList_->setSelectedIndex(picked);
        updating_ = false;
    }

    void RingDesigner::refreshContexts() {
        const RingSet& rings = model_->draft();
        const std::map<std::string, std::string>& opened = rings.contextRings();
        RingSet shipped = rings;
        shipped.resetAll();
        auto* rows = new StringListModel();
        for (const std::string& context : RingSet::contexts()) {
            const auto found = opened.find(context);
            const std::string ring = found == opened.end() ? std::string("(none)") : found->second;
            const auto before = shipped.contextRings().find(context);
            const bool changed = before == shipped.contextRings().end() || before->second != ring;
            rows->addItem((changed ? "* " : "   ") + context + "   " + ring);
        }
        updating_ = true;
        contextList_->setModel(rows);
        contextList_->setSelectedIndex(context_);
        updating_ = false;
        refreshContextPicker();
    }

    void RingDesigner::refreshContextPicker() {
        const RingSet& rings = model_->draft();
        const std::string context = RingSet::contexts()[context_];
        const auto opened = rings.contextRings().find(context);
        contextRingIds_.clear();
        auto* items = new StringListModel();
        std::optional<std::size_t> picked;
        for (const RadialRing& ring : rings.rings()) {
            if (opened != rings.contextRings().end() && opened->second == ring.id) {
                picked = contextRingIds_.size();
            }
            contextRingIds_.push_back(ring.id);
            items->addItem(ring.id);
        }
        updating_ = true;
        contextRing_->setModel(items);
        contextRing_->setSelectedIndex(picked);
        updating_ = false;
        RingSet shipped = rings;
        shipped.resetContext(context);
        if (auto* reset = control<Button>("contextReset")) {
            reset->setEnabled(shipped.contextRings() != rings.contextRings());
        }
    }

    std::vector<std::uint8_t> RingDesigner::slotMarks(const RadialRing& shown) const {
        const RingSet& rings = model_->draft();
        const RadialRing* shipped = rings.findDefault(shown.id);
        std::vector<std::uint8_t> marks(shown.slots.size(), 0);
        for (std::size_t i = 0; i < shown.slots.size(); ++i) {
            const RadialSlot& slot = shown.slots[i];
            if (shipped != nullptr) {
                const RadialSlot none{};
                const RadialSlot& was = i < shipped->slots.size() ? shipped->slots[i] : none;
                if (was.label != slot.label || was.key != slot.key || was.command != slot.command || was.optionsCommand != slot.optionsCommand) {
                    marks[i] |= RadialMenu::markChanged;
                }
            }
            if (!slot.isGap() && !commands_.has(slot.command) && rings.find(slot.command) == nullptr) {
                marks[i] |= RadialMenu::markUnknown;
            }
        }
        return marks;
    }

    void RingDesigner::refreshPreview() {
        if (preview_ == nullptr || model_ == nullptr) {
            return;
        }
        RadialRing shown = model_->shownRing();
        const std::vector<std::uint8_t> marks = slotMarks(shown);   // from the slots as stored, before Live fills in labels
        if (live_) {
            fillLive.syncCallFirst(*this, shown);
        }
        const RadialRing* ring = model_->ring();
        std::string crumb;
        if (ring != nullptr) {
            crumb = ring->id + "   " + std::to_string(shown.slots.size()) + " slots";
            const RadialRing* shipped = model_->draft().findDefault(ring->id);
            if (shipped != nullptr && shipped->slots.size() != shown.slots.size()) {
                crumb += " (shipped " + std::to_string(shipped->slots.size()) + ": every direction moved)";
            }
            if (trying_) {
                crumb += "   try it: a click outside starts again";
            }
        }
        setLabel("previewCrumb", crumb);
        if (trying_) {
            const Rect client = preview_->getClientBounds();
            preview_->open(shown, Point(client.width() * 0.5f, client.height() * 0.5f), false);
        } else {
            preview_->design(shown, model_->selectedSlot() == RingDesignModel::hub ? radiallayout::hub : model_->selectedSlot(), marks);
        }
    }

    void RingDesigner::refreshInspector() {
        const RadialRing* ring = model_->ring();
        const int picked = model_->selectedSlot();
        if (View* hubCard = find("hubCard")) {
            hubCard->setVisible(ring != nullptr && picked == RingDesignModel::hub);
        }
        if (View* slotCard = find("slotCard")) {
            slotCard->setVisible(ring != nullptr && picked >= 0);
        }
        if (ring == nullptr) {
            return;
        }
        const RingSet& rings = model_->draft();
        if (picked == RingDesignModel::hub) {
            setText("hubTitle", ring->title);
            setText("hubCaption", ring->caption);
            setText("hubCommand", ring->hubCommand);
            const std::string where = rings.isUserRing(ring->id) ? "Your own ring." : rings.isOverridden(ring->id) ? "Changed from the shipped ring." : "As shipped.";
            setLabel("hubInfo", where + (ring->openAtParent ? " Opens where its parent opened." : "") +
                                    (ring->bottomSlot >= 0 ? " Slot " + std::to_string(ring->bottomSlot) + " is turned to the bottom." : ""));
        } else if (picked >= 0) {
            const RadialSlot* slot = model_->slot();
            const RadialSlot empty{};
            const RadialSlot& shown = slot != nullptr ? *slot : empty;
            setText("slotLabel", shown.label);
            setText("slotKey", shown.key);
            setText("slotCommand", shown.command);
            setText("slotOptions", shown.optionsCommand);
            std::string warning;
            if (!shown.isGap()) {
                const CommandRegistry::Entry* entry = commands_.find(shown.command);
                if (shown.command.rfind("ring.", 0) == 0) {
                    warning = rings.find(shown.command) == nullptr ? shown.command + " names no ring" : "";
                } else if (entry == nullptr) {
                    warning = "unknown command " + shown.command;
                } else if (entry->planned) {
                    warning = shown.command + " is not built yet";
                }
            }
            setLabel("slotWarning", warning);
            std::string live;
            if (const CommandRegistry::Entry* entry = commands_.find(shown.command); entry != nullptr) {
                live = entry->title;
                if (entry->checked) {
                    live += entry->checked() ? "  (on now)" : "  (off now)";
                }
            }
            setLabel("slotLive", live);
        }
        if (View* inspector = find("inspector")) {
            inspector->updateLayout();
        }
    }

    void RingDesigner::refreshCommands() {
        std::vector<std::string> categories = {"All"};
        std::set<std::string> seen;
        for (const CommandRegistry::Entry& entry : commands_.all()) {
            if (seen.insert(entry.category).second) {
                categories.push_back(entry.category);
            }
        }
        if (categories != categories_) {
            categories_ = categories;
            auto* items = new StringListModel();
            for (const std::string& category : categories_) {
                items->addItem(category);
            }
            updating_ = true;
            category_->setModel(items);
            category_->setSelectedIndex(0);
            updating_ = false;
        }
        const std::optional<std::size_t> pickedCategory = category_->selectedIndex();
        const std::string category = pickedCategory && *pickedCategory > 0 && *pickedCategory < categories_.size() ? categories_[*pickedCategory] : "";
        const std::map<std::string, std::vector<std::string>> uses = model_->draft().uses();
        std::vector<std::string> listed;
        auto* rows = new StringListModel();
        for (const CommandRegistry::Entry& entry : commands_.all()) {
            if ((!category.empty() && entry.category != category) || !containsWords(entry.id + " " + entry.title + " " + entry.category, search_)) {
                continue;
            }
            const auto used = uses.find(entry.id);
            const std::string count = used == uses.end() ? "" : "  x" + std::to_string(used->second.size());
            rows->addItem(entry.title + "   " + entry.id + (entry.planned ? "  (planned)" : "") + count);
            listed.push_back(entry.id);
        }
        const std::optional<std::size_t> picked = commandList_->selectedIndex();
        updating_ = true;
        commandList_->setModel(rows);
        commandList_->setSelectedIndex(picked && *picked < listed.size() && listed == listed_ ? picked : std::nullopt);
        updating_ = false;
        listed_ = std::move(listed);
    }

    void RingDesigner::refreshCoverage() {
        const RingSet::Coverage coverage = model_->draft().coverage(commands_, [this](const std::string& id) {
            bool keyed = false;
            hasKey.syncCallFirst(*this, id, keyed);
            return keyed;
        });
        auto* rows = new StringListModel();
        rows->addItem("No ring and no key reach " + std::to_string(coverage.unreached.size()) + " commands:");
        for (const std::string& id : coverage.unreached) {
            rows->addItem("   " + id);
        }
        rows->addItem("In more than one place: " + std::to_string(coverage.several.size()));
        for (const auto& [id, places] : coverage.several) {
            std::string where;
            for (const std::string& place : places) {
                where += (where.empty() ? "" : ", ") + place;
            }
            rows->addItem("   " + id + ": " + where);
        }
        rows->addItem("Not built yet but in a ring: " + std::to_string(coverage.plannedInRings.size()));
        for (const std::string& id : coverage.plannedInRings) {
            rows->addItem("   " + id);
        }
        coverageList_->setModel(rows);
    }

    void RingDesigner::refreshProblems() {
        auto* rows = new StringListModel();
        std::vector<RingSet::Problem> problems = model_->draft().problems();
        for (const RingSet::Problem& problem : model_->draft().check(commands_)) {
            problems.push_back(problem);
        }
        for (const RingSet::Problem& problem : problems) {
            rows->addItem(std::string(problem.warning ? "warning  " : "error  ") + (problem.ring.empty() ? "" : problem.ring + ": ") + problem.message);
        }
        if (problems.empty()) {
            rows->addItem("No problems");
        }
        problemList_->setModel(rows);
    }

    std::string RingDesigner::putListedCommand(std::size_t row) {
        if (row >= listed_.size()) {
            return "no command there";
        }
        const int slot = model_->selectedSlot();
        if (slot < 0) {
            return "pick a slot or a gap of the ring first";
        }
        const CommandRegistry::Entry* entry = commands_.find(listed_[row]);
        return model_->putCommand(slot, listed_[row], entry != nullptr ? shortLabel(*entry) : listed_[row]);
    }

    void RingDesigner::setSearch(const std::string& text) {
        if (text != search_) {
            search_ = text;
            refreshCommands();
        }
    }

    void RingDesigner::setTrying(bool trying) {
        trying_ = trying;
        if (auto* button = control<Button>("tryIt")) {
            button->setText(trying ? "Stop trying" : "Try it");
        }
        if (trying_) {
            say("Try it: choose slots as in the real ring");
        }
        refreshPreview();
        if (!trying_) {
            refresh();
        }
    }

    void RingDesigner::setLive(bool live) {
        live_ = live;
        if (auto* button = control<Button>("liveState")) {
            button->setText(live ? "Live: on" : "Live: off");
        }
        refreshPreview();
    }

    void RingDesigner::applyHub() {
        const RadialRing* ring = model_->ring();
        if (updating_ || ring == nullptr || model_->selectedSlot() != RingDesignModel::hub) {
            return;
        }
        const std::string title = text("hubTitle"), caption = text("hubCaption"), command = text("hubCommand");
        if (title != ring->title || caption != ring->caption || command != ring->hubCommand) {
            act(model_->setHub(title, caption, command));
        }
    }

    void RingDesigner::applySlot() {
        const int index = model_->selectedSlot();
        if (updating_ || model_->ring() == nullptr || index < 0) {
            return;
        }
        RadialSlot slot{text("slotLabel"), text("slotKey"), text("slotCommand"), text("slotOptions")};
        std::transform(slot.key.begin(), slot.key.end(), slot.key.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        const RadialSlot* current = model_->slot();
        const RadialSlot empty{};
        const RadialSlot& was = current != nullptr ? *current : empty;
        if (slot.label != was.label || slot.key != was.key || slot.command != was.command || slot.optionsCommand != was.optionsCommand) {
            const std::string error = model_->setSlot(index, slot);
            act(error);
            if (!error.empty()) {
                refreshInspector();   // the fields go back to what the slot holds
            }
        }
    }

    void RingDesigner::undo() {
        model_->undo();
    }

    void RingDesigner::redo() {
        model_->redo();
    }

    void RingDesigner::newRing() {
        act(model_->newRing(model_->freeId("ring.mine"), "Mine"));
    }

    void RingDesigner::duplicateRing() {
        if (model_->ring() != nullptr) {
            act(model_->duplicateRing(model_->freeId(model_->selectedRing())));
        }
    }

    void RingDesigner::deleteRing() {
        act(model_->deleteRing());
    }

    void RingDesigner::resetRing() {
        act(model_->resetRing());
    }

    void RingDesigner::addSlot() {
        act(model_->addSlot());
    }

    void RingDesigner::makeGap() {
        if (model_->selectedSlot() >= 0) {
            act(model_->setSlot(model_->selectedSlot(), RadialSlot()));
        }
    }

    void RingDesigner::resetSlot() {
        const int index = model_->selectedSlot();
        const RadialRing* shipped = model_->draft().findDefault(model_->selectedRing());
        if (index < 0 || shipped == nullptr) {
            say(shipped == nullptr ? "your own ring has no shipped slot" : "pick a slot first");
            return;
        }
        act(model_->setSlot(index, index < int(shipped->slots.size()) ? shipped->slots[std::size_t(index)] : RadialSlot()));
    }

    void RingDesigner::toggleLive() {
        setLive(!live_);
    }

    void RingDesigner::toggleTry() {
        setTrying(!trying_);
    }

}
