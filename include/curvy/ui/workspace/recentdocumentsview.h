#pragma once

#include "curvy/ui/workspace/dockgeometry.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/runloop.h>

#include <blend2d/blend2d.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // One document the recent documents show (docs/shell-plan.md S8 stage 3).
    // @reflect ignore=true
    struct RecentDocumentEntry {
        std::string path;    // full path of the .curvy file
        std::string name;    // its file name without the extension
        std::string saved;   // when it was last saved, UTC ISO 8601 ("" when not known)
        BLImage snapshot;    // the page as saved (longest side kSnapshotSide); empty for a file saved before snapshots
        bool current = false;   // the open document
        bool unsaved = false;   // the open document, with changes not saved
    };

    class RecentDocumentsView;

    // The magnified recent documents, drawn over the window below the top bar while the pointer is over them: the snapshots growing like
    // the macOS dock (docs/dock-bounce-effect.txt), the one under the pointer named with when it was saved, and its preview opening to at
    // most 256 x 256. A raised, layout-ignored view (newui README "Raised views"), owned by the RecentDocumentsView it magnifies, which
    // places it; it reads that view's entries. hitsAt() keeps only what it draws, so a point beside it reaches the canvas.
    // @reflect ignore=true
    class RecentDocumentsDock : public newui::Control {
    public:
        explicit RecentDocumentsDock(const std::vector<RecentDocumentEntry>& entries);

        // How far the dock reaches past the rest row on each side, and its height: room for the row at full magnification and the preview
        // card at the top of its spring.
        static constexpr float kSpread = 200.0f;
        static float height(const DockMetrics& metrics);
        // The longest side of the open preview.
        static constexpr float kPreviewSide = 256.0f;
        static constexpr float kCaption = 40.0f;

        // How many of the entries are in the row (the RecentDocumentsView shows as many as fit).
        void setCount(std::size_t count);
        // Opens (shows and starts magnifying) with the pointer at x, in this view's space.
        void open(float x);
        // Starts closing; hidden once the snapshots are back at rest.
        void close();
        // Jumps every animation to where it is going (hidden when closing).
        void finishAnimation();

        // The snapshots as drawn now, in this view's space; the one under the pointer (-1 for none); how far the row is magnified (0..1)
        // and the preview open (0..1, past 1 in its overshoot); the preview card, empty when nothing is hovered.
        std::vector<newui::Rect> tiles() const;
        int hovered() const { return hovered_; }
        float magnification() const { return magnify_.value; }
        float previewOpen() const { return preview_.value; }
        newui::Rect previewCard() const;

        // A snapshot was clicked: its index in the entries.
        newui::Delegate<RecentDocumentsDock, int> onChosen;

        bool hitsAt(const newui::Point& localPt) const override;
        void paint(BLContext& ctx) override;

    protected:
        void beforeDestruction() override;

    private:
        newui::Rect cardFor(const std::vector<newui::Rect>& tiles) const;
        void pointAt(const newui::Point& pt);
        void animate();
        bool tick();

        const std::vector<RecentDocumentEntry>& entries_;
        std::size_t count_ = 0;
        DockMetrics metrics_;
        float pointerX_ = 0.0f;
        int hovered_ = -1;
        DockSpring magnify_;
        DockSpring preview_;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
    };

    // The recent documents in the middle of the top bar (docs/shell-plan.md S8 stage 3): their snapshots newest first, centred in the
    // middle, then + (New / Open) and the caret (every recent document). The current document has an amber frame, an unsaved one an amber
    // dot. The pointer over the snapshots opens the RecentDocumentsDock (its child) that magnifies them; a click on one asks for it to be
    // opened. A painted view owned by TopBarMiddle; RecentDocumentsController gives it the entries and answers its events.
    // @reflect ignore=true
    class RecentDocumentsView : public newui::Control {
    public:
        RecentDocumentsView();

        void setEntries(std::vector<RecentDocumentEntry> entries);
        const std::vector<RecentDocumentEntry>& entries() const { return entries_; }

        // How many snapshots fit (the rest are in the caret's list), where they start and each one at rest, + and the caret: this view's space.
        std::size_t shownCount() const;
        float rowLeft() const;
        newui::Rect tileRect(std::size_t index) const;
        newui::Rect addRect() const;
        newui::Rect listRect() const;
        // The snapshot at a point of the rest row (-1 for none).
        int indexAt(const newui::Point& localPt) const;

        RecentDocumentsDock& dock() { return *dock_; }

        // A snapshot was chosen: its file. + was clicked, and the caret: the screen point below each, where its menu goes.
        newui::Delegate<RecentDocumentsView, const std::string&> onOpen;
        newui::Delegate<RecentDocumentsView, const newui::Point&> onAddMenu;
        newui::Delegate<RecentDocumentsView, const newui::Point&> onListMenu;

        void paint(BLContext& ctx) override;

    private:
        void placeDock();
        void choose(int index);

        std::vector<RecentDocumentEntry> entries_;
        DockMetrics metrics_;
        RecentDocumentsDock* dock_ = nullptr;   // owned by this
    };

    // Paints a document's snapshot into `frame` with rounded corners: covering it (a rest or magnified snapshot) or fitted in it (the
    // preview); a transparent page over a checkerboard, a file without a snapshot as a plain page.
    void paintRecentSnapshot(BLContext& ctx, const newui::Rect& frame, float corner, const BLImage& snapshot, bool cover);

}
