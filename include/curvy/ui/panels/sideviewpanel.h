#pragma once

#include "curvy/document/cameranode.h"
#include "curvy/document/depthplanes.h"
#include "curvy/document/floatsession.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/widgets/keydiamond.h"
#include "curvy/ui/workspace/panel.h"

#include <newui/controls.h>
#include <newui/cursor.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <blend2d/blend2d.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The active camera and the layers and groups from the side (docs/artboards-plan.md EX-26): the camera at the left, its field of view as
    // a wedge, the artboard's plane dashed and a line per layer and group at its depth, thicker where it has artwork. A plane is dragged to
    // change its depth, the camera to change its distance and an edge of the wedge to change the focal length; each drag is one undo step.
    // A press on a plane selects its layer. Shift: steps of ten; a plane near the artboard's snaps to it, unless Ctrl is held. With the
    // camera's haze on, a line shows where it starts and the planes take on its colour with their distance. With its aperture open, a line with
    // a handle under it is what the camera has in focus, dragged as a plane is (it snaps to the planes), and a band is what stays sharp.
    // @reflect ignore=true
    class SideView : public newui::SubView {
    public:
        // @reflect ignore=true
        enum class Grab { None, Plane, Camera, Focal, Focus };

        SideView(SketchDocument& document, SelectionModel& selection);
        void paint(BLContext& ctx) override;

        // What a press at a point of this view takes; `plane` is set to the layer or group for Grab::Plane.
        Grab grabAt(const newui::Point& at, NodeRef* plane = nullptr) const;
        // Where a depth (points behind the artboard's plane) is across the view.
        double xOf(double depth) const;
        // The camera's place, and the upper edge of its field of view at a depth.
        BLPoint cameraPoint() const;
        BLPoint edgeAt(double depth) const;
        // The colour (0xRRGGBB) a plane is drawn in: its label colour, mixed toward the camera's haze as far as the plane is hazed.
        std::uint32_t toneOf(const DepthPlane& plane) const;
        // The depths between which the picture is sharp to half a pixel; nothing while the aperture is closed.
        std::optional<std::array<double, 2>> sharpDepths() const;
        bool dragging() const { return session_.active(); }
        // The layer or group the selection is, or is in.
        NodeRef pickedPlane() const;

        // Why an edit was refused.
        newui::Delegate<SideView, const std::string&> onMessage;

    private:
        // How depths and heights are placed; it stays as it was for as long as a drag lasts.
        struct Range {
            double low = 0.0, high = 1.0;   // the depths at the left and right edge
            double rise = 1.0;              // view pixels per point of height
        };
        struct Extent {
            NodeRef node;
            std::optional<BLBox> box;
        };

        std::optional<Camera> camera() const;
        // Half the height, in points, that the camera sees at a depth.
        double halfSeen(const Camera& camera, double depth) const;
        Range range() const;
        BLRect area() const;
        double middle() const;
        double depthAt(double x) const;
        // `value` (points) on a multiple of a step that suits the document's unit and the scale here.
        double stepped(double value, bool coarse) const;
        void press(const newui::Point& at);
        void move(const newui::Point& at, std::uint32_t keys);
        void release();
        const std::vector<Extent>& extents(const std::vector<DepthPlane>& planes);

        SketchDocument& document_;
        SelectionModel& selection_;
        FloatSession session_;
        std::optional<Range> frozen_;
        Grab pressed_ = Grab::None;
        NodeRef pressedNode_;
        newui::Point pressAt_;
        double around_ = 0.0;        // the depth of what the pressed plane is in
        bool refused_ = false;
        std::vector<Extent> extents_;
        jitnodes::GeometryHandle extentsOf_;
    };

    // The Side view panel of the right dock (mockups docs/mockups/cameraDepth.html, look B, and docs/mockups/sideViewPanel.html;
    // Resources/sideViewPanel.newui): the Show parallax switch, a SideView, and the numbers under it to type or scrub: the active camera's
    // distance, focal length and focus, then the depth of every layer and group (the top layer first). It follows the document by itself while it
    // is expanded; the owner calls refresh() after a load. CamerasController shows it while the document has a camera.
    // @reflect ignore=true
    class SideViewPanel : public Panel {
    public:
        static constexpr float kDrawingHeight = 210.0f;
        static constexpr float kMostHeight = 480.0f;     // the height it asks for goes no further, whatever it lists
        static constexpr std::size_t kMostRows = 200;    // layers and groups listed

        // Throws std::runtime_error when Resources/sideViewPanel.newui does not load.
        SideViewPanel(SketchDocument& document, SelectionModel& selection);

        SideView& view() { return *view_; }
        newui::Button& parallaxButton() { return *parallax_; }
        void setParallaxShown(bool shown);
        void refresh();

        // The rows of layers and groups, for tests.
        std::vector<NodeRef> listed() const;
        // The text of a number, and Enter in its field. `node` is the camera (param distance, focal, focus) or a layer or group (param depth).
        std::string value(const NodeRef& node, const std::string& param) const;
        bool setValue(const NodeRef& node, const std::string& param, const std::string& text);
        newui::Label* caption(const NodeRef& node, const std::string& param) const;
        KeyDiamond* keyDiamond(const NodeRef& node, const std::string& param) const;

        // The Show parallax button was pressed: the parallax is to show, or not.
        newui::Delegate<SideViewPanel, bool> onParallaxAsked;
        // Why an edit was refused.
        newui::Delegate<SideViewPanel, const std::string&> onMessage;

    private:
        struct Row {
            NodeRef node;
            std::string param;
            int level = 0;
            KeyDiamond* key = nullptr;
            newui::Label* chip = nullptr;   // the layer's colour; none for the camera's rows
            newui::Label* caption = nullptr;
            newui::TextField* field = nullptr;
        };

        void makeRow(const NodeRef& node, const std::string& param, const std::string& name, int level, bool chip);
        void rebuildRows(const NodeRef& camera, const std::vector<DepthPlane>& planes);
        const Row* rowOf(const NodeRef& node, const std::string& param) const;
        void commit(std::size_t row);
        void bindRow(std::size_t row);
        std::string numberText(double points) const;
        std::string fieldText(const Row& row);
        // The fields and key marks again; a field with the keyboard keeps its text with `keepFocused`.
        void showValues(const std::vector<DepthPlane>& planes, bool keepFocused);
        void layoutParts();
        float valuesHeight() const;
        void themeChanged() override;

        SketchDocument& document_;
        SelectionModel& selection_;
        FloatSession scrub_;
        bool scrubRefused_ = false;
        newui::SubView* content_ = nullptr;
        newui::SubView* box_ = nullptr;
        newui::Button* parallax_ = nullptr;
        newui::SubView* drawing_ = nullptr;
        newui::SubView* values_ = nullptr;
        SideView* view_ = nullptr;
        newui::Label* more_ = nullptr;   // how many layers and groups are not listed
        std::vector<Row> rows_;
        std::size_t unlisted_ = 0;
    };

}
