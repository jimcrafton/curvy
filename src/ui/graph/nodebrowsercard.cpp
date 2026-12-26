#include "curvy/ui/graph/nodebrowsercard.h"

#include "curvy/base/colorspace.h"
#include "curvy/base/utf8.h"
#include "curvy/ui/workspace/theme.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/node.h>

#include <newui/bundle.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        template <typename T>
        T* find(View& root, const std::string& name) {
            return dynamic_cast<T*>(root.findView(name));
        }

        std::uint32_t colorOf(const std::string& hex) {
            std::uint32_t value = 0x6A6E78;
            parseHexRgb(hex, value);
            return value;
        }

        std::string joined(const std::vector<std::string>& words) {
            std::string out;
            for (const std::string& word : words) {
                out += (out.empty() ? "" : ", ") + word;
            }
            return out;
        }

        const char* portName(jitnodes::PortType type) {
            return type == jitnodes::PortType::image ? "image" : "geometry";
        }

    }

    NodeBrowserCard::NodeBrowserCard() {
        setName("nodeBrowserCard");
        View* loaded = Bundle::instance().loadView("nodeBrowser");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("NodeBrowserCard: Resources/nodeBrowser.newui did not load");
        }
        const Size size = content_->bounds().size();
        addChild(content_);
        content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setVisible(false);   // shown by open()

        searchField_ = find<TextField>(*content_, "nodeBrowserSearch");
        listButton_ = find<ToolbarButton>(*content_, "nodeBrowserListView");
        tileButton_ = find<ToolbarButton>(*content_, "nodeBrowserTileView");
        footMove_ = find<Label>(*content_, "nodeBrowserFootMove");
        detail_ = content_->findView("nodeBrowserDetail");
        strip_ = content_->findView("nodeBrowserStrip");
        categories_ = new NodeCategoryList();
        categories_ = fillHolder("nodeBrowserCategories", categories_) ? categories_ : nullptr;
        results_ = new NodeResultsView();
        results_ = fillHolder("nodeBrowserResults", results_) ? results_ : nullptr;
        recent_ = new NodeRecentRow();
        recent_ = fillHolder("nodeBrowserRecent", recent_) ? recent_ : nullptr;
        detailIcon_ = new NodeIconView();
        detailIcon_ = fillHolder("nodeBrowserDetailIcon", detailIcon_) ? detailIcon_ : nullptr;
        stripIcon_ = new NodeIconView();
        stripIcon_ = fillHolder("nodeBrowserStripIcon", stripIcon_) ? stripIcon_ : nullptr;
        if (searchField_ == nullptr || categories_ == nullptr || results_ == nullptr || recent_ == nullptr) {
            throw std::runtime_error("NodeBrowserCard: Resources/nodeBrowser.newui lacks the search field, categories, results or Recent row");
        }

        searchField_->caret().setColor(Theme::current().textColor());
        searchField_->setWantsTabKey(true);
        connect(searchField_->onKeyDown, [this](View&, std::uint32_t mask, int, int, std::uint32_t vk) {
            return SyncReturn(handleKey(vk, mask) ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(searchField_->onKeyUp, [this](View&, std::uint32_t, int, int, std::uint32_t) {
            setSearch(utf16ToUtf8(searchField_->text()));
            return SyncReturn::Ignored;
        });
        connect(searchField_->onReturnPressed, [this](TextField&) {
            choose();
            return SyncReturn::Handled;
        });

        connect(categories_->onPicked, [this](NodeCategoryList&, const std::string& id) {
            pickCategory(id);
            return SyncReturn::Handled;
        });
        connect(results_->onPicked, [this](NodeResultsView&, std::size_t) {
            showPicked();
            return SyncReturn::Handled;
        });
        connect(results_->onActivated, [this](NodeResultsView&, std::size_t) {
            choose();
            return SyncReturn::Handled;
        });
        connect(results_->onDropped, [this](NodeResultsView& view, std::size_t index, const Point& pt) {
            if (index >= matches_.size()) {
                return SyncReturn(SyncReturn::Handled);
            }
            const Point inParent = parent() != nullptr ? view.mapTo(*parent(), pt) : pt;
            if (!contains(inParent)) {
                onDropped(*this, entries_[matches_[index].entry].type, inParent);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(recent_->onPicked, [this](NodeRecentRow&, const std::string& type) {
            onChosen(*this, type);
            return SyncReturn::Handled;
        });

        if (auto* closeButton = find<ToolbarButton>(*content_, "nodeBrowserClose")) {
            closeButton->setIcon("icons/close.svg");
            closeButton->setIconSize(14.0f);
            connect(closeButton->onClick, [this](Control&) {
                close();
                onDismissed(*this);
                return SyncReturn::Handled;
            });
        }
        if (listButton_ != nullptr) {
            listButton_->setIcon("icons/view-list.svg");
            listButton_->setIconSize(14.0f);
            listButton_->setToggleButton(true);
            connect(listButton_->onClick, [this](Control&) {
                setMode(Mode::list);
                onModeChanged(*this, Mode::list);
                return SyncReturn::Handled;
            });
        }
        if (tileButton_ != nullptr) {
            tileButton_->setIcon("icons/view-tiles.svg");
            tileButton_->setIconSize(14.0f);
            tileButton_->setToggleButton(true);
            connect(tileButton_->onClick, [this](Control&) {
                setMode(Mode::tiles);
                onModeChanged(*this, Mode::tiles);
                return SyncReturn::Handled;
            });
        }
        favouriteButton_ = find<ToolbarButton>(*content_, "nodeBrowserFavourite");
        stripFavouriteButton_ = find<ToolbarButton>(*content_, "nodeBrowserStripFavourite");
        for (ToolbarButton* star : {favouriteButton_, stripFavouriteButton_}) {
            if (star == nullptr) {
                continue;
            }
            star->setIcon("icons/favourite-off.svg");
            star->setIconSize(14.0f);
            connect(star->onClick, [this](Control&) {
                toggleFavourite(pickedType());
                return SyncReturn::Handled;
            });
        }
        connect(results_->onContextPressed, [this](NodeResultsView&, std::size_t index) {
            if (index < matches_.size()) {
                toggleFavourite(entries_[matches_[index].entry].type);
            }
            return SyncReturn::Handled;
        });
        setMode(Mode::list);
    }

    bool NodeBrowserCard::isFavourite(const std::string& type) const {
        return std::find(favourites_.begin(), favourites_.end(), type) != favourites_.end();
    }

    void NodeBrowserCard::toggleFavourite(const std::string& type) {
        if (type.empty()) {
            return;
        }
        const auto it = std::find(favourites_.begin(), favourites_.end(), type);
        if (it != favourites_.end()) {
            favourites_.erase(it);
        } else {
            favourites_.push_back(type);
        }
        refreshCategories();
        if (category_ == favouritesCategoryId) {
            refresh(type);
        } else {
            for (std::size_t i = 0; i < matches_.size(); ++i) {
                if (entries_[matches_[i].entry].type == type) {
                    results_->setFavourite(i, isFavourite(type));
                }
            }
            showFavouriteButtons(pickedType());
        }
        onFavouritesChanged(*this, favourites_);
    }

    void NodeBrowserCard::showFavouriteButtons(const std::string& type) {
        const bool starred = isFavourite(type);
        for (ToolbarButton* star : {favouriteButton_, stripFavouriteButton_}) {
            if (star == nullptr) {
                continue;
            }
            star->setIcon(starred ? "icons/favourite-on.svg" : "icons/favourite-off.svg");
            star->setEnabled(!type.empty());
        }
    }

    bool NodeBrowserCard::fillHolder(const std::string& name, SubView* child) {
        auto* holder = find<SubView>(*content_, name);
        if (holder == nullptr) {
            child->free();
            return false;
        }
        child->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
        holder->addChild(child);
        connect(holder->onSizeChanged, [child](View&, const Size& size) {
            child->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Handled;
        });
        return true;
    }

    void NodeBrowserCard::open(const NodeCatalogue& catalogue, const std::vector<std::string>& recent, const std::vector<std::string>& favourites,
                               const std::string& text, const std::string& category) {
        favourites_ = favourites;
        entries_ = nodeBrowserEntries(catalogue);
        categoryIcons_.clear();
        for (const NodeBrowserEntry& entry : entries_) {
            const NodeCategory* found = catalogue.findCategory(entry.category);
            categoryIcons_.push_back(found != nullptr ? found->icon : std::string());
        }
        std::vector<NodeRecentRow::Chip> chips;
        for (const std::string& type : recent) {
            const auto it = std::find_if(entries_.begin(), entries_.end(), [&type](const NodeBrowserEntry& e) { return e.type == type; });
            if (it == entries_.end()) {
                continue;
            }
            const std::size_t index = std::size_t(it - entries_.begin());
            chips.push_back({type, it->label, colorOf(it->color), nodeIconSource(type, categoryIcons_[index]), it->asset});
        }
        recent_->setChips(std::move(chips));
        category_ = category;
        search_ = text;
        searchField_->setText(utf8ToUtf16(text));
        searchField_->caret().setPosition(newui::text::TextPosition(utf8ToUtf16(text).size()));
        if (!text.empty()) {
            searchField_->selectAll();
        }
        refreshCategories();
        refresh(std::string());
        open_ = true;
        setVisible(true);
        content_->updateLayout();
        focusSearch();
        style().markDirty();
    }

    void NodeBrowserCard::focusSearch() {
        if (RootView* root = rootView()) {
            root->setFocusedSubView(searchField_);
        }
    }

    void NodeBrowserCard::close() {
        if (open_) {
            setVisible(false);
            if (View* host = parent()) {
                host->style().markDirty();
            }
        }
        open_ = false;
    }

    void NodeBrowserCard::moveTo(float x, float y) {
        const Size size = bounds().size();
        if (View* host = parent()) {
            const Rect client = host->getClientBounds();
            x = std::max(0.0f, std::min(x, client.width() - size.width));
            y = std::max(0.0f, std::min(y, client.height() - size.height));
            host->style().markDirty();
        }
        setBounds(Rect(x, y, size.width, size.height));
    }

    bool NodeBrowserCard::contains(const Point& pt) const {
        if (!open_) {
            return false;
        }
        const Rect r = bounds();
        return pt.x >= r.left() && pt.x <= r.left() + r.width() && pt.y >= r.top() && pt.y <= r.top() + r.height();
    }

    void NodeBrowserCard::setMode(Mode mode) {
        results_->setMode(mode);
        if (detail_ != nullptr) {
            detail_->setVisible(mode == Mode::list);
        }
        if (strip_ != nullptr) {
            strip_->setVisible(mode == Mode::tiles);
        }
        if (footMove_ != nullptr) {
            footMove_->setText(mode == Mode::list ? "Up / Down move" : "Arrows move");
        }
        showModeButtons();
        content_->updateLayout();
        showPicked();
        style().markDirty();
    }

    void NodeBrowserCard::showModeButtons() {
        if (listButton_ != nullptr) {
            listButton_->setChecked(results_->mode() == Mode::list);
        }
        if (tileButton_ != nullptr) {
            tileButton_->setChecked(results_->mode() == Mode::tiles);
        }
    }

    void NodeBrowserCard::setSearch(const std::string& text) {
        if (text == search_) {
            return;
        }
        search_ = text;
        if (utf16ToUtf8(searchField_->text()) != text) {
            searchField_->setText(utf8ToUtf16(text));
            searchField_->caret().setPosition(newui::text::TextPosition(utf8ToUtf16(text).size()));
        }
        refresh(std::string());
    }

    void NodeBrowserCard::pickCategory(const std::string& id) {
        category_ = id;
        refreshCategories();
        refresh(pickedType());
        if (open_) {
            focusSearch();
        }
    }

    void NodeBrowserCard::stepCategory(int delta) {
        const std::vector<NodeCategoryList::Row>& rows = categories_->rows();
        if (rows.empty()) {
            return;
        }
        int at = 0;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].id == category_) {
                at = int(i);
            }
        }
        const int count = int(rows.size());
        pickCategory(rows[std::size_t(((at + delta) % count + count) % count)].id);
    }

    void NodeBrowserCard::move(int delta) {
        results_->moveVertically(delta);
    }

    std::vector<std::string> NodeBrowserCard::shownTypes() const {
        std::vector<std::string> types;
        for (const NodeBrowserMatch& match : matches_) {
            types.push_back(entries_[match.entry].type);
        }
        return types;
    }

    std::string NodeBrowserCard::pickedType() const {
        const std::size_t picked = results_->picked();
        return picked < matches_.size() ? entries_[matches_[picked].entry].type : std::string();
    }

    std::string NodeBrowserCard::detailText(const std::string& id) const {
        const auto* label = dynamic_cast<const Label*>(content_->findView(id));
        return label != nullptr ? label->text() : std::string();
    }

    bool NodeBrowserCard::choose() {
        const std::string type = pickedType();
        if (type.empty()) {
            return false;
        }
        onChosen(*this, type);
        return true;
    }

    bool NodeBrowserCard::handleKey(std::uint32_t vk, std::uint32_t mask) {
        const bool ctrl = (mask & kmCtrl) != 0;
        const bool shift = (mask & kmShift) != 0;
        if (vk == vkEscape) {
            close();
            onDismissed(*this);
            return true;
        }
        if (vk == vkDownArrow || vk == vkUpArrow) {
            results_->moveVertically(vk == vkDownArrow ? 1 : -1);
            return true;
        }
        if ((vk == vkLeftArrow || vk == vkRightArrow) && results_->mode() == Mode::tiles && !ctrl && !shift) {
            results_->moveHorizontally(vk == vkRightArrow ? 1 : -1);
            return true;
        }
        if (vk == vkTab) {
            stepCategory(shift ? -1 : 1);
            return true;
        }
        if (vk == vkLetterL && ctrl) {
            const Mode next = results_->mode() == Mode::list ? Mode::tiles : Mode::list;
            setMode(next);
            onModeChanged(*this, next);
            return true;
        }
        if (vk == vkLetterB && ctrl) {
            toggleFavourite(pickedType());
            return true;
        }
        return false;
    }

    void NodeBrowserCard::refreshCategories() {
        std::vector<NodeCategoryList::Row> rows;
        rows.push_back({std::string(), "All", entries_.size(), 0, {}});
        rows.push_back({favouritesCategoryId, "Favourites", searchFavourites(entries_, std::string(), favourites_).size(), 0xF2C94C,
                        nodeIconSource(std::string(), "star")});
        std::vector<std::string> seen = {favouritesCategoryId};
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const NodeBrowserEntry& entry = entries_[i];
            if (std::find(seen.begin(), seen.end(), entry.category) != seen.end()) {
                continue;
            }
            seen.push_back(entry.category);
            rows.push_back({entry.category, entry.categoryLabel, countInCategory(entries_, entry.category), colorOf(entry.color),
                            nodeIconSource(std::string(), categoryIcons_[i])});
        }
        if (std::find(seen.begin(), seen.end(), category_) == seen.end()) {
            category_.clear();
        }
        categories_->setRows(std::move(rows), category_);
    }

    void NodeBrowserCard::refresh(const std::string& keepType) {
        const bool starred = category_ == favouritesCategoryId;
        matches_ = starred ? searchFavourites(entries_, search_, favourites_) : searchNodes(entries_, search_, category_);
        results_->setEmptyText(starred && search_.find_first_not_of(" \t") == std::string::npos
                                   ? "No favourites yet: Ctrl+B or the star marks the picked node"
                                   : "No node matches");
        const std::string needle = search_.substr(std::min(search_.find_first_not_of(" \t"), search_.size()));
        std::vector<NodeResultsView::Item> items;
        std::size_t picked = 0;
        for (std::size_t i = 0; i < matches_.size(); ++i) {
            const NodeBrowserMatch& match = matches_[i];
            const NodeBrowserEntry& entry = entries_[match.entry];
            NodeResultsView::Item item;
            item.type = entry.type;
            item.label = entry.label;
            item.categoryLabel = entry.categoryLabel;
            item.color = colorOf(entry.color);
            item.icon = nodeIconSource(entry.type, categoryIcons_[match.entry]);
            item.asset = entry.asset;
            item.labelAt = match.labelAt;
            item.matchLength = match.labelAt == NodeBrowserMatch::none ? 0 : std::min(needle.size(), entry.label.size() - match.labelAt);
            item.favourite = isFavourite(entry.type);
            if (entry.type == keepType) {
                picked = i;
            }
            items.push_back(std::move(item));
        }
        results_->setItems(std::move(items), picked, category_.empty() || starred);
        showPicked();
    }

    void NodeBrowserCard::setLabel(Label* label, const std::string& text) {
        if (label != nullptr) {
            label->setText(text);
        }
    }

    std::string NodeBrowserCard::portsText(const std::string& type) const {
        try {
            const std::unique_ptr<jitnodes::Node> node = jitnodes::NodeRegistry::instance().create(type);
            const int inputs = node->inputCount();
            std::string text;
            if (inputs == 0) {
                text = "No inputs.";
            } else {
                std::vector<std::string> kinds;
                for (int i = 0; i < inputs; ++i) {
                    kinds.push_back(portName(node->inputType(i)));
                }
                text = std::to_string(inputs) + (inputs == 1 ? " input: " : " inputs: ") + joined(kinds) + ".";
            }
            return text + " Output: " + portName(node->outputType());
        } catch (const std::exception&) {
            return std::string();
        }
    }

    void NodeBrowserCard::showPicked() {
        const std::size_t picked = results_->picked();
        const bool any = picked < matches_.size();
        const NodeBrowserEntry* entry = any ? &entries_[matches_[picked].entry] : nullptr;
        const jitnodes::NodeTypeInfo info = entry != nullptr ? jitnodes::NodeRegistry::instance().info(entry->type) : jitnodes::NodeTypeInfo();
        const auto orDash = [](const std::string& text) { return text.empty() ? std::string("-") : text; };
        const NodeIconSource icon = entry != nullptr ? nodeIconSource(entry->type, categoryIcons_[matches_[picked].entry]) : NodeIconSource();
        const std::uint32_t color = entry != nullptr ? colorOf(entry->color) : 0;
        showFavouriteButtons(entry != nullptr ? entry->type : std::string());
        if (results_->mode() == Mode::list) {
            setLabel(find<Label>(*content_, "nodeBrowserDetailName"), entry != nullptr ? entry->label : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserDetailAbout"), entry != nullptr ? info.description : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserDetailPorts"), entry != nullptr ? portsText(entry->type) : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserMetaCategory"), entry != nullptr ? entry->categoryLabel : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserMetaAuthor"), entry != nullptr ? orDash(info.author) : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserMetaVersion"), entry != nullptr ? std::to_string(info.version) : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserMetaCreated"), entry != nullptr ? orDash(info.created) : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserMetaModified"), entry != nullptr ? orDash(info.modified) : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserMetaTags"), entry != nullptr ? orDash(joined(info.tags)) : std::string());
            if (detailIcon_ != nullptr) {
                if (entry != nullptr) {
                    detailIcon_->show(icon, color, entry->asset);
                } else {
                    detailIcon_->clear();
                }
            }
        } else {
            const std::string about = entry != nullptr ? entry->categoryLabel + " - " + portsText(entry->type) : std::string();
            setLabel(find<Label>(*content_, "nodeBrowserStripName"), entry != nullptr ? entry->label + "   " + about : std::string());
            setLabel(find<Label>(*content_, "nodeBrowserStripAbout"), entry != nullptr ? info.description : std::string());
            if (stripIcon_ != nullptr) {
                if (entry != nullptr) {
                    stripIcon_->show(icon, color, entry->asset);
                } else {
                    stripIcon_->clear();
                }
            }
        }
    }

}
