#pragma once

#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/assets/generatorpreview.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/document/librarydocument.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/controls.h>
#include <newui/delegate.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>

namespace curvy {

    // The input asset library: its document, showing that document's graph in the graph view in place of the open document's, the banner and
    // test-stroke strip that go with it, publishing, and the library.* commands. Owned by the root view; whoever owns what it is given
    // frees it first.
    // @reflect ignore=true
    class LibraryController : public newui::Controller {
    public:
        LibraryController(WorkspaceContext& context, GraphController& graph, CanvasInputController& input, DocumentsController& documents);

        void registerCommands(CommandsController& commands);

        // The graph view shows the input asset library's own graph (LibraryDocument) instead of the document's, and back. The library
        // commands (new, publish, revert, duplicate) work on the selected subnet of that graph.
        void showGraph();
        void closeGraph();
        bool graphShown() const { return shown_; }
        // Null until ensureDocument() or something that calls it.
        LibraryDocument* document() { return library_; }
        GeneratorPreviewStrip* previewStrip() { return previewStrip_; }
        void ensureDocument();
        // `what` is new, publish, revert, duplicate or restore. With an asset name (the Assets panel) it acts on that asset's subnet in the
        // library graph, made from the installed definition when there is none; without one on the subnet selected in the library graph.
        void run(const std::string& what, const std::string& assetName = std::string());
        void updateStrokesOfSelectedAsset();
        // Shows the library graph with the subnet of this input asset type selected; editInputAsset waits for the click that asked to end.
        void editInputAsset(const std::string& type);
        void showInputAsset(const std::string& type);

        // The folder of the user's input assets. Answer it before the library is first used.
        newui::Delegate<LibraryController, std::filesystem::path&> inputAssetsFolder;
        // Brings the document's instances of an asset up to the installed version (one undo step) and counts them; the last parameter
        // is the error message, left "" when it worked.
        newui::Delegate<LibraryController, const std::string&, std::size_t&, std::string&> updateInstances;
        // A library command may have changed the installed assets.
        newui::Delegate<LibraryController> onAssetsChanged;

    protected:
        void beforeDestruction() override;

    private:
        void refreshPreviewStrip();
        // The banner's marker says what is not published; its button publishes the asset LibraryDocument::publishTarget names.
        void refreshPublishState();
        void showBanner(bool shown);

        WorkspaceContext& context_;
        GraphController& graph_;
        CanvasInputController& input_;
        LibraryDocument* library_ = nullptr;   // owned by this
        bool shown_ = false;
        newui::SubView* banner_ = nullptr;   // in the graph overlay, which owns it
        newui::Label* unpublished_ = nullptr;   // the banner's marker and button
        newui::Button* publish_ = nullptr;
        GeneratorPreviewStrip* previewStrip_ = nullptr;         // the test-stroke strip under the library graph, which owns it
        StrokeData lastStroke_;                                 // the last stroke a tool recorded, for the strip's "Last stroke"
        newui::ScopedConnection libraryChanged_;     // disconnected in beforeDestruction(), before the library is freed
        newui::ScopedConnection selectionChanged_;
    };

}
