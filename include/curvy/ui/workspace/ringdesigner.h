#pragma once

#include "curvy/services/commandregistry.h"
#include "curvy/services/ringdesignmodel.h"
#include "curvy/ui/workspace/radialmenu.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The ring designer's content (Resources/ringDesigner.newui, docs/mockups/ringDesigner.html): the rings and contexts on the left, the
    // picked ring drawn by a RadialMenu in design mode in the middle with the hub or slot inspector under it, and the commands, coverage and
    // problems on the right. It edits its own RingDesignModel (a draft); whoever shows it saves the draft (onSave). Owned by the window it
    // sits in.
    // @reflect ignore=true
    class RingDesigner : public newui::SubView {
    public:
        explicit RingDesigner(const CommandRegistry& commands);

        RingDesignModel& model() { return *model_; }
        RadialMenu& preview() { return *preview_; }
        // Draws everything again from the model (the command list too: commands come and go).
        void refresh();
        // Puts the command listed at `row` of the command list into the picked slot (a double click does this).
        std::string putListedCommand(std::size_t row);
        const std::vector<std::string>& listedCommands() const { return listed_; }
        // The search text of the command list.
        void setSearch(const std::string& text);
        // Try it: the preview works as the real ring (a slot says what it would run, a sub-ring opens) instead of being edited.
        void setTrying(bool trying);
        bool trying() const { return trying_; }
        void setLive(bool live);
        // The context list: pick a context (RingSet::contexts() index), then give it a ring or reset it, as its drop-down and Reset do.
        void pickContext(std::size_t index);
        std::size_t pickedContext() const { return context_; }
        void setContextRing(const std::string& ring);
        void resetContext();
        // The ring list's rows, as ring ids ("" for a heading).
        const std::vector<std::string>& listedRings() const { return ringIds_; }
        // A line in the footer.
        void say(const std::string& text);

        newui::Delegate<RingDesigner> onSave;
        newui::Delegate<RingDesigner> onRevert;
        newui::Delegate<RingDesigner> onShowFile;
        newui::Delegate<RingDesigner> onSaveDefault;
        // Asked to fill a ring with what its commands report now (labels, checked switches) when Live is on. Nobody answers: as stored.
        newui::Delegate<RingDesigner, RadialRing&> fillLive;
        // Asked whether a command has a key, for the coverage page. Nobody answers: no.
        newui::Delegate<RingDesigner, const std::string&, bool&> hasKey;

    private:
        newui::View* find(const char* name) const;
        template <typename T> T* control(const char* name) const { return dynamic_cast<T*>(find(name)); }
        void wireLists();
        void wireRingButtons();
        void wireInspector();
        void wireCommands();
        void wireFooter();
        void wirePreview();
        void showTab(int tab);
        void refreshRings();
        void refreshContexts();
        void refreshContextPicker();
        // Per slot of `shown`: changed from the shipped slot, a command that does not exist (RadialMenu's marks).
        std::vector<std::uint8_t> slotMarks(const RadialRing& shown) const;
        void refreshPreview();
        void refreshInspector();
        void refreshCommands();
        void refreshCoverage();
        void refreshProblems();
        void applyHub();
        void applySlot();
        void act(const std::string& error);
        std::string text(const char* name) const;
        void setText(const char* name, const std::string& value);
        void setLabel(const char* name, const std::string& value);
        void click(const char* name, void (RingDesigner::*handler)());
        void undo();
        void redo();
        void newRing();
        void duplicateRing();
        void deleteRing();
        void resetRing();
        void addSlot();
        void makeGap();
        void resetSlot();
        void toggleLive();
        void toggleTry();

        const CommandRegistry& commands_;
        newui::SubView* content_ = nullptr;
        RingDesignModel* model_ = nullptr;
        RadialMenu* preview_ = nullptr;
        newui::ListView* ringList_ = nullptr;
        newui::ListView* contextList_ = nullptr;
        newui::ListView* commandList_ = nullptr;
        newui::ListView* coverageList_ = nullptr;
        newui::ListView* problemList_ = nullptr;
        newui::DropDownList* category_ = nullptr;
        newui::DropDownList* contextRing_ = nullptr;
        std::vector<std::string> ringIds_;
        std::vector<std::string> contextRingIds_;
        std::size_t context_ = 0;
        std::vector<std::string> listed_;
        std::vector<std::string> categories_;
        std::string search_;
        std::optional<std::size_t> dragRow_;      // a command pressed in the list, dragged once it leaves the list
        bool trying_ = false;
        bool live_ = false;
        bool updating_ = false;
        int tab_ = 0;
    };

}
