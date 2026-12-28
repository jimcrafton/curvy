#include "curvy/ui/workspace/imagescontroller.h"

#include <newui/dialogs.h>

#include <exception>
#include <filesystem>

namespace curvy {

    using namespace newui;

    ImagesController::ImagesController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands)
        : context_(context), selection_(selection), commands_(commands) {}

    std::vector<NodeRef> ImagesController::selected() {
        return selection_.document() == &context_.document ? context_.document.imagesAmong(selection_.items()) : std::vector<NodeRef>();
    }

    void ImagesController::registerCommands() {
        const auto any = [this] { return !context_.document.isLocked() && !selected().empty(); };
        commands_.add(*this, "image.replace", "Replace the picture of an image...", "Object", [this] { replace(); }).enabled = any;
        commands_.add(*this, "image.relink", "Find the missing file of an image...", "Object", [this] { relink(); }).enabled = any;
        commands_.add(*this, "image.embed", "Embed a linked picture in the document", "Object", [this] { embed(); }).enabled = any;
    }

    std::string ImagesController::askPicture(const std::string& title) {
        FileDialogOptions options;
        options.title = title;
        options.filters.push_back({"Pictures", pictures::filePatterns()});
        options.filters.push_back({"All Files", "*.*"});
        std::string file;
        return Dialog::showOpenFile(context_.frame.frameHandle(), options, file) ? file : std::string();
    }

    void ImagesController::replace(const std::string& file) {
        SketchDocument& document = context_.document;
        const std::vector<NodeRef> images = selected();
        if (images.empty()) {
            context_.model.say("Select an image to replace its picture");
            return;
        }
        const std::string chosen = file.empty() ? askPicture("Replace the picture") : file;
        if (chosen.empty()) {
            return;
        }
        const bool linked = !document.node(document.imageNodeOf(images.front())).getString("file").empty();
        const std::string name = std::filesystem::u8path(chosen).filename().u8string();
        try {
            std::string problem;
            const PictureHandle picture = linked ? pictures::link(chosen, &problem) : pictures::embed(chosen, &problem);
            if (picture == nullptr) {
                context_.model.say("Could not read " + name + ": " + problem);
                return;
            }
            document.setImagePicture(images, picture);
            context_.model.say("Shows " + name);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Cannot replace the picture: ") + problem.what());
        }
        onEdited(*this);
    }

    void ImagesController::relink(const std::string& file) {
        SketchDocument& document = context_.document;
        std::string missing;
        std::vector<NodeRef> lost;
        for (const NodeRef& image : selected()) {
            if (!document.missingPictureOf(image).empty()) {
                lost.push_back(image);
                if (missing.empty()) {
                    missing = document.node(document.imageNodeOf(image)).getString("file");
                }
            }
        }
        if (lost.empty()) {
            context_.model.say("No picture is missing in what is selected");
            return;
        }
        if (missing.empty()) {   // embedded bytes that are gone: another file takes their place
            replace(file);
            return;
        }
        const std::string wanted = std::filesystem::u8path(missing).filename().u8string();
        const std::string chosen = file.empty() ? askPicture("Find " + wanted) : file;
        if (chosen.empty()) {
            return;
        }
        try {
            std::string problem;
            const PictureHandle picture = pictures::link(chosen, &problem);
            if (picture == nullptr) {
                context_.model.say("Could not read " + std::filesystem::u8path(chosen).filename().u8string() + ": " + problem);
                return;
            }
            const std::size_t count = document.relinkImages(missing, picture);
            context_.model.say("Linked " + std::to_string(count) + (count == 1 ? " image to " : " images to ") + picture->name());
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Cannot relink: ") + problem.what());
        }
        onEdited(*this);
    }

    void ImagesController::embed() {
        try {
            const std::size_t count = context_.document.embedImages(selected());
            context_.model.say(count == 0 ? "No linked picture to embed in what is selected"
                                          : "Embedded " + std::to_string(count) + (count == 1 ? " picture" : " pictures"));
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Cannot embed: ") + problem.what());
        }
        onEdited(*this);
    }

}
