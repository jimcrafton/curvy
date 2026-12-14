#include "curvy/ui/workspace/scrubscontroller.h"

#include "curvy/document/scrubtags.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/ui/workspace/scrubdesigner.h"

#include <jitnodes/graph/network.h>
#include <newui/automation.h>
#include <newui/rootview.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <vector>

namespace curvy {

    using namespace newui;

    ScrubsController::ScrubsController(WorkspaceContext& context, GraphView& graph, CommandsController& commands)
        : context_(context), graph_(graph), commands_(commands), scrubs_(jitnodes::NodeRegistry::instance()) {
        setScriptScrubsHost(this);
    }

    void ScrubsController::beforeDestruction() {
        clearScriptScrubsHost(this);
        newui::Controller::beforeDestruction();
    }

    void ScrubsController::scrubsChanged() {
        const std::string path = commands_.userFilePath("scrubs.json5");
        if (!path.empty() && !scrubs_.saveOverrides(path)) {
            context_.log.add(Severity::error, "scrubs", "cannot save " + path);
        }
        context_.document.setScrubTypes(scrubs_.shared());
    }

    void ScrubsController::loadScrubs(const std::string& path) {
        const std::string file = path.empty() ? (executableDirectory() / "Resources" / "scrubs.json5").u8string() : path;
        scrubs_.load(file);
        scrubs_.loadOverrides(commands_.userFilePath("scrubs.json5"));
        context_.document.setScrubTypes(scrubs_.shared());
        for (const ScrubSet::Problem& problem : scrubs_.problems()) {
            context_.log.add(problem.warning ? Severity::warning : Severity::error, "scrubs",
                             problem.type.empty() ? problem.message : problem.type + " " + problem.message);
        }
    }

    void ScrubsController::registerScrubCommands() {
        if (!context_.commands.has("scrubs.reload")) {
            commands_.add(*this, "scrubs.reload", "Read the scrub keys again", "Rings", [this] {
                loadScrubs();
                context_.model.say("Scrub keys read again");
            });
        }
        if (!context_.commands.has("scrubs.designer")) {
            commands_.add(*this, "scrubs.designer", "Design the scrub keys", "Rings", [this] { openScrubDesigner(); });
        }
    }

    void ScrubsController::openScrubDesigner() {
        if (scrubFrame_ == nullptr) {
            buildScrubDesigner();
        }
        if (!scrubFrame_->isVisible()) {
            scrubDesigner_->model().start(scrubs_);
            const Rect owner = context_.frame.windowRect();
            if (!owner.empty()) {
                scrubFrame_->moveTo(Rect(owner.left() + 60.0f, owner.top() + 60.0f, 1180.0f, 760.0f));
            }
        }
        showShapeAdds();
        scrubFrame_->show();
    }

    void ScrubsController::showShapeAdds() {
        const NodeRef shape = graph_.selectionModel().primary();
        if (!shape.valid() || !context_.document.hasNode(shape)) {
            scrubDesigner_->setShapeAdds(std::nullopt, {});
            return;
        }
        std::vector<std::string> rows;
        for (const ScrubEntry& entry : ownScrubEntries(context_.document, shape)) {
            const jitnodes::Node& node = context_.document.node(entry.node);
            rows.push_back(std::string(1, entry.key) + "  " + entry.label + "  (" + node.name() + ", " + node.typeName() + ")");
        }
        scrubDesigner_->setShapeAdds(context_.document.node(shape).name(), rows);
    }

    void ScrubsController::useScrubs(const ScrubSet& scrubs) {
        scrubs_ = scrubs;
        scrubsChanged();
    }

    void ScrubsController::buildScrubDesigner() {
        scrubFrame_ = createOwned<ToolFrame>();
        scrubFrame_->setTitle("Scrub keys");
        scrubFrame_->setBounds(Rect(0.0f, 0.0f, 1180.0f, 760.0f));
        scrubFrame_->setMinimumSize(Size(900.0f, 600.0f));
        scrubFrame_->setActivatesOnClick(true);   // its fields and the sample take keystrokes
        if (context_.frame.frameHandle() == nullptr || !scrubFrame_->initialize(context_.frame.frameHandle())) {
            throw std::runtime_error("ScrubsController: the scrub designer window could not be created (the main window does not exist yet)");
        }
#ifdef CURVY_GUI_AUTOMATION
        scrubFrame_->rootView().setName("scrubDesignerRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(scrubFrame_->rootView());
#endif
        scrubDesigner_ = new ScrubDesigner(jitnodes::NodeRegistry::instance());
        scrubFrame_->rootView().addChild(scrubDesigner_);
        connect(scrubFrame_->rootView().onSizeChanged, [this](View&, const Size& size) {
            scrubDesigner_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Handled;
        });
        const Rect client = scrubFrame_->rootView().getClientBounds();
        scrubDesigner_->setBounds(Rect(0.0f, 0.0f, client.width(), client.height()));
        connect(scrubDesigner_->onSave, [this](ScrubDesigner&) {
            saveScrubDesign();
            return SyncReturn::Handled;
        });
        connect(scrubDesigner_->onRevert, [this](ScrubDesigner&) {
            scrubDesigner_->model().start(scrubs_);
            scrubDesigner_->say("Back to the scrub keys in use");
            return SyncReturn::Handled;
        });
        connect(scrubDesigner_->onShowFile, [this](ScrubDesigner&) {
            const std::string path = commands_.userFilePath("scrubs.json5");
            context_.log.add(Severity::info, "scrubs", (path.empty() ? std::string("your scrub file") : path) + ":\n" +
                                                          scrubDesigner_->model().draft().overridesToText());
            scrubDesigner_->say(path.empty() ? "This window keeps no scrub file; the draft is in the message log" : "The draft's file is in the message log");
            return SyncReturn::Handled;
        });
        connect(scrubDesigner_->onSaveDefault, [this](ScrubDesigner&) {
            scrubDesigner_->say(saveDefaultScrubs());
            return SyncReturn::Handled;
        });
    }

    void ScrubsController::saveScrubDesign() {
        if (scrubDesigner_ == nullptr) {
            return;
        }
        scrubs_ = scrubDesigner_->model().draft();
        scrubsChanged();
        scrubDesigner_->model().markSaved();
        scrubDesigner_->say("Saved");
    }

    std::string ScrubsController::saveDefaultScrubs() {
#if defined(CURVY_SOURCE_DIR) && !defined(NDEBUG)
        const std::filesystem::path file = std::filesystem::u8path(CURVY_SOURCE_DIR) / "Resources" / "scrubs.json5";
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << scrubDesigner_->model().draft().toText();
        return out ? "Wrote " + file.u8string() + "; your own changes are in it now, and stay in your file too" : "cannot write " + file.u8string();
#else
        return "Save as default is only in a developer build";
#endif
    }

    void ScrubsController::notification(Component& component, Operation operation) {
        if (operation == Operation::Removing && &component == scrubFrame_) {
            scrubDesigner_ = nullptr;   // it went with the window's views
            scrubFrame_ = nullptr;
        }
        Controller::notification(component, operation);
    }

}
