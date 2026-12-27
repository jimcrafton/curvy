#include "curvy/ui/workspace/fontscontroller.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/settingscontroller.h"

#include <newui/rootview.h>

#include <algorithm>
#include <exception>
#include <optional>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kBeside = 16.0f;   // between the texts and the card

    }

    FontsController::FontsController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, SettingsController& settings,
                                     FontCard& card)
        : context_(context), settings_(settings), card_(card) {
        connect(card_.onPreview, [this](FontCard&, const std::string& font) {
            preview(font);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onChosen, [this](FontCard&, const std::string& font) {
            keep(font);
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onDismissed, [this](FontCard&) {
            cancel();
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onFavouritesChanged, [this](FontCard&, const std::vector<std::string>& favourites) {
            context_.settings.favouriteFonts = favourites;
            settings_.save();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.searchField().onLostFocus, [this](View&) {
            context_.loop.post(this, [this] { followFocus(); });
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(selection.onChanged, [this](Model&) {
            cancel();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(commands.onBeforeCommand, [this](CommandsController&, const std::string& command) {
            if (command.compare(0, 5, "view.") != 0) {
                cancel();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void FontsController::beforeDestruction() {
        context_.loop.cancelPosts(this);
        Controller::beforeDestruction();
    }

    void FontsController::pickFor(const std::vector<NodeRef>& texts) {
        SketchDocument& document = context_.document;
        cancel();
        std::vector<NodeRef> nodes;
        for (const NodeRef& text : texts) {
            nodes.push_back(document.textNodeOf(text));
        }
        std::optional<BLBox> around;
        for (const std::optional<BLBox>& box : document.itemBoxes(texts)) {
            if (box && around) {
                around = BLBox((std::min)(around->x0, box->x0), (std::min)(around->y0, box->y0), (std::max)(around->x1, box->x1), (std::max)(around->y1, box->y1));
            } else if (box) {
                around = box;
            }
        }
        const float width = card_.bounds().width();
        const float room = context_.canvas.getClientBounds().width();
        Point at(room, kBeside);   // the card keeps itself inside the canvas
        if (around) {
            const BLPoint left = context_.canvas.toView(BLPoint(around->x0, around->y0));
            const BLPoint right = context_.canvas.toView(BLPoint(around->x1, around->y0));
            at.y = float(left.y);
            if (float(right.x) + kBeside + width <= room) {
                at.x = float(right.x) + kBeside;
            } else if (float(left.x) - kBeside - width >= 0.0f) {
                at.x = float(left.x) - kBeside - width;
            }
        }
        open("Font", std::move(nodes), "Set Font", at);
    }

    void FontsController::replace(const std::string& font) {
        cancel();
        if (!context_.canvas.canEditArtwork()) {
            context_.model.say("The artwork cannot be edited in this view");
            return;
        }
        open("Replace " + font, context_.document.textNodesIn(font), "Replace Font", Point(context_.canvas.getClientBounds().width(), kBeside));
    }

    void FontsController::open(const std::string& title, std::vector<NodeRef> nodes, const std::string& description, const Point& at) {
        SketchDocument& document = context_.document;
        if (nodes.empty()) {
            context_.model.say("No text to give a font");
            return;
        }
        for (const NodeRef& node : nodes) {
            before_.emplace_back(node, document.node(node).getString("font"));
        }
        description_ = description;
        wasModified_ = document.isModified();
        steps_ = document.undoStack().depth();
        FontCard::Offer offer;
        offer.title = title;
        offer.font = before_.front().second;
        for (const SketchDocument::UsedFont& used : document.usedFonts()) {
            offer.document.push_back(used.name);
        }
        offer.recent = context_.settings.recentFonts;
        offer.favourites = context_.settings.favouriteFonts;
        card_.open(std::move(offer), at);
    }

    void FontsController::preview(const std::string& font) {
        if (before_.empty()) {
            return;
        }
        if (font.empty()) {
            putBack();
            return;
        }
        std::vector<NodeRef> nodes;
        for (const auto& [node, was] : before_) {
            if (context_.document.hasNode(node)) {
                nodes.push_back(node);
            }
        }
        context_.document.setTextNodesFontLive(nodes, font);
    }

    void FontsController::putBack() {
        SketchDocument& document = context_.document;
        bool changed = false;
        for (const auto& [node, was] : before_) {
            if (document.hasNode(node) && document.node(node).getString("font") != was) {
                document.setTextNodesFontLive({node}, was);
                changed = true;
            }
        }
        if (changed && !wasModified_ && document.undoStack().depth() == steps_) {
            document.markUnmodified();
        }
    }

    void FontsController::cancel() {
        if (before_.empty()) {
            return;
        }
        card_.close();
        putBack();
        before_.clear();
    }

    void FontsController::drop() {
        card_.close();
        before_.clear();
    }

    void FontsController::keep(const std::string& font) {
        SketchDocument& document = context_.document;
        std::vector<NodeRef> nodes;
        for (const auto& [node, was] : before_) {
            if (document.hasNode(node) && was != font) {
                nodes.push_back(node);
            }
        }
        const std::string description = description_;
        cancel();
        try {
            if (!nodes.empty()) {
                document.setTextNodesFont(nodes, font, description);
            }
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return;
        }
        context_.settings.addRecentFont(font);
        settings_.save();
        context_.model.say("Font: " + font + (nodes.size() > 1 ? ", " + std::to_string(nodes.size()) + " texts" : std::string()));
    }

    void FontsController::followFocus() {
        if (!card_.isOpen() || card_.hasKeyboard()) {
            return;
        }
        const RootView* root = card_.rootView();
        if (root != nullptr && root->focusedSubView() == &context_.canvas) {
            card_.takeKeyboard();
        } else {
            cancel();
        }
    }

}
