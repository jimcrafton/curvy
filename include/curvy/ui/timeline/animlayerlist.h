#pragma once

#include "curvy/document/sketchdocument.h"
#include "curvy/ui/widgets/keydiamond.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // One row of the animation layer list (Resources/animLayerRow.newui, from docs/mockups/animLayerRow.html): the grip, the colour dot,
    // the name, the mode, the weight with its key diamond, and M / S / L. The Base's row shows only the dot and the name. It shows a layer
    // and says what was done to it; AnimLayerList edits the document.
    // @reflect ignore=true
    class AnimLayerRow : public newui::SubView {
    public:
        static constexpr float kHeight = 28.0f;

        // Throws std::runtime_error when the resource does not load.
        AnimLayerRow();

        std::uint32_t layer() const { return layer_; }
        // Shows `layer` (0: the Base, `row` unused) as it is in `document` at its current time; `active` for the active layer. The row and
        // its controls are named after the layer, after `prefix` ("animLayerRow_Walk", "animLayerMute_Walk", ...).
        void show(const GraphDocument& document, std::uint32_t layer, bool active, const std::string& prefix = std::string());
        // An accent line along the top: where a dragged layer would go.
        void setDropAbove(bool above);
        bool dropAbove() const { return dropAbove_; }
        void paint(BLContext& ctx) override;

        newui::Label& name() { return *name_; }
        newui::DropDownList& mode() { return *mode_; }
        newui::TextField& weight() { return *weight_; }
        KeyDiamond& weightKey() { return *weightKey_; }
        newui::ToolbarButton& mute() { return *mute_; }
        newui::ToolbarButton& solo() { return *solo_; }
        newui::ToolbarButton& lock() { return *lock_; }
        newui::View& grip() { return *grip_; }

    private:
        newui::SubView* content_ = nullptr;
        newui::View* grip_ = nullptr;
        newui::SubView* dot_ = nullptr;
        newui::Label* name_ = nullptr;
        newui::DropDownList* mode_ = nullptr;
        newui::TextField* weight_ = nullptr;
        KeyDiamond* weightKey_ = nullptr;
        newui::ToolbarButton* mute_ = nullptr;
        newui::ToolbarButton* solo_ = nullptr;
        newui::ToolbarButton* lock_ = nullptr;
        std::uint32_t layer_ = 0;
        std::uint32_t colour_ = 0;
        bool active_ = false;
        bool dropAbove_ = false;
    };

    // The animation layer list (AN-19, layout C; Resources/animLayerList.newui from docs/mockups/animLayerList.html): the layers of a
    // document top first, the Base last and fixed, and under them + / − / Merge down / ⋯. It fills the Anim Layers panel and the popup of
    // the timeline bar's layer chooser. A click on a row makes its layer active; a double-click on the name renames it in place (Enter
    // renames, Esc drops it); a drag of the grip moves the layer; the mode, the weight (typed, or keyed at the playhead with the
    // diamond) and M / S / L change the layer. Each change is one undo step (the document's layer calls); a refusal is said through
    // onMessage. The footer's buttons are commands (onCommand), so a ring or a key does the same.
    // @reflect ignore=true
    class AnimLayerList : public newui::SubView {
    public:
        // Throws std::runtime_error when Resources/animLayerList.newui or animLayerRow.newui does not load.
        // `prefix` goes before the names of its controls (the panel's has none, the popup's "card"), so each can be found by name.
        explicit AnimLayerList(SketchDocument& document, const std::string& prefix = std::string());

        // Shows the document's table again (the rows are made again when layers came, went or moved).
        void refresh();
        // The height the list wants for its rows, header and footer.
        float preferredHeight() const;

        // The rows, top first (the Base last), for tests.
        const std::vector<AnimLayerRow*>& rows() const { return rows_; }
        AnimLayerRow* rowOf(std::uint32_t layer) const;

        // The same as a press on the row, a choice of a mode, a toggle or a typed weight: one undo step each; false (said through
        // onMessage) when refused.
        bool chooseLayer(std::uint32_t layer);
        bool setMode(std::uint32_t layer, jitnodes::AnimLayerMode mode);
        bool typeWeight(std::uint32_t layer, const std::string& text);
        // The weight's key at the current time: made with the weight shown there, or removed when there is one.
        bool toggleWeightKey(std::uint32_t layer);
        bool toggleMute(std::uint32_t layer);
        bool toggleSolo(std::uint32_t layer);
        bool toggleLock(std::uint32_t layer);
        // To `index` among the rows, top first (0 the top; the Base's place is not one).
        bool moveTo(std::uint32_t layer, std::size_t index);
        // A text field over the row's name; Enter renames. False for the Base.
        bool beginRename(std::uint32_t layer);
        bool rename(std::uint32_t layer, const std::string& name);
        std::optional<std::uint32_t> renaming() const;
        newui::TextField* renameField() { return renameField_; }
        // Where a grip drag would drop the layer now: above that row (top first); none when no drag goes on.
        std::optional<std::size_t> dropIndex() const { return dropIndex_; }

        // A refusal or a result for the hint line.
        newui::Delegate<AnimLayerList, const std::string&> onMessage;
        // A footer button: layers.add, layers.remove, layers.mergeDown; the ⋯ button asks for the menu at a screen point.
        newui::Delegate<AnimLayerList, const std::string&> onCommand;
        newui::Delegate<AnimLayerList, const newui::Point&> onMenuRequested;
        // A layer was made active from the list (the popup closes).
        newui::Delegate<AnimLayerList> onChosen;

    private:
        bool attempt(const std::function<void()>& edit);
        void layoutRows();
        void wire(AnimLayerRow& row);
        void endRename(bool keep);
        void showDrop(std::optional<std::size_t> index);
        std::vector<std::uint32_t> shownOrder() const;
        std::size_t indexAt(float y) const;

        SketchDocument& document_;
        std::string prefix_;
        newui::SubView* root_ = nullptr;
        newui::SubView* rowsBox_ = nullptr;
        newui::View* head_ = nullptr;
        newui::View* foot_ = nullptr;
        std::vector<AnimLayerRow*> rows_;
        std::vector<std::uint32_t> order_;
        newui::TextField* renameField_ = nullptr;
        std::optional<std::uint32_t> renaming_;
        std::optional<std::uint32_t> dragging_;
        std::optional<std::size_t> dropIndex_;
        bool updating_ = false;
    };

}
