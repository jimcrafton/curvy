#pragma once

#include <newui/models.h>

#include <string>

namespace curvy {

    // The state of the workspace shell: the open ring, the held Space key and the text of the hint bar. The controller changes it;
    // the hint bar follows it.
    // @reflect ignore=true
    class WorkspaceModel : public newui::Model {
    public:
        bool documentOpen() const { return documentOpen_; }
        const std::string& documentName() const { return documentName_; }
        void setDocument(bool open, const std::string& name);
        // Unsaved changes: the top bar's amber dot after the name. Follows what the window title shows.
        bool documentUnsaved() const { return documentOpen_ && documentUnsaved_; }
        void setDocumentUnsaved(bool unsaved);

        void setRing(const std::string& title);   // "" when no ring is open
        void setSpaceDown(bool down);
        void say(const std::string& text);
        // The same in the refusal colour (an edit an animation layer refused), until the next say.
        void sayRefused(const std::string& text);
        bool hintRefused() const { return refused_; }
        // Shown at the right of the hint bar before the zoom while a document is open: where keys go ("Keying Walk"), "" for none.
        void setLayerHint(const std::string& text);
        const std::string& layerHint() const { return layerHint_; }
        void setTool(const std::string& title);   // the current tool, named at the left of the hint bar while a document is open
        void setZoom(double percent);   // shown at the right of the hint bar while a document is open

        std::string hintTool() const;
        std::string hintKeys() const;
        std::string hintInfo() const;

    private:
        void touch();

        bool documentOpen_ = false;
        std::string documentName_;
        bool documentUnsaved_ = false;
        std::string tool_ = "Select";
        std::string ring_;
        bool spaceDown_ = false;
        double zoomPercent_ = 100.0;
        std::string message_ = "Tap Space to start";
        bool refused_ = false;
        std::string layerHint_;
    };

}
