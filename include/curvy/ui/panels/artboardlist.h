#pragma once

#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // One row of the artboard list: the grip, the name and the size. ArtboardList says what a press on it does.
    // @reflect ignore=true
    class ArtboardRow : public newui::SubView {
    public:
        static constexpr float kHeight = 24.0f;

        ArtboardRow();

        const NodeRef& artboard() const { return artboard_; }
        // The row and its parts are named after the artboard ("artboardRow_Artboard 1", "artboardName_...", "artboardGrip_...").
        void show(const SketchDocument& document, const NodeRef& artboard, bool active);
        bool active() const { return active_; }
        // An accent line along the top or the bottom edge: where a dragged artboard would go.
        void setDrop(bool above, bool below);
        void paint(BLContext& ctx) override;

        newui::Label& name() { return *name_; }
        newui::Label& size() { return *size_; }
        newui::SubView& grip() { return *grip_; }

    private:
        NodeRef artboard_;
        newui::SubView* grip_ = nullptr;
        newui::Label* name_ = nullptr;
        newui::Label* size_ = nullptr;
        bool active_ = false;
        bool dropAbove_ = false;
        bool dropBelow_ = false;
    };

    // EX-22: the artboards in page order, in the Document panel's Document tab, with the "Artwork moves with its artboard" switch under them.
    // A click on a row asks for its artboard to be chosen, a double-click on the name renames it in place (Enter renames, Esc drops it) and
    // a drag of the grip moves it in the order. It shows at most kMostRows rows and scrolls beyond that.
    // @reflect ignore=true
    class ArtboardList : public newui::SubView {
    public:
        static constexpr std::size_t kMostRows = 8;

        explicit ArtboardList(SketchDocument& document);

        void refresh();
        float preferredHeight() const;

        const std::vector<ArtboardRow*>& rows() const { return rows_; }
        ArtboardRow* rowOf(const NodeRef& artboard) const;

        // A text field over the row's name.
        bool beginRename(const NodeRef& artboard);
        bool rename(const NodeRef& artboard, const std::string& name);
        std::optional<NodeRef> renaming() const { return renaming_; }
        newui::TextField& renameField() { return *renameField_; }
        // To `index` in page order; one undo step.
        bool moveTo(const NodeRef& artboard, std::size_t index);
        // The gap a grip drag would drop into now, 0 above the first row; none when no drag goes on.
        std::optional<std::size_t> dropIndex() const { return dropIndex_; }

        void showMoveArtwork(bool on);
        newui::Toggle& moveArtwork() { return *moveArtwork_; }

        newui::Delegate<ArtboardList, const std::string&> onMessage;
        newui::Delegate<ArtboardList, const NodeRef&> onChosen;
        newui::Delegate<ArtboardList, bool> onMoveArtworkChanged;
        // A rename ended, kept or not: the field gives the keyboard back.
        newui::Delegate<ArtboardList> onRenameEnded;

    private:
        bool attempt(const std::function<void()>& edit);
        void wire(ArtboardRow& row);
        void layoutRows();
        void endRename(bool keep);
        void showDrop(std::optional<std::size_t> index);
        std::size_t gapAt(newui::View& from, const newui::Point& pt) const;

        SketchDocument& document_;
        newui::Label* title_ = nullptr;
        newui::ScrollView* rowsBox_ = nullptr;
        std::vector<ArtboardRow*> rows_;
        newui::TextField* renameField_ = nullptr;
        newui::Toggle* moveArtwork_ = nullptr;
        newui::Label* moveArtworkLabel_ = nullptr;
        std::optional<NodeRef> renaming_;
        std::optional<NodeRef> dragging_;
        std::optional<std::size_t> dropIndex_;
        bool updating_ = false;
    };

}
