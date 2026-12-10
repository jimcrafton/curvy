#pragma once

#include "curvy/document/strokepreview.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy {

    // The line plots of the test-stroke strip: one line per series over the stroke's time, each scaled to its own range (the legend says which
    // line is which). A series from before the asset is a dashed grey line, the same attribute after it a coloured one.
    // @reflect ignore=true
    class StrokePlotView : public newui::SubView {
    public:
        struct Series {
            std::string name;
            std::vector<float> values;
            std::uint32_t color = 0xFFFFB454u;
            bool dashed = false;
        };

        StrokePlotView();
        void setSeries(std::vector<Series> series, double seconds);
        const std::vector<Series>& series() const { return series_; }
        void paint(BLContext& ctx) override;

    private:
        std::vector<Series> series_;
        double seconds_ = 0.0;
    };

    // The stroke the asset made, drawn with its width attribute `w` (pressure when there is none), fitted to the view.
    // @reflect ignore=true
    class StrokeSampleView : public newui::SubView {
    public:
        StrokeSampleView();
        void setGeometry(jitnodes::GeometryHandle geometry);
        // The nib width in document units that w = 1 stands for.
        void setWidthScale(double scale);
        void paint(BLContext& ctx) override;

    private:
        jitnodes::GeometryHandle geometry_;
        double widthScale_ = 8.0;
    };

    // The strip under the library graph (content in Resources/generatorPreview.newui, from docs/mockups/inputGeneratorPreview.html): pick a test
    // stroke (the last one drawn, or a made-up one), choose which attributes are plotted, and see them before and after the asset being edited, with
    // the resulting stroke drawn. The owner says which subnet is the subject and calls refresh() after the library graph changed.
    //
    // The strip is a view: it loads its content as its own child and belongs to the view it is added to (the graph area), starting hidden.
    // @reflect ignore=true
    class GeneratorPreviewStrip : public newui::SubView {
    public:
        GeneratorPreviewStrip();

        // Shows or hides the strip, lays its parent out again and, when shown, cooks the test stroke.
        void setShown(bool shown);

        // The subnet of `network` that is the asset being edited; an invalid id shows no asset (the stroke as recorded).
        void setSubject(const jitnodes::Network* network, jitnodes::NodeId subnet);
        // The stroke the "Last stroke" entry stands for (the tools hand it over when a stroke ends).
        void setLastStroke(const StrokeData& stroke);
        // Cooks the subject on the chosen test stroke again and redraws.
        void refresh();

        // What is chosen and shown, for tests.
        std::vector<std::string> strokeChoices() const;
        bool chooseStroke(const std::string& name);
        std::string chosenStroke() const { return chosen_; }
        void showAttribute(const std::string& name, bool shown);
        void showBefore(bool shown);
        const StrokePreview& preview() const { return preview_; }
        const StrokePlotView* plots() const { return plots_; }
        const std::string& message() const { return message_; }

    private:
        void fit();
        StrokeData strokeFor(const std::string& name) const;
        bool attributeShown(const std::string& name) const;

        newui::SubView* content_ = nullptr;
        newui::View* watchedParent_ = nullptr;   // the parent whose size changes fit() follows
        StrokePlotView* plots_ = nullptr;
        StrokeSampleView* sample_ = nullptr;
        newui::DropDownList* choice_ = nullptr;
        newui::Toggle* pressure_ = nullptr;
        newui::Toggle* speed_ = nullptr;
        newui::Toggle* width_ = nullptr;
        newui::Toggle* before_ = nullptr;
        StrokePreview preview_;
        StrokeData last_;
        std::string chosen_ = "Slow curve";
        std::string message_;
        const jitnodes::Network* network_ = nullptr;
        jitnodes::NodeId subnet_ = jitnodes::invalidNodeId;
        bool updating_ = false;
        bool fitting_ = false;
    };

}
