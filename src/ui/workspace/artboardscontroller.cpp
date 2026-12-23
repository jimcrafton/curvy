#include "curvy/ui/workspace/artboardscontroller.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/dialogs/newdocumentdialog.h"

#include <newui/color.h>
#include <newui/undostack.h>

#include <cmath>
#include <exception>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {
        struct ArtboardSize {
            const char* command;
            const char* title;
            double width, height;   // points
        };
        constexpr ArtboardSize kSizes[] = {{"artboard.new.letter", "New Letter artboard", 612.0, 792.0},
                                           {"artboard.new.a4", "New A4 artboard", 595.0, 842.0},
                                           {"artboard.new.fullhd", "New Full HD artboard", 1920.0, 1080.0},
                                           {"artboard.new.square", "New square artboard (1080)", 1080.0, 1080.0}};

        const Color kWhite(1.0f, 1.0f, 1.0f, 1.0f);
        const Color kTransparent(1.0f, 1.0f, 1.0f, 0.0f);
        const Color kDark(0x26 / 255.0f, 0x27 / 255.0f, 0x2B / 255.0f, 1.0f);
    }

    ArtboardsController::ArtboardsController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, RingsController& rings,
                                             SettingsController& settings, DocumentPanel& panel)
        : context_(context), selection_(selection), commands_(commands), rings_(rings), settingsController_(settings), panel_(panel) {
        ArtboardList& list = panel_.artboards();
        list.showMoveArtwork(context_.settings.artboardsMoveArtwork);
        connect(list.onMessage, [this](ArtboardList&, const std::string& text) {
            context_.model.say(text);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(list.onChosen, [this](ArtboardList&, const NodeRef& artboard) {
            choose(artboard);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(list.onMoveArtworkChanged, [this](ArtboardList&, bool on) {
            setMoveArtwork(on);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(list.onRenameEnded, [this](ArtboardList&) {
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(settingsController_.onApplied, [this](SettingsController&) {
            panel_.artboards().showMoveArtwork(context_.settings.artboardsMoveArtwork);
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    NodeRef ArtboardsController::target() const {
        const NodeRef primary = selection_.primary();
        return primary.valid() && context_.document.isArtboard(primary) ? primary : context_.document.activeArtboard();
    }

    BLRect ArtboardsController::targetRect() const {
        const NodeRef artboard = target();
        return artboard.valid() ? context_.document.artboard(artboard).rect : context_.document.pageRect();
    }

    void ArtboardsController::choose(const NodeRef& artboard) {
        try {
            context_.document.setActiveArtboard(artboard);
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return;
        }
        selection_.set(artboard);
        context_.model.say(objectLabel(context_.document.node(artboard)));
    }

    void ArtboardsController::showWhole(const NodeRef& artboard) {
        const BLRect rect = context_.document.artboard(artboard).rect;
        const BLRect seen = context_.canvas.visibleRect();
        if (rect.x < seen.x || rect.y < seen.y || rect.x + rect.w > seen.x + seen.w || rect.y + rect.h > seen.y + seen.h) {
            context_.canvas.zoomToFitAll();
        }
    }

    void ArtboardsController::create(double width, double height, const std::string& name) {
        try {
            const BLPoint at = context_.canvas.toDocument(rings_.commandPoint());
            const BLRect wanted(std::round(at.x - width * 0.5), std::round(at.y - height * 0.5), width, height);
            const NodeRef made = context_.document.addArtboard(context_.document.freeArtboardPlace(wanted), name);
            choose(made);
            showWhole(made);
            context_.model.say("Added " + objectLabel(context_.document.node(made)));
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not add an artboard: ") + problem.what());
        }
    }

    void ArtboardsController::createCustom() {
        const SketchDocument& document = context_.document;
        const BLRect like = targetRect();
        NewDocumentModel size;
        size.loadSetup(like.w, like.h, double(document.ppi()), document.colorMode(), PageBackground::White, document.units().length);
        size.setName("Artboard " + std::to_string(document.artboards().size() + 1));
        if (!newdocdialog::runArtboard(context_.frame, size)) {
            return;
        }
        const std::size_t mark = context_.document.undoStack().depth();
        create(size.widthPoints(), size.heightPoints(), size.name());
        if (size.background() == PageBackground::Transparent && context_.document.undoStack().depth() > mark) {
            context_.document.setArtboardBackground(context_.document.activeArtboard(), kTransparent);
            context_.document.undoStack().mergeSince(mark, "Add Artboard");
        }
    }

    void ArtboardsController::edit(const std::string& done, const std::function<void(const NodeRef&)>& change) {
        const NodeRef artboard = target();
        if (!context_.model.documentOpen() || !artboard.valid()) {
            context_.model.say("There is no artboard");
            return;
        }
        const std::string name = objectLabel(context_.document.node(artboard));
        try {
            change(artboard);
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return;
        }
        context_.model.say(done + " " + name);
    }

    void ArtboardsController::duplicate() {
        edit("Duplicated", [this](const NodeRef& artboard) {
            SketchDocument& document = context_.document;
            const BLRect rect = document.artboard(artboard).rect;
            BLRect beside = rect;
            beside.x += rect.w + SketchDocument::kArtboardGap;
            const BLRect place = document.freeArtboardPlace(beside);
            const SketchDocument::ArtboardCopy copy =
                document.duplicateArtboard(artboard, place.x - rect.x, 0.0, context_.settings.artboardsMoveArtwork);
            choose(copy.artboard);
            showWhole(copy.artboard);
        });
    }

    void ArtboardsController::remove() {
        const NodeRef artboard = target();
        const bool selected = selection_.contains(artboard);
        edit("The artwork stays. Deleted", [&](const NodeRef& node) {
            context_.document.removeArtboard(node);
            if (selected) {
                selection_.clear();
            }
        });
    }

    void ArtboardsController::nextBackground() {
        edit("Changed the background of", [this](const NodeRef& artboard) {
            const Color now = context_.document.artboard(artboard).background;
            context_.document.setArtboardBackground(artboard, now == kWhite ? kTransparent : now.a <= 0.0f ? kDark : kWhite);
        });
    }

    void ArtboardsController::setMoveArtwork(bool on) {
        context_.settings.artboardsMoveArtwork = on;
        settingsController_.save();
        panel_.artboards().showMoveArtwork(on);
        context_.model.say(on ? "Artwork moves with its artboard" : "Artboards move without the artwork on them");
    }

    void ArtboardsController::registerCommands() {
        const auto add = [this](const char* id, const char* title, std::function<void()> run) -> CommandRegistry::Entry& {
            CommandRegistry::Entry& entry = commands_.add(*this, id, title, "Artboards", std::move(run));
            entry.enabled = [this] { return context_.model.documentOpen(); };
            return entry;
        };
        add("doc.newArtboard", "New artboard", [this] { rings_.openRingAt("ring.newArtboard", rings_.commandPoint()); });
        for (const ArtboardSize& size : kSizes) {
            add(size.command, size.title, [this, &size] { create(size.width, size.height); });
        }
        add("artboard.new.same", "New artboard, the size of the active one", [this] {
            const BLRect rect = targetRect();
            create(rect.w, rect.h);
        });
        add("artboard.new.custom", "New artboard of any size...", [this] { createCustom(); });
        add("artboard.fitToArt", "Fit the artboard to its artwork",
            [this] { edit("Fitted", [this](const NodeRef& artboard) { context_.document.fitArtboardToArt(artboard); }); });
        add("artboard.duplicate", "Duplicate the artboard", [this] { duplicate(); });
        add("artboard.rename", "Rename the artboard", [this] {
            const NodeRef artboard = target();
            onListRequested(*this);
            panel_.artboards().beginRename(artboard);
        });
        add("artboard.orientation", "Turn the artboard (portrait / landscape)",
            [this] { edit("Turned", [this](const NodeRef& artboard) { context_.document.turnArtboard(artboard); }); });
        add("artboard.background", "Artboard background: white, transparent, dark", [this] { nextBackground(); });
        add("artboard.delete", "Delete the artboard", [this] { remove(); });
        CommandRegistry::Entry& moves =
            commands_.add(*this, "artboard.moveArtwork", "Artwork moves with its artboard", "Artboards", [this] { setMoveArtwork(!context_.settings.artboardsMoveArtwork); });
        moves.checked = [this] { return context_.settings.artboardsMoveArtwork; };
    }

}
