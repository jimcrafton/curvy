#include "curvy/ui/tools/artboardtool.h"

#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>

#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    void ArtboardTool::cancel() {
        drag_.cancel();
        BoxDragTool::cancel();
    }

    std::optional<BLBox> ArtboardTool::handleBox() const {
        const NodeRef active = context_.document.activeArtboard();
        if (busy() || !active.valid() || !canvasShown()) {
            return std::nullopt;
        }
        const BLRect rect = context_.document.artboard(active).rect;
        return BLBox(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h);
    }

    BoxHandle ArtboardTool::handleAt(const BLPoint& document) const {
        const std::optional<BLBox> box = handleBox();
        return box ? boxhandles::at(*box, document, double(context_.canvas.zoom()), false) : BoxHandle();
    }

    std::optional<NodeRef> ArtboardTool::artboardAt(const ToolEvent& event) const {
        const std::optional<NodeRef> named = context_.canvas.artboardNameAt(event.view);
        return named ? named : context_.document.artboardAt(event.document);
    }

    bool ArtboardTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !canvasShown()) {
            return false;
        }
        const BoxHandle handle = handleAt(event.document);
        const std::optional<NodeRef> under = handle.valid ? context_.document.activeArtboard() : artboardAt(event);
        if (!under) {
            return BoxDragTool::inputDown(event);
        }
        BoxDragTool::cancel();
        chooseArtboard(context_, *under);
        drag_.press(*under, handle, event);
        return true;
    }

    void ArtboardTool::inputMove(const ToolEvent& event) {
        if (drag_.pressed()) {
            drag_.move(event);
            return;
        }
        if (!BoxDragTool::busy() && (!canvasShown() || handleAt(event.document).valid || artboardAt(event))) {
            BoxDragTool::cancel();   // the mark of where a new artboard would start
            return;
        }
        BoxDragTool::inputMove(event);
    }

    void ArtboardTool::inputUp(const ToolEvent& event) {
        if (drag_.pressed()) {
            drag_.release(event);
            return;
        }
        BoxDragTool::inputUp(event);
    }

    bool ArtboardTool::keyDown(const ToolKeyEvent& event) {
        if (drag_.dragging()) {
            if (event.vk == vkEscape) {
                drag_.cancel();
                context_.say("Cancelled");
            }
            return true;
        }
        if (BoxDragTool::keyDown(event)) {
            return true;
        }
        if ((event.vk == vkDelete || event.vk == vkBackSpace) && event.mask == kmUndefined && !busy() && canvasShown()) {
            context_.runCommand("artboard.delete");
            return true;
        }
        return false;
    }

    std::optional<CursorKind> ArtboardTool::cursorAt(const ToolEvent& event) const {
        if (drag_.pressed()) {
            return drag_.cursor();
        }
        if (!BoxDragTool::busy()) {
            if (const BoxHandle handle = handleAt(event.document); handle.valid) {
                return boxhandles::cursor(handle);
            }
            if (artboardAt(event)) {
                return CursorKind::SizeAll;
            }
        }
        return CursorKind::Cross;
    }

    void ArtboardTool::finishBox(const BLBox& box) {
        const BLRect rect(std::round(box.x0), std::round(box.y0), std::round(box.x1 - box.x0), std::round(box.y1 - box.y0));
        try {
            chooseArtboard(context_, context_.document.addArtboard(rect));
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
    }

    void ArtboardTool::paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const {
        ctx.set_stroke_width(1.0);
        ctx.stroke_rect(BLRect(origin.x + box.x0 * zoom, origin.y + box.y0 * zoom, (box.x1 - box.x0) * zoom, (box.y1 - box.y0) * zoom),
                        BLRgba32(Theme::argb(Theme::current().accent)));
        const SketchDocument& document = context_.document;
        boxhandles::paintReadout(ctx, sizetext::format(document, std::round(box.x1 - box.x0)) + " \xC3\x97 " + sizetext::format(document, std::round(box.y1 - box.y0)),
                                 BLPoint(double(pointer().x), double(pointer().y)));
    }

    void ArtboardTool::paintOverlay(BLContext& ctx) const {
        BoxDragTool::paintOverlay(ctx);
        if (const std::optional<BLBox> box = handleBox()) {
            boxhandles::paint(ctx, *box, context_.canvas.toView(BLPoint(0.0, 0.0)), double(context_.canvas.zoom()), Theme::current().accent, false);
        }
        drag_.paint(ctx);
    }

    std::vector<ToolOption> ArtboardTool::options() {
        ToolOption artwork;
        artwork.id = "moveArtwork";
        artwork.label = "Artwork moves with its artboard";
        artwork.kind = ToolOption::Kind::Toggle;
        artwork.reset = 1.0;
        artwork.get = [this] { return context_.settings.artboardsMoveArtwork ? 1.0 : 0.0; };
        artwork.set = [this](double v) {
            if ((v >= 0.5) != context_.settings.artboardsMoveArtwork) {
                context_.runCommand("artboard.moveArtwork");
            }
        };
        return {artwork};
    }

}
