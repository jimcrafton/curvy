#pragma once

#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <string>

namespace curvy {

    // The Node panel's section for the points of a shape (docs/mockups/nodePanelPoints.html, Resources/nodePanelPoints.newui): the edits its edit
    // node holds with Clear, a warning when they were made on another number of points, and Make path for a shape that is no path. It reads the
    // document each time it shows.
    // @reflect ignore=true
    class PointsSection : public newui::SubView {
    public:
        // Throws std::runtime_error when Resources/nodePanelPoints.newui does not load.
        explicit PointsSection(SketchDocument& document);

        // Shows the shape this node belongs to; the section hides when it has nothing to say about it.
        void show(const NodeRef& node);

        std::string editsText() const { return editRow_->isVisible() ? edits_->text() : std::string(); }
        std::string warningText() const { return warnRow_->isVisible() ? warning_->text() : std::string(); }
        bool offersPath() const { return isVisible() && pathRow_->isVisible(); }
        newui::Button& clearButton() { return *clear_; }
        newui::Button& makePathButton() { return *makePath_; }

        newui::Delegate<PointsSection> onEdited;
        newui::Delegate<PointsSection, const NodeRef&> onMakePathRequested;

    private:
        void fitHeight();

        SketchDocument& document_;
        NodeRef node_;
        NodeRef edit_;
        newui::SubView* content_ = nullptr;
        newui::View* editRow_ = nullptr;
        newui::View* warnRow_ = nullptr;
        newui::View* pathRow_ = nullptr;
        newui::Label* edits_ = nullptr;
        newui::Label* warning_ = nullptr;
        newui::Label* kind_ = nullptr;
        newui::Button* clear_ = nullptr;
        newui::Button* makePath_ = nullptr;
    };

}
