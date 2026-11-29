#include "curvy/swatchescontroller.h"

#include "curvy/documentscontroller.h"
#include "curvy/paletteimagedialog.h"
#include "curvy/paletteimagemodel.h"
#include "curvy/selectionmodel.h"
#include "curvy/swatchimport.h"

#include <newui/dialogs.h>

#include <stdexcept>
#include <string>

namespace curvy {

    using namespace newui;

    SwatchesController::SwatchesController(WorkspaceContext& context, GraphController& graph, PanelsController& panels, DocumentPanel& documentPanel)
        : context_(context), graph_(graph), panels_(panels), documentPanel_(&documentPanel) {
        tab_ = std::make_unique<SwatchesTab>(context_.document, documentPanel.swatchPage());
        wireTab();
        documentPanel.layoutSwatches.set(*this, [this](float width, float height) { tab_->layoutFor(width, height); });
        // What is in use changes while shapes are drawn: it is read again when the tab is shown.
        documentPanel.swatchesShown.set(*this, [this]() { tab_->refresh(); });
        documentPanel.swatchesContentHeight.set(*this, [this]() { return tab_->contentHeight(); });
        if (SwatchPaletteController* cardSwatches = graph_.nodePanel()->swatches()) {
            wireActions(*cardSwatches);
        }
    }

    void SwatchesController::wireTab() {
        tab_->onMessage = [this](const std::string& message) { context_.model.say(message); };
        tab_->presentMenu = [this](const std::vector<PanelMenuEntry>& entries, const Point& screen) {
            if (panels_.presentMenu) {
                panels_.presentMenu(entries, screen);
            }
        };
        tab_->onImportPalette.set(*this, [this]() { importPalette(); });
        tab_->onPaletteFromImage.set(*this, [this]() { paletteFromImage(); });
        tab_->onSelectUsers.set(*this, [this](const std::vector<NodeRef>& users) { selectColorUsers(users); });
        tab_->onUse = [this](const Swatch& swatch) { applyToSelection(swatch); };
        tab_->onContentHeightChanged = [this]() {
            if (documentPanel_) {
                documentPanel_->fitHeight();
            }
        };
    }

    void SwatchesController::wireActions(SwatchPaletteController& swatches) {
        swatches.onImportPalette.set(*this, [this]() { importPalette(); });
        swatches.onPaletteFromImage.set(*this, [this]() { paletteFromImage(); });
        swatches.onSelectUsers.set(*this, [this](const std::vector<NodeRef>& users) { selectColorUsers(users); });
    }

    void SwatchesController::applyToSelection(const Swatch& swatch) {
        const NodeRef fill = graph_.view().selectionModel().fill();
        if (!fill.valid() || !context_.document.hasNode(fill)) {
            context_.model.say("Select a shape first, then use the swatch on its fill");
            return;
        }
        try {
            context_.document.setGraphFloats(fill, {{"r", swatch.r}, {"g", swatch.g}, {"b", swatch.b}, {"alpha", swatch.a}}, "Use Swatch");
            graph_.view().style().markDirty();
            context_.canvas.style().markDirty();
            if (graph_.nodePanel() != nullptr) {
                graph_.nodePanel()->show(graph_.view().selected());
            }
            context_.model.say(swatch.name.empty() ? "Fill set from the swatch" : "Fill set to " + swatch.name);
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
        }
    }

    void SwatchesController::importPalette() {
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to import into");
            return;
        }
        FileDialogOptions options;
        options.title = "Import palette";
        options.filters.push_back({"Swatch files", "*.ase;*.aco"});
        options.filters.push_back({"All Files", "*.*"});
        std::string file;
        if (!Dialog::showOpenFile(context_.frame.frameHandle(), options, file) || file.empty()) {
            return;
        }
        const SwatchImportResult result = SwatchImport::fromFile(file);
        if (!result.error.empty()) {
            context_.model.say("Could not import " + DocumentsController::fileNameOf(file) + ": " + result.error);
            return;
        }
        try {
            context_.document.importPalettes(result.palettes);
            const std::size_t count = result.colorCount();
            context_.model.say("Imported " + std::to_string(count) + (count == 1 ? " colour" : " colours") + " from " + DocumentsController::fileNameOf(file));
        } catch (const std::runtime_error& problem) {
            context_.model.say(problem.what());
        }
    }

    void SwatchesController::paletteFromImage() {
        if (!context_.model.documentOpen()) {
            context_.model.say("Nothing is open to add a palette to");
            return;
        }
        FileDialogOptions options;
        options.title = "New palette from image";
        options.filters.push_back({"Images", "*.png;*.jpg;*.jpeg;*.bmp"});
        options.filters.push_back({"All Files", "*.*"});
        std::string file;
        if (!Dialog::showOpenFile(context_.frame.frameHandle(), options, file) || file.empty()) {
            return;
        }
        PaletteImageModel choices;
        if (!choices.load(file)) {
            context_.model.say("Could not make a palette from " + DocumentsController::fileNameOf(file) + ": " + choices.error());
            return;
        }
        if (!PaletteImageDialog::run(context_.frame, choices)) {
            return;
        }
        try {
            context_.document.addPaletteFrom(choices.name(), choices.found());
            context_.model.say("Made a palette of " + std::to_string(choices.found().size()) + " colours from " + choices.fileName());
        } catch (const std::runtime_error& problem) {
            context_.model.say(problem.what());
        }
    }

    void SwatchesController::selectColorUsers(const std::vector<NodeRef>& users) {
        SelectionModel& selection = graph_.view().selectionModel();
        std::vector<NodeRef> shapes;
        for (const NodeRef& user : users) {
            const NodeRef shape = selection.find(SelectionModel::Role::Shape, user);
            shapes.push_back(shape.valid() ? shape : user);
        }
        selection.replace(shapes);
        panels_.ensureShown(DockSide::Right);
    }

}
