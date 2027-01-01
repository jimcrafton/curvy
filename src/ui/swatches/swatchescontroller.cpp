#include "curvy/ui/swatches/swatchescontroller.h"

#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/dialogs/paletteimagedialog.h"
#include "curvy/ui/dialogs/paletteimagemodel.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/swatchimport.h"

#include <newui/dialogs.h>

#include <stdexcept>
#include <string>

namespace curvy {

    using namespace newui;

    SwatchesController::SwatchesController(WorkspaceContext& context, GraphController& graph, PanelsController& panels, DocumentPanel& documentPanel)
        : context_(context), graph_(graph), panels_(panels), documentPanel_(documentPanel) {
        tab_ = new SwatchesTab(context_.document);
        documentPanel.swatchPage().addChild(tab_);
        wireTab();
        connect(documentPanel.layoutSwatches, [this](DocumentPanel&, float width, float height) {
            tab_->layoutFor(width, height);
            return SyncReturn::Handled;
        });
        // What is in use changes while shapes are drawn: it is read again when the tab is shown.
        connect(documentPanel.swatchesShown, [this](DocumentPanel&) {
            tab_->refresh();
            return SyncReturn::Handled;
        });
        connect(documentPanel.swatchesContentHeight, [this](DocumentPanel&, float& height) {
            height = tab_->contentHeight();
            return SyncReturn::Handled;
        });
        if (SwatchPaletteController* cardSwatches = graph_.nodePanel().swatches()) {
            wireActions(*cardSwatches);
        }
    }

    void SwatchesController::wireTab() {
        connect(tab_->onMessage, [this](SwatchesTab&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn::Handled;
        });
        connect(tab_->onShowMenu, [this](SwatchesTab&, const std::vector<PanelMenuEntry>& entries, const Point& screen) {
            panels_.presentMenu(entries, screen);
            return SyncReturn::Handled;
        });
        connect(tab_->onImportPalette, [this](SwatchesTab&) {
            importPalette();
            return SyncReturn::Handled;
        });
        connect(tab_->onPaletteFromImage, [this](SwatchesTab&) {
            paletteFromImage();
            return SyncReturn::Handled;
        });
        connect(tab_->onSelectUsers, [this](SwatchesTab&, const std::vector<NodeRef>& users) {
            selectColorUsers(users);
            return SyncReturn::Handled;
        });
        connect(tab_->onUse, [this](SwatchesTab&, const Swatch& swatch) {
            applyToSelection(swatch);
            return SyncReturn::Handled;
        });
        connect(tab_->onContentHeightChanged, [this](SwatchesTab&) {
            documentPanel_.fitHeight();
            return SyncReturn::Handled;
        });
    }

    void SwatchesController::wireActions(SwatchPaletteController& swatches) {
        connect(swatches.onImportPalette, [this](SwatchPaletteController&) {
            importPalette();
            return SyncReturn::Handled;
        });
        connect(swatches.onPaletteFromImage, [this](SwatchPaletteController&) {
            paletteFromImage();
            return SyncReturn::Handled;
        });
        connect(swatches.onSelectUsers, [this](SwatchPaletteController&, const std::vector<NodeRef>& users) {
            selectColorUsers(users);
            return SyncReturn::Handled;
        });
    }

    void SwatchesController::applyToSelection(const Swatch& swatch) {
        const NodeRef fill = graph_.view().selectionModel().fill();
        if (!fill.valid() || !context_.document.hasNode(fill)) {
            context_.model.say("Select a shape first, then use the swatch on its fill");
            return;
        }
        try {
            if (swatch.gradient) {
                context_.document.applyGradientSwatch({fill}, SketchDocument::LookKind::Fill, swatch);
            } else {
                std::map<std::string, float> values = {{"r", swatch.r}, {"g", swatch.g}, {"b", swatch.b}, {"alpha", swatch.a}};
                if (context_.document.node(fill).getFloat("paint") >= 0.5f) {
                    values["paint"] = 0.0f;
                }
                context_.document.setGraphFloats(fill, values, "Use Swatch");
            }
            graph_.view().style().markDirty();
            context_.canvas.style().markDirty();
            graph_.nodePanel().show(graph_.view().selected());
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
        const SwatchImportResult result = swatchimport::fromFile(file);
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
        if (!paletteimagedialog::run(context_.frame, choices)) {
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
