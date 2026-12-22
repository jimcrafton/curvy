#include "curvy/io/drawingimport.h"

#include "curvy/document/documentmetadata.h"

#include <exception>
#include <filesystem>

namespace curvy {

    ImportedDrawing readDrawing(const FormatRegistry& formats, const std::string& path, SketchDocument& scratch, const FormatOptions& options,
                                TaskProgress& progress, const std::string& formatId) {
        ImportedDrawing drawing;
        drawing.result = formats.importFile(path, scratch, options, progress, formatId);
        if (!drawing.result.ok) {
            return drawing;
        }
        try {
            progress.check();
            drawing.items = scratch.copyItems(scratch.itemsOf(kNoNode));
            drawing.drawn = SketchDocument::copiedItemsBounds(drawing.items, drawing.x0, drawing.y0, drawing.x1, drawing.y1);
            drawing.hasMetadata = scratch.metadata() != DocumentMetadata();
            progress.check();
        } catch (const TaskCancelled&) {
            drawing.result.ok = false;
            drawing.result.cancelled = true;
        } catch (const std::exception& problem) {
            drawing.result.ok = false;
            drawing.result.problem = problem.what();
        }
        return drawing;
    }

    std::vector<NodeRef> placeDrawing(SketchDocument& document, const ImportedDrawing& drawing, const std::string& path, std::optional<BLPoint> centre) {
        float dx = 0.0f;
        float dy = 0.0f;
        if (centre && drawing.drawn) {
            dx = float(centre->x - (drawing.x0 + drawing.x1) * 0.5);
            dy = float(centre->y - (drawing.y0 + drawing.y1) * 0.5);
        }
        return document.pasteItems(drawing.items, kNoNode, dx, dy, "Place " + std::filesystem::u8path(path).filename().u8string());
    }

    IoResult importInto(const FormatRegistry& formats, const std::string& path, SketchDocument& document, const FormatOptions& options,
                        TaskProgress& progress, const std::string& formatId) {
        SketchDocument* scratch = document.createOwned<SketchDocument>();
        IoResult result = formats.importFile(path, *scratch, options, progress, formatId);
        if (result.ok) {
            try {
                document.adoptImport(*scratch, std::filesystem::u8path(path).stem().u8string());
            } catch (const std::exception& problem) {
                result.ok = false;
                result.problem = problem.what();
            }
        }
        scratch->free();
        return result;
    }

}
