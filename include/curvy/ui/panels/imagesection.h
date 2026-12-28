#pragma once

#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/segmentedcontrol.h>
#include <newui/subview.h>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>

namespace curvy {

    // The Node panel's section for an image (docs/mockups/nodePanelImage.html, Resources/nodePanelImage.newui): its picture, where that is kept,
    // a missing one with Relink, the opacity, the smoothing and the crop. It reads the document each time it shows; every edit is one undo step.
    // @reflect ignore=true
    class ImageSection : public newui::SubView {
    public:
        enum Value : std::size_t { Opacity, CropLeft, CropTop, CropRight, CropBottom, kValues };

        // Throws std::runtime_error when Resources/nodePanelImage.newui does not load.
        explicit ImageSection(SketchDocument& document);

        // Shows this image; for anything else the section hides.
        void show(const NodeRef& image);
        const NodeRef& image() const { return image_; }

        // What the controls do, for them and for tests. A slider's value in percent, recording nothing while it moves; finishSlide() makes one
        // undo step of it.
        void slide(Value which, double percent);
        void finishSlide();
        void setSmoothing(bool on);

        std::string fileText() const { return file_->text(); }
        std::string storeText() const { return store_->text(); }
        std::string missingText() const { return missingRow_->isVisible() ? missing_->text() : std::string(); }
        newui::Slider& slider(Value which) { return *sliders_.at(which); }
        newui::Button& embedButton() { return *embed_; }
        newui::Button& relinkButton() { return *relink_; }
        newui::Button& replaceButton() { return *replace_; }

        newui::Delegate<ImageSection> onEdited;
        newui::Delegate<ImageSection> onReplaceRequested;
        newui::Delegate<ImageSection> onRelinkRequested;
        newui::Delegate<ImageSection> onEmbedRequested;
        newui::Delegate<ImageSection, const std::string&> onRefused;

    private:
        void fitHeight();
        void showValue(Value which, double percent);

        SketchDocument& document_;
        NodeRef image_;
        newui::SubView* content_ = nullptr;
        newui::Label* file_ = nullptr;
        newui::Label* store_ = nullptr;
        newui::View* missingRow_ = nullptr;
        newui::Label* missing_ = nullptr;
        newui::Button* replace_ = nullptr;
        newui::Button* embed_ = nullptr;
        newui::Button* relink_ = nullptr;
        newui::SegmentedControl* smooth_ = nullptr;
        std::array<newui::Slider*, kValues> sliders_{};
        std::array<newui::Label*, kValues> values_{};
        std::optional<jitnodes::GraphSnapshot> slideBefore_;   // while a slider moves
        std::string slideName_;
        bool updating_ = false;
    };

}
