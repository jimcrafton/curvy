#pragma once

#include "curvy/base/backgroundtask.h"
#include "curvy/base/colorspace.h"
#include "curvy/base/framerange.h"
#include "curvy/document/artboardnode.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/documentmetadata.h"
#include "curvy/document/graphdocument.h"
#include "curvy/document/guides.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/picture.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/document/textlayout.h"
#include "curvy/document/textpath.h"
#include "curvy/document/tracelayer.h"
#include "curvy/document/transformtarget.h"
#include "curvy/base/units.h"
#include "curvy/document/viewstate.h"

#include <jitnodes/graph/instanceNode.h>
#include <jitnodes/graph/pathLinks.h>
#include <newui/color.h>
#include <newui/delegate.h>

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace json5 {
    class builder;
}

namespace curvy {

    struct ScrubEntry;
    class PathPoints;
    class SelectionModel;

    // The format version a .curvy file is written in (5: the page is an artboard, a node of the graph).
    inline constexpr int kCurvyFileVersion = 5;

    // The generator types addShape makes, and the name a person sees for each ("Rectangle"); shapeTitle is empty for another type.
    const std::vector<std::string>& shapeTypes();
    std::string shapeTitle(const std::string& type);

    // A vector document: the graph of GraphDocument (its layers, groups, objects and artboards are nodes) plus the colour mode, units,
    // palettes and the trace layer.
    // @reflect ignore=true
    class SketchDocument : public GraphDocument {
    public:
        SketchDocument();

        // ---- Artboards ----
        // docs/artboards-plan.md EX-20. An artboard is a node of the root graph (ArtboardNode): a named rectangle, background and bleed that a
        // render or an export shows of the shared artwork. A document has at least one; its parameters are keyed and driven like any node's.
        // Each change below is one undo step. A node that is not an artboard throws std::runtime_error, and so does a locked document.
        // The artboards in page order.
        std::vector<NodeRef> artboards() const;
        // The artboard's values at the current time.
        Artboard artboard(const NodeRef& node) const;
        // The artboard under a document point, the last in page order (drawn on top) where they overlap.
        std::optional<NodeRef> artboardAt(const BLPoint& at) const;
        bool isArtboard(const NodeRef& node) const { return node.scope == 0 && artboards::isArtboard(network(), node.id); }
        // Adds one after the others, white and without bleed; an empty name gives "Artboard <n>". The size is made at least 1 x 1 point.
        // The active artboard stays.
        NodeRef addArtboard(const BLRect& rect, const std::string& name = std::string());
        // Refused (std::runtime_error) for the last artboard. When it was the active one, the first becomes active.
        void removeArtboard(const NodeRef& node);
        // What people see is objectLabel(); the node is named after it as renameObject does. Refused for a blank name.
        void renameArtboard(const NodeRef& node, const std::string& name);
        // The page order; `order` must name every artboard once.
        void reorderArtboards(const std::vector<NodeRef>& order);
        // These three write the values that differ as any parameter edit (writeGraphFloat): a keyed one gets a key at the current time.
        void setArtboardRect(const NodeRef& node, const BLRect& rect);
        void setArtboardBackground(const NodeRef& node, const newui::Color& color);
        void setArtboardBleed(const NodeRef& node, double bleed);
        // EX-22. The items directly in a layer (whole groups, not what is in them) whose middle lies on the artboard at the current time,
        // locked ones too. One that draws nothing has no middle and is on no artboard.
        std::vector<NodeRef> artworkOn(const NodeRef& node);
        // Moves the artboard, and with `withArtwork` what artworkOn gives except locked items, by their object transforms. Refused, and
        // nothing changed, when a value is driven by an expression or its animation layer cannot take it.
        void moveArtboard(const NodeRef& node, double dx, double dy, bool withArtwork = true);
        struct ArtboardCopy {
            NodeRef artboard;
            std::vector<NodeRef> artwork;   // the copied items, as DuplicateResult::copies
        };
        // A copy named "<name> copy", last in page order, with its keys and expressions; `withArtwork` as moveArtboard.
        ArtboardCopy duplicateArtboard(const NodeRef& node, double dx, double dy, bool withArtwork = true);
        // Makes it the box of the artwork on it, out to whole points. Refused without artwork.
        void fitArtboardToArt(const NodeRef& node);
        // Swaps its width and height; its top left and the artwork stay.
        void turnArtboard(const NodeRef& node);
        // `rect`, moved right past every artboard it would overlap.
        BLRect freeArtboardPlace(BLRect rect) const;
        static constexpr double kArtboardGap = 60.0;   // between artboards placed side by side (points)
        // The artboard "the page" means everywhere. Kept with the view: saved, but no undo step and not a modification.
        NodeRef activeArtboard() const;
        void setActiveArtboard(const NodeRef& node);
        // Fired by setActiveArtboard when another one became active.
        newui::Delegate<SketchDocument> onActiveArtboardChanged;

        // ---- Cameras ----
        // docs/artboards-plan.md EX-25. A camera is a node of the root graph (CameraNode) that frames part of one artboard for a render. A
        // document has none until one is added. Each change below is one undo step; a node that is not a camera throws std::runtime_error.
        std::vector<NodeRef> cameras() const;
        // The camera's values at the current time.
        Camera camera(const NodeRef& node) const;
        bool isCamera(const NodeRef& node) const { return node.scope == 0 && cameras::isCamera(network(), node.id); }
        // Adds one that frames `artboard` exactly; an empty name gives "Camera <n>". The active camera stays, unless it is the first.
        NodeRef addCamera(const NodeRef& artboard, const std::string& name = std::string());
        void removeCamera(const NodeRef& node);
        void renameCamera(const NodeRef& node, const std::string& name);
        // Points it at another artboard; its centre keeps its numbers.
        void setCameraArtboard(const NodeRef& node, const NodeRef& artboard);
        // The centre is in points from the artboard's top left. Writes the values that differ as setArtboardRect does.
        void setCameraFraming(const NodeRef& node, const BLPoint& centre, double zoom, double rotation, const std::string& description = "Move Camera");
        void setCameraOutside(const NodeRef& node, CameraOutside outside);
        // How far the camera is from the artboard's plane and its focal length, in points and at least 1 each (std::runtime_error).
        void setCameraLens(const NodeRef& node, double distance, double focal, const std::string& description = "Camera Lens");
        // Writes the values of its haze that differ, as one undo step. The density and the start are at least 0 (std::runtime_error).
        void setCameraHaze(const NodeRef& node, const CameraHaze& haze, const std::string& description = "Camera Haze");
        // Writes the values of its focus that differ, as one undo step. The distance, the aperture and the level are at least 0, the blades 0 or 3 to
        // 12 (std::runtime_error).
        void setCameraFocus(const NodeRef& node, const CameraFocus& focus, const std::string& description = "Camera Focus");
        // Writes the values of its shutter that differ, as one undo step. The angle is 0 to 360, the samples 2 to 64, the phase -0.5 to 0.5
        // (std::runtime_error).
        void setCameraShutter(const NodeRef& node, const CameraShutter& shutter, const std::string& description = "Camera Shutter");
        // Focuses it this far away (at least 0), as one undo step. With auto-key on, or keys on its focus, the time gets a key whatever the
        // distance was. Throws std::runtime_error when an expression drives the focus or the animation layer refuses it.
        void focusCameraAt(const NodeRef& node, double distance);
        // The depth of the topmost shape the camera sees at a document point of the artboard's plane, or within `tolerance` points of its stroke.
        std::optional<double> depthSeenAt(const NodeRef& node, const BLPoint& at, double tolerance);
        // Why the framing cannot be given now, "" when it can.
        std::string refuseCameraFraming(const NodeRef& node, const BLPoint& centre, double zoom, double rotation);
        // The picture the document's render node makes through the camera, in pixels.
        BLSizeI outputSize(const NodeRef& camera) const;
        // What the camera sees in that picture, as cameras::frame.
        std::array<BLPoint, 4> cameraFrame(const NodeRef& node) const;
        // The camera a render shows when its source is Auto; not valid when the document has none. Kept with the view as activeArtboard.
        NodeRef activeCamera() const;
        void setActiveCamera(const NodeRef& node);
        newui::Delegate<SketchDocument> onActiveCameraChanged;
        // What the document's render node draws to disk: an artboard or a camera, or (not valid) Auto. One undo step.
        NodeRef renderSource() const;
        void setRenderSource(const NodeRef& source);

        // True when the root graph holds nothing but artboards and cameras: no layer, no render node.
        bool graphIsEmpty() const;

        // The page is the active artboard at the current time, in points (1/72 in); ppi is the pixel density used when exporting or previewing.
        BLRect pageRect() const { return page().rect; }
        float pageWidth() const { return float(page().rect.w); }
        float pageHeight() const { return float(page().rect.h); }
        // Whether a document point lies on the page, its edges included.
        bool onPage(const BLPoint& at) const { return page().contains(at); }
        float ppi() const { return ppi_; }
        // Resizes the active artboard, its top-left stays. Sizes are made at least 1 point. One undo step.
        void setPageSize(float width, float height);
        void setPpi(float ppi);

        // The units the document is worked in (rulers, dimension labels, parameter rows, typed bare numbers), saved with the file. Geometry stays
        // in points and degrees whatever they are, so changing them changes only how numbers are shown. Like the page size it is the document's
        // setup: not undoable, but it marks the document modified and repaints.
        const DocumentUnits& units() const { return units_; }
        void setUnits(const DocumentUnits& units);

        // The page's fill: opaque white by default. A color with alpha 0 is a transparent page, drawn as a checkerboard.
        newui::Color pageColor() const { return page().background; }
        void setPageColor(const newui::Color& color);
        bool pageTransparent() const { return pageColor().a <= 0.0f; }

        // RGB or CMYK; other spaces are ignored.
        ColorSpace colorMode() const { return colorMode_; }
        void setColorMode(ColorSpace mode);

        const std::string& name() const { return name_; }
        void setName(const std::string& name);

        // ---- Metadata ----
        // docs/io-plan.md MD-1. Each edit below is one undo step named after the field and marks the document modified; an edit that
        // changes nothing is not a step. Empty names in a list are dropped. created and modified are set by save() only, never by an edit
        // or its undo.
        const DocumentMetadata& metadata() const { return metadata_; }
        enum class MetadataText { Title, Description, Copyright, Licence };
        void setMetadataText(MetadataText field, const std::string& value);
        void setAuthors(const std::vector<std::string>& authors);
        void setKeywords(const std::vector<std::string>& keywords);
        // Adds the field, or changes the one with this name in its place. std::invalid_argument for an empty name or a value that is not
        // of the type (normalisedFieldValue); the value is stored in the type's form.
        void setCustomField(const std::string& name, MetadataFieldType type, const std::string& value);
        // std::invalid_argument when there is no field of that name.
        void removeCustomField(const std::string& name);
        // nullopt clears it; std::invalid_argument for a location locationProblem refuses.
        void setLocation(const std::optional<GeoLocation>& location);
        // For a reader filling a new document (an import, docs/io-plan.md IO-4a): all of it, created and modified as given, no undo step.
        // Empty list entries are dropped and a location locationProblem refuses is left out; marks the document modified.
        void installMetadata(const DocumentMetadata& metadata);
        // The format version and the curvy version of the file the document was last read from or saved to; 0 and empty when it has none.
        int savedFormatVersion() const { return savedFormatVersion_; }
        const std::string& savedAppVersion() const { return savedAppVersion_; }
        // Called after the metadata changed by an edit, undo, redo or installMetadata. Not called by New, a load or a save.
        newui::Delegate<SketchDocument> onMetadataChanged;
        // newui::Document::save, stamping the metadata: modified is now, and created too when the document had none. saveCopy (an
        // autosave) writes the metadata as it is.
        bool save(const std::string& path = std::string());

        // ---- Guides ----
        // Ruler guides, kept beside the graph (saved as document.guides, never a node). Each edit below is one undo step and throws
        // std::runtime_error when refused (a bad index or a position that is not a finite number). Positions are document points, whichever
        // artboard is active.
        // Locking and hiding are view choices: not undoable, and they do not mark the document modified, but they are saved with the guides.
        // Locked guides cannot be moved, removed or cleared (adding one is still allowed, as in Illustrator); the refusal is here, so scripts
        // and tools obey the same lock.
        const std::vector<Guide>& guides() const { return guides_; }
        std::size_t addGuide(bool vertical, double position);
        void moveGuide(std::size_t index, double position);
        void removeGuide(std::size_t index);
        // One undo step; false (and no step) when there were none.
        bool clearGuides();
        bool guidesLocked() const { return guidesLocked_; }
        void setGuidesLocked(bool locked);
        bool guidesVisible() const { return guidesVisible_; }
        void setGuidesVisible(bool visible);
        // Where the rulers read zero, from the active artboard's top left. Like the units it is setup, not content: not undoable, but it marks
        // the document modified, repaints and is saved (document.rulerOrigin). Not a finite number is refused with std::runtime_error.
        const RulerOrigin& rulerOrigin() const { return rulerOrigin_; }
        void setRulerOrigin(const RulerOrigin& origin);
        // The same place in document points, at the current time.
        BLPoint rulerZero() const;
        // Called after the guides, their lock or visibility, or the ruler origin changed by an edit, undo, redo or the setters (on the caller's thread). Not called
        // by New or a load: whoever shows the guides reads them again then.
        newui::Delegate<SketchDocument> onGuidesChanged;

        // ---- Animation ----
        static constexpr double kDefaultFrameRate = 24.0;
        static constexpr double kMostFrameRate = 240.0;
        // The animation's frames, 0 to 48 in a new document. Setting it is one undo step; std::runtime_error unless
        // 0 <= first < last <= FrameRange::kMostFrames.
        const FrameRange& frameRange() const { return frameRange_; }
        void setFrameRange(const FrameRange& range);
        // Frames per second (the graph's, which `frame` in expressions uses). Setting it is one undo step; keys keep their times, so their
        // frame numbers change. std::runtime_error unless 0 < rate <= kMostFrameRate.
        double frameRate() const { return network().fps(); }
        void setFrameRate(double rate);
        // A shorter run that playback repeats, as far as it lies inside the frame range; empty when there is none. A choice of what to work
        // on: not undoable, but it marks the document modified and is saved. std::runtime_error unless 0 <= first <= last.
        std::optional<FrameRange> workRange() const;
        void setWorkRange(const std::optional<FrameRange>& range);
        // What playback runs over: the work range, or the whole frame range without one.
        FrameRange playRange() const { return workRange().value_or(frameRange_); }
        // Called after the frame range, work range or frame rate changed by an edit, undo, redo or the setters (undo and redo of the frame
        // rate are graph changes: onGraphChanged). Not called by New or a load.
        newui::Delegate<SketchDocument> onTimelineChanged;

        // ---- Trace layer ----
        // Guide shapes drawn over the artwork (saved as document.trace, never a node and never rendered by the graph). Each edit below is one
        // undo step and throws std::runtime_error when refused (a bad index, a shape that is not finite or has no size, or a locked layer).
        // Hiding and locking are view choices like the guides': not undoable, saved with the layer.
        const TraceLayer& trace() const { return trace_; }
        std::size_t addTraceItem(const TraceItem& item);
        void setTraceItem(std::size_t index, const TraceItem& item);
        void removeTraceItem(std::size_t index);
        // Several shapes in one undo step (a bad index or a distance that is not finite is refused before anything changes; duplicates in
        // `indices` count once). Moving by (0, 0) or an empty list is not a step.
        void moveTraceItems(const std::vector<std::size_t>& indices, double dx, double dy);
        void removeTraceItems(const std::vector<std::size_t>& indices);
        // Scales several shapes by (sx, sy) about `pivot` in one undo step. Refused (before anything changes) for a bad index, a factor that is
        // not a positive finite number or a locked layer; factors of exactly 1 or an empty list are not a step.
        void scaleTraceItems(const std::vector<std::size_t>& indices, const BLPoint& pivot, double sx, double sy);
        // Turns several shapes by `radians` (clockwise on the page) about `pivot` in one undo step; a rect becomes a closed polyline and an
        // ellipse a closed curve (see TraceItem::rotatedAbout). Refused for a bad index, a non-finite value or a locked layer; 0 or an empty
        // list is not a step.
        // Applies a scale, a rotation and a move to several shapes in one undo step (what a handle drag on the canvas commits). Refused for a bad
        // index, an invalid transform or a locked layer; the identity or an empty list is not a step.
        void transformTraceItems(const std::vector<std::size_t>& indices, const TraceTransform& transform);
        void rotateTraceItems(const std::vector<std::size_t>& indices, const BLPoint& pivot, double radians);
        // One undo step; false (and no step) when there were none.
        bool clearTrace();
        void setTraceVisible(bool visible);
        // Shows or hides the perspective guides alone (not undoable, like setTraceVisible); saved with the document.
        void setTraceGuidesVisible(bool visible);
        void setTraceLocked(bool locked);
        // How see-through the layer paints (0.05..1, default 0.6); a view choice like visible. Not a finite number is refused.
        void setTraceOpacity(double opacity);
        // Reference pictures (TraceImage), linked by path. One undo step each, refused like the shape edits (a locked layer, a bad index, a value
        // that is not valid). addTraceImage reads the file, fits it inside the page (never enlarged, so a small picture keeps one pixel to a
        // point) and centres it; it throws when the file is not an image. Returns the new picture's index. setTraceImage replaces one picture's
        // box, opacity or visibility; a path that differs from the old one is read again (and refused when unreadable).
        std::size_t addTraceImage(const std::string& path);
        void setTraceImage(std::size_t index, const TraceImage& image);
        void removeTraceImage(std::size_t index);
        // Makes a reference picture an Image object on top of a layer or group, in the same place, and returns it: its file's bytes are embedded,
        // and it is opaque however faint it was to trace over. One undo step. Refused as removeTraceImage and addImage are, and when the file is
        // missing.
        NodeRef imageFromTrace(std::size_t index, const NodeRef& object);
        // The perspective rig (vanishing points and horizon, PerspectiveRig): one undo step each, refused like the shape edits. A fourth point
        // is refused; setting one of the first two moves the shared horizon. addVanishingPoint returns the new point's index.
        std::size_t addVanishingPoint(double x, double y);
        void setVanishingPoint(std::size_t index, double x, double y);
        void removeVanishingPoint(std::size_t index);
        bool clearPerspective();
        // The angle between the fan lines drawn from each vanishing point, in degrees (0 = no fan, else 1..90; default 15). One undo step; a
        // number that is not finite is refused.
        void setPerspectiveStep(double degrees);
        // How the fan is shown (PerspectiveRig::GuideStyle). One undo step.
        void setPerspectiveStyle(PerspectiveRig::GuideStyle style);
        // The point the guides come from. Not an undo step and not saved (it is where the user is working); out of range is refused.
        void setPerspectiveActive(std::size_t index);
        // Replaces every vanishing point with the ones a setup makes (PerspectiveGizmo::setup): `kind` 1..3 points, `variant` 1..3, the setup box
        // centred on (x, y) with sizes in pixels times `scale` (1 / zoom). One undo step; throws for a kind or variant out of range, a position or
        // scale that is not usable or a locked layer.
        void setupPerspective(int kind, int variant, double x, double y, double scale);
        // Replaces every vanishing point (the setup box dragged them): one undo step, refused for more than three or a point that is not finite.
        void setPerspectivePoints(const std::vector<BLPoint>& points);
        // Called after the trace layer changed by an edit, undo, redo or the setters. Not called by New or a load.
        newui::Delegate<SketchDocument> onTraceChanged;

        // ---- Swatches and palettes ----
        // A document keeps at least one palette (a new one starts with makeDefaultPalette()), one of them active. Every edit below is one undo step and throws
        // std::runtime_error when refused (a bad index, a blank or taken palette name, deleting the last palette). Undo and redo keep the active palette
        // when it still exists. Palette names are unique.
        const std::vector<Palette>& palettes() const { return palettes_; }
        std::size_t activePalette() const { return activePalette_; }
        // Not an undo step and not a change of the document (it is where the user is looking), but it is saved with the file.
        void setActivePalette(std::size_t index);
        std::size_t addPalette(const std::string& name);
        std::size_t duplicatePalette(std::size_t index);
        void renamePalette(std::size_t index, const std::string& name);
        void deletePalette(std::size_t index);
        std::size_t addSwatch(std::size_t palette, const Swatch& swatch);
        // Keeps the swatch's name when `swatch` has none, and its link. Replacing a linked swatch recolours every colour row tied to it
        // (swatchlinks::tag) in the same undo step.
        void replaceSwatch(std::size_t palette, std::size_t index, const Swatch& swatch);
        void renameSwatch(std::size_t palette, std::size_t index, const std::string& name);
        // Deleting a linked swatch unlinks its colour rows (they keep their colours), in the same undo step.
        void deleteSwatch(std::size_t palette, std::size_t index);
        // Makes the swatch linked (it gets a new number; no colour row is tied to it yet) or plain again (its colour rows are unlinked and keep
        // their colours), as one undo step. The swatches added, saved from Recent or copied by Duplicate are always plain.
        void setSwatchLinked(std::size_t palette, std::size_t index, bool linked);
        // Puts the swatch at position `to` (counted after it is taken out).
        void moveSwatch(std::size_t palette, std::size_t from, std::size_t to);
        // One undo step: a new active palette (the name made unique) of plain copies of `swatches`, for a palette made from an image. Throws when
        // the name or the list is empty.
        std::size_t addPaletteFrom(const std::string& name, const std::vector<Swatch>& swatches);
        // One undo step: adds a palette (the name made unique, plain swatches) for each of these that has colours, and makes the last one active; returns
        // its index. Throws when none has colours. For palettes read from an .ase or .aco file.
        std::size_t importPalettes(const std::vector<Palette>& palettes);
        // One undo step: appends plain copies of `swatches` to the palette; returns the palette's size afterwards. Throws when the list is empty.
        std::size_t addSwatches(std::size_t palette, const std::vector<Swatch>& swatches);
        // The distinct colours of the colour rows in the graph, most used first (ties keep the order they were found in). `onlyInNoPalette` leaves out
        // the colours some swatch of some palette has. Read from the graph each time, so call it when something needs showing, not while drawing.
        std::vector<ColorUse> colorsInUse(bool onlyInNoPalette = false);
        // The colour rows a swatch is used by: for a linked swatch those tied to it, for a plain one those with its colour. `users` gets one node
        // per row (a node with two colour rows is listed once).
        ColorUse swatchUse(std::size_t palette, std::size_t index, std::vector<NodeRef>* users = nullptr);
        // Ties the colour row `group` of the node to the linked swatch `link`: the row takes the swatch's colour as plain values (never keys,
        // whatever auto-key says) and the tie tag, as one undo step. A row with keys or an expression on a channel (any animation layer) is
        // refused unless `clearAnimation`, which clears that animation in the same step. Throws std::runtime_error with the reason (no such
        // linked swatch, no such colour row, animated without `clearAnimation`, animation on a locked layer) and changes nothing.
        void tieSwatch(const NodeRef& node, const std::string& group, std::uint32_t link, bool clearAnimation);
        // Gives stop `stop` of the gradient of a fill or stroke node the colour of the swatch with this link, which it then follows; on a key
        // when the stops are keyed (each key's list follows its swatches). One undo step; throws std::runtime_error as tieSwatch does.
        void tieStopSwatch(const NodeRef& ref, std::size_t stop, std::uint32_t link);

        // The colours applied lately, newest first, without repeats (at most kRecentLimit). Held for the session: not saved, not an undo step and
        // not a change of the document.
        // Called after the palettes, the active palette or the recent colours changed by an edit, undo or redo (on the caller's thread). Not called by
        // New or a load, which may run on another thread: whoever shows the palettes reads them again when it opens. One listener: the colour card's
        // swatch strips (one SwatchPaletteController each); a listener must disconnect before the document is destroyed.
        newui::Delegate<SketchDocument> onPalettesChanged;

        static constexpr std::size_t kRecentLimit = 24;
        const std::vector<Swatch>& recentColors() const { return recent_; }
        void noteRecentColor(const Swatch& color);

        // Where the user was looking (the canvas zoom and pan, whether the graph view was up, which level of it, its zoom and pan, the selection),
        // saved with the file in the optional "view" section and given back by a load. Not an edit: not undoable, does not mark the document
        // modified. The workspace sets it just before a save and applies it after an open or a New; a document without it opens fitted.
        const ViewState& viewState() const { return viewState_; }
        void setViewState(ViewState state) { viewState_ = std::move(state); }
        // The page picture the file's meta carries (PNG bytes, pagesnapshot.h): written by the next save, read back by an open. Like the
        // view, not part of the document's content (no undo step, never modified); whoever saves sets it just before (renderPageSnapshot cooks,
        // so not on the save worker). Empty writes none.
        const std::string& snapshot() const { return snapshot_; }
        void setSnapshot(std::string png) { snapshot_ = std::move(png); }

        // What a file's meta says about the program that wrote it; fileText writes these instead of this program's version and now.
        // @reflect ignore=true
        struct FileStamp {
            std::string appVersion;
            std::string saved;
        };
        // The text a save to `path` writes (the path only places the trace pictures' links), with `stamp` when given. Throws
        // std::runtime_error when the document cannot be written.
        std::string fileText(const std::string& path, const FileStamp* stamp = nullptr);

        // Replaces everything with an empty, unmodified document: no graph, no undo history, a blank page of this size, no metadata but
        // `author` as its author when not empty.
        void newBlank(const std::string& name, float width, float height, float ppi = 72.0f, ColorSpace colorMode = ColorSpace::RGB,
                      const newui::Color& pageColor = newui::Color(1.0f, 1.0f, 1.0f, 1.0f), const DocumentUnits& units = DocumentUnits(),
                      const std::string& author = std::string());
        // Replaces everything with what an import put into `scratch` (docs/io-plan.md IO-2): its graph, page, units, palettes and metadata,
        // named `name`. Like newBlank and load it counts as a replace (replaceCount, graph replaced, no undo history, no file); it is
        // modified, so closing it asks to save it. The graph is handed over, not copied: `scratch` is left a blank document. Throws
        // std::runtime_error, changing nothing, while either document is locked or when `scratch` is this document.
        void adoptImport(SketchDocument& scratch, const std::string& name);

        // ---- Layers and groups ----
        // Both are Object subnets (see docs/v2-objects-plan.md). Layers hang off the root merge, groups off another object's merge; the order of
        // a merge's inputs is the z-order, first at the bottom. Each call is one undo step and throws std::runtime_error when it is refused.
        // A blank name gets the next free "Layer1" / "Group1".
        NodeRef addLayer(const std::string& name = "");
        NodeRef addGroup(const NodeRef& parent, const std::string& name = "");
        // The layers (parent = kNoNode) or the groups of an object, bottom first.
        std::vector<NodeRef> childrenOf(const NodeRef& parent = kNoNode);
        // Everything the merge of `parent` (kNoNode: the document's) takes, bottom first: its layers or groups, and for each shape the last node
        // of its chain (SelectionModel::chainOf gives the rest).
        std::vector<NodeRef> itemsOf(const NodeRef& parent = kNoNode);
        // Moves a group under `parent` (a layer or another group, not itself or something inside it) at position `index` among its children
        // (clamped). The node gets a new id. Moved to another parent it keeps what it draws, as moveItemsInto does (into a group whose
        // transform is G its offset becomes G^-1 x offset); refused (std::runtime_error, nothing changed) as moveItemsInto is.
        NodeRef moveGroup(const NodeRef& group, const NodeRef& parent, std::size_t index);
        // `order` is a permutation of the children (layers or groups) of `parent`; the shapes among them keep their places. One undo step
        // through reorderItems.
        void reorderChildren(const NodeRef& parent, const std::vector<NodeRef>& order);
        // `order` is a permutation of itemsOf(parent): its shapes (any node of a shape stands for it), groups and layers, bottom first. One undo
        // step, "Reorder"; nothing when the order is the same. Throws std::runtime_error when `parent` is no layer or group (kNoNode: the
        // document's layers) or `order` is not a permutation.
        void reorderItems(const NodeRef& parent, const std::vector<NodeRef>& order);
        void reorderLayers(const std::vector<NodeRef>& order) { reorderChildren(kNoNode, order); }
        // Layer1 (Group1, Group2), Layer2 (Group3), Layer3 (GroupA), no shapes; as one undo step.
        void buildSampleLayers();
        // A hidden layer or group is a bypassed one: with no input, a bypassed object cooks to nothing, so it and what it holds are not drawn
        // and cannot be picked. A locked one (its `locked` parameter) is drawn but its shapes are not picked on the canvas
        // (SelectionModel::isShapeKeyLocked). Each set is one undo step ("Hide Layer", "Lock Group" ...); throws when `object` is not a layer
        // or group.
        bool objectVisible(const NodeRef& object) const;
        // It and everything it is in are shown.
        bool shownWithin(const NodeRef& object) const;
        void setObjectVisible(const NodeRef& object, bool visible);
        bool objectLocked(const NodeRef& object) const;
        void setObjectLocked(const NodeRef& object, bool locked);

        // ---- Editing items (docs/editing-and-shapes-plan.md section 4) ----
        // An item is a shape (its whole chain: generator, transform, looks), a group or a layer (the object with everything it holds).
        struct RemoveResult {
            std::size_t removed = 0;   // items deleted
            std::size_t skipped = 0;   // items left because they, or a layer or group they are in, are locked
        };
        // ED-01: deletes the items `nodes` stand for, as ONE undo step: "Delete" for one item, "Delete 3 shapes" (groups, layers; "items"
        // when mixed) for more.
        // - Any node of a shape's chain stands for the whole shape; several nodes of one shape count once. A layer or group node stands for
        //   the object; an item inside an object that is also deleted counts with it.
        // - A locked layer or group, and an item inside one, is not deleted: each such item given is counted in `skipped`. What a deleted
        //   layer or group holds goes with it, locked or not (the lock is checked on the items given, and on what they are inside).
        // - Nodes that are no item (unknown or invalid nodes, a layer's or group's own transform and merge, the document's merge and render,
        //   a chain without a source) are ignored.
        // - Nothing left to delete: no undo step, nothing changes.
        // - Expressions that referred to a deleted node are left as they are and show their error, as a delete in the graph view does.
        // Undo puts everything back as it was, keys included.
        RemoveResult removeItems(const std::vector<NodeRef>& nodes);

        struct DuplicateResult {
            std::vector<NodeRef> copies;   // one per item copied (a shape's generator, a layer's or group's node), bottom first in each parent
            std::size_t skipped = 0;       // locked items, or items in a locked layer or group, not copied
        };
        // ED-02: copies the items `nodes` stand for (read as removeItems reads them: a shape's whole chain, a layer or group with everything
        // it holds; an item inside another copied item goes with it) as ONE undo step, "Duplicate" for one item, "Duplicate 3 shapes"
        // (groups, layers, items) for more.
        // - Each copy goes into its original's layer or group (layers among the layers), directly above the original; several items keep
        //   their order.
        // - Each copy is moved by (dx, dy) in document space through its transform (as transformItems moves; a shape's local transform, made
        //   when it has none; a layer's or group's own),
        //   written as any edit is: a keyed parameter, or any while auto-key is on, gets a key at the current time; an expression is replaced.
        // - Names: "<name>_copy", then "<name>_copy2", ... (node names are identifiers); a copy of a copy is named from the first name.
        // - Keys, expressions and tags come along (swatch ties are tags: a copy stays tied to the same swatch). An expression inside a copied
        //   item that refers to a node of the same item refers to the copy's node; one that refers outside stays as it is.
        // - Locked items are skipped and counted. Nothing copied: no undo step.
        DuplicateResult duplicateItems(const std::vector<NodeRef>& nodes, float dx, float dy);

        // ED-03: the clipboard text for the items `nodes` stand for (read as removeItems reads them; an item inside another copied item goes
        // with it). Copying changes nothing, so locked items are copied too. The text is the line "curvy-items 1", then a json5 object:
        // `bounds` [x0, y0, x1, y1] (the box of the items' cooked paths in document units; left out when nothing of them draws) and `items`,
        // bottom first in the document's order, each { kind: "shape" | "group" | "layer", nodes: the jitnodes clip text of the shape's chain
        // or of the layer's or group's node with everything it holds (keys, expressions, tags, local transform) }. Empty when no item is found.
        // Embedded pictures go along as `pictures`, each once, and the symbols whose instances are among the items, or in those symbols, as
        // `symbols`, a symbol after those it shows; `complete` false leaves both out, for text pasted while they are in use here.
        std::string copyItems(const std::vector<NodeRef>& nodes, bool complete = true);
        struct CutResult {
            std::string text;          // copyItems of what was cut; empty when nothing was
            std::size_t cut = 0;       // items removed
            std::size_t skipped = 0;   // locked items, or items in a locked layer or group, left (and not copied)
        };
        // ED-03: copyItems of the items `nodes` stand for that removeItems would delete, then removes them as ONE undo step, "Cut" for one
        // item, "Cut 3 shapes" (groups, layers, items) for more. Nothing to cut: no undo step.
        CutResult cutItems(const std::vector<NodeRef>& nodes);
        // ED-03: pastes text from copyItems as ONE undo step, `description` or, when that is empty, "Paste" for one item, "Paste 3 shapes"
        // (groups, layers, items) for more, and returns
        // the new items in the text's order (a shape's generator, a layer's or group's node).
        // - Shapes and groups go into `parent` (a layer or group), on top of what it holds; layers go on top of the document's layers.
        // - The items are moved through their transforms (as duplicateItems moves) so that their box is the copied `bounds` moved by
        //   (dx, dy): (0, 0) pastes in place, also into another layer or group whose transform only translates. Without `bounds`, or when the
        //   pasted items draw nothing, they are moved by (dx, dy).
        // - Names are made unique in their network. Expressions among the nodes of one pasted item refer to the pasted nodes; others stay.
        // - A swatch tie stays when this document has a swatch with that link whose colour is the colour row's; otherwise it is untied (the
        //   colour stays), so a paste from another document never ties to an unrelated swatch.
        // - Symbols: the one the items were copied from when this is the same document, else one with the same name and contents, else the
        //   copied one is added, under a free name ("Star 2") when another has its name.
        // - Text that is not copyItems text: nothing changes, empty result. Throws std::runtime_error, and changes nothing, when the text is
        //   damaged, when there are shapes or groups and `parent` is no layer or group, or when `parent` is locked (or inside a locked one).
        //   With no `parent` (NodeRef()) in a document without layers they go into a new layer, in the same step.
        std::vector<NodeRef> pasteItems(const std::string& text, const NodeRef& parent, float dx, float dy,
                                        const std::string& description = std::string());
        // The `bounds` of copyItems text; false when it has none or is no such text.
        static bool copiedItemsBounds(const std::string& text, double& x0, double& y0, double& x1, double& y1);
        static bool isCopiedItems(const std::string& text);

        enum class Arrange { BringToFront, BringForward, SendBackward, SendToBack };
        struct ArrangeResult {
            std::size_t moved = 0;     // items whose place changed
            std::size_t skipped = 0;   // locked items, or items in a locked layer or group, left where they are
        };
        // ED-05: moves the items `nodes` stand for (as removeItems reads them) up or down among the items of their own layer or group
        // (layers among the layers), never into another one. Forward and backward pass the next item that is not moved; front and back go
        // past all of them. Several items of one parent keep their order among themselves; items of several parents move in each. One undo
        // step for all: "Bring to Front", "Bring Forward", "Send Backward", "Send to Back". Nothing moves (already there, locked, or no
        // item): no undo step.
        ArrangeResult arrangeItems(const std::vector<NodeRef>& nodes, Arrange how);

        struct TransformResult {
            std::size_t changed = 0;   // items whose transform changed
            std::size_t skipped = 0;   // locked items, or items in a locked layer or group, left as they were
        };
        // The item whose transform `node` stands for: the item removeItems reads (a shape for any node of its chain, its local transform
        // included; a layer or group for itself, whose transform is its own); kNoNode for none. DG-39: in Object mode, the node whose object
        // transform a change writes to (transformObjectOf: the shape object, or any subnet with an object transform) when there is one.
        NodeRef transformItemOf(const NodeRef& node, TransformMode mode = TransformMode::Local);
        // transformItemOf of each, leaving out those that stand for no item.
        std::vector<NodeRef> transformItemsOf(const std::vector<NodeRef>& nodes, TransformMode mode = TransformMode::Local);
        // ED-06: moves, scales or turns the items `nodes` stand for (read with transformItemOf) by `m`, a matrix in document space, as ONE
        // undo step: `description` ("Move", "Scale", "Rotate") for one item, with the count for more ("Move 3 shapes"; groups, layers, items).
        // - Each item's transform (a layer's or group's own, a shape's local one, which a shape without one is given) gets the values
        //   decompose(P^-1 x m x P x values), where P is what its parent's content goes through to reach the document; its pivot and its offset
        //   stay as they are. So it works through rotated and scaled layers and groups around the item.
        // - A shape's local transform comes before its fill and stroke, so scaling a shape keeps its stroke width; a group's or layer's
        //   transform comes after them, so scaling a group scales its strokes.
        // - Values are written at the current time as any edit writes them: a keyed value gets a key there (the existing one changes), every
        //   value does while auto-key is on, and a plain value is set. Only the values that change are written.
        // - Refused (std::runtime_error with the reason, nothing changed) when a value that would change is driven by an expression, or when
        //   `m` (or a parent's transform) is scaled to nothing.
        // - Locked items are skipped and counted. Nothing changed: no undo step.
        // - `mode` (DG-39) says which transform changes (resolveTransformTarget): Local as above; Object the object transform of the
        //   shape object (or subnet) the item is in, which comes after its look, so a stroke scales.
        TransformResult transformItems(const std::vector<NodeRef>& nodes, const jitnodes::Matrix2D& m, const std::string& description,
                                       TransformMode mode = TransformMode::Local);
        // The item `node` stands for (transformItemOf) is locked, or is in a locked layer or group; false for a node that is no item.
        bool itemLocked(const NodeRef& node);
        // The box of what the items `nodes` stand for (transformItemOf) draw (their paths, not their strokes) in document units; false when nothing.
        bool itemsBox(const std::vector<NodeRef>& nodes, double& x0, double& y0, double& x1, double& y1, TransformMode mode = TransformMode::Local);
        // The box of what each item (a shape's generator, a layer's or group's node) draws, in their order; none for one that draws nothing.
        std::vector<std::optional<BLBox>> itemBoxes(const std::vector<NodeRef>& items);

        // ---- Node operations of the graph view ----
        // Each is one undo step and throws std::runtime_error when refused.
        // Bypass skips the node (its first input passes through); the structural nodes of layers, groups and the document are refused.
        void setNodeBypassed(const NodeRef& node, bool bypassed);
        // Freezing cooks the node and keeps what it made, so nothing upstream is cooked for it until it is unfrozen.
        void setNodeFrozen(const NodeRef& node, bool frozen);
        // Shows this node's output on the canvas; only the document's own graph (scope 0) can show another node.
        void setNodeDisplayed(const NodeRef& node);
        // Puts the node and everything that feeds it into a new group that takes its place (what used the node uses the group). Refused when
        // something inside also feeds a node outside, or for layers, groups and structural nodes. Returns the group.
        NodeRef groupNode(const NodeRef& node);
        // The reverse: the group's contents move into the group's network and take its place, as one undo step "Ungroup". What they draw
        // stays where it was: the group's transform G goes into each item's offset (offset' = G x offset); an animated G rewrites the items'
        // values instead (rewriteTransform). Refused (std::runtime_error with the reason, nothing changed) for a locked group, when an item
        // cannot be kept so (G scaled to nothing, a value with an expression that would change, a check that fails), when an expression inside
        // reads `parent.` or one outside reads the group by name. Returns what now stands where the group was, bottom first.
        std::vector<NodeRef> ungroup(const NodeRef& group);
        // ED-04: the items `nodes` stand for (read as removeItems reads them; locked ones are left) go into a new group in the parent of the
        // topmost of them, where that item was; items from other layers or groups move there too. One undo step "Group". Each item keeps what
        // it draws: moving from a parent Q to a parent P its offset becomes (P's content to document)^-1 x (Q's) x offset, and an animated
        // one rewrites its values; refused as ungroup is (and for layers, or nothing to group). Returns the group.
        NodeRef groupItems(const std::vector<NodeRef>& nodes);
        // ED-04: the items move into the layer or group `parent` (on top of what it holds), keeping what they draw as groupItems does: into a
        // group whose transform is G the offset becomes G^-1 x offset. One undo step "Move Into <name>"; items already there stay. Refused
        // (std::runtime_error, nothing changed) for a locked or missing parent, a parent inside a moving item, a layer among the items, a
        // parent whose transform cannot be undone (scaled to nothing), and as ungroup is. Returns the moved items (a shape's generator, or the
        // layer's or group's node), bottom first.
        std::vector<NodeRef> moveItemsInto(const std::vector<NodeRef>& nodes, const NodeRef& parent);

        // ---- Symbols (DG-55, docs/images-symbols-undo-plan.md; docs/architecture.md, "Symbols") ----
        // A symbol's definition is an object of the root network tagged symbolTag that nothing is wired to; it holds items as a group does, and
        // its origin is what an instance's transform places. An instance is a shape object whose chain is one jitnodes InstanceNode. Each change
        // is one undo step and throws std::runtime_error, changing nothing, when refused.
        std::vector<NodeRef> symbols() const;   // in the order they were made
        bool isSymbol(const NodeRef& node) const;
        bool isInstance(const NodeRef& object) const { return definitionOf(object).valid(); }
        // Every instance, those inside other symbols included, as its shape object (a loose instance node as itself).
        std::vector<NodeRef> instancesOf(const NodeRef& symbol) const;
        // How many instances each symbol has; one without any is not in it.
        std::map<NodeRef, std::size_t> instanceCounts() const;
        // The instances that lead from the drawing into the symbol, outermost first (SelectionModel::enterSymbol); empty when it is not drawn.
        std::vector<NodeRef> wayInto(const NodeRef& symbol) const;
        // The items the nodes stand for (locked ones left out) become the contents of a new symbol, the middle of their box its origin, and an
        // instance takes the place of the topmost one. An empty name gives "Symbol <n>"; one that is taken gets a number. Refused for items in
        // different layers, a layer, and a text without the curve it follows. Returns the instance.
        NodeRef makeSymbol(const std::vector<NodeRef>& nodes, const std::string& name = std::string());
        // An instance on top of a layer, a group or a symbol, its origin at (x, y) of what that holds. Refused where the symbol would contain
        // itself.
        NodeRef addInstance(const NodeRef& symbol, const NodeRef& parent, float x, float y);
        void renameSymbol(const NodeRef& symbol, const std::string& name);
        // The instance becomes copies of the symbol's objects, in its place, with its own values; an instance that has an opacity, blend mode,
        // depth or brightness, or whose objects could not keep their place alone, becomes a group of them. Returns what stands there now.
        std::vector<NodeRef> detachInstance(const NodeRef& instance);
        // Detaches every instance first (locked ones too).
        void deleteSymbol(const NodeRef& symbol);

        // A parameter of an object in a symbol that its instances show and may give a value of their own: a colour (its channels together), a
        // size of a shape or a text's string. It is a tag on the node (jitnodes::exposeTag); each instance node has a spare parameter for it,
        // which reads the definition until it is set.
        struct ExposedParam {
            std::string name;                                             // what the instances call it
            NodeRef node;                                                 // in the definition
            std::vector<std::pair<std::string, std::string>> params;      // the instances' parameter, the node's; the channels of a colour in order
            bool text = false;
            bool colour = false;
        };
        struct InstanceParam {
            std::string name;
            NodeRef node;                       // the instance node, whose parameters these are: set as any other's
            std::vector<std::string> params;
            bool text = false;
            bool colour = false;
            bool own = false;                   // it has a value of its own
        };
        struct ExposableParam {
            NodeRef node;
            std::string param;      // a colour's first channel
            std::string caption;    // "Fill colour", "Radius", "Text"
        };
        bool canExpose(const NodeRef& node, const std::string& param) const;
        // What can be exposed of the shape object `node` is or is in; empty outside a symbol, and for a group.
        std::vector<ExposableParam> exposableParams(const NodeRef& node) const;
        // The name it is exposed as; empty when it is not.
        std::string exposedAs(const NodeRef& node, const std::string& param) const;
        // An empty name is made of the object's label and the parameter. Returns the name. Taking it off drops the instances' own values, which
        // onEditNote says.
        std::string setExposed(const NodeRef& node, const std::string& param, bool exposed, const std::string& name = std::string());
        std::vector<ExposedParam> exposedParams(const NodeRef& symbol) const;
        std::vector<InstanceParam> instanceParams(const NodeRef& instance) const;
        // Back to the definition's value.
        void resetInstanceParam(const NodeRef& instance, const std::string& name);

        // Symbols in time (DG-56). How an instance runs is its node's timeMode, timeOffset, timeSpeed and timeFrame (jitnodes::InstanceNode), set
        // and keyed as any parameters. A symbol is as long as its last key says, or as long as it was set to be; lengths are in frames.
        double symbolLength(const NodeRef& symbol) const;
        bool hasOwnLength(const NodeRef& symbol) const;
        // 0 goes back to the last key. One undo step.
        void setSymbolLength(const NodeRef& symbol, double frames);
        // What an instance does in the frames of `range`, for the timeline.
        struct InstanceCycle {
            jitnodes::InstanceTime mode = jitnodes::InstanceTime::loop;
            double length = 0.0;               // the symbol's; 0: nothing moves in it
            std::vector<double> starts;        // the frames in the range where a loop starts
            std::optional<double> begins;      // where playing once starts, in or out of the range
            std::optional<double> ends;        // and is over
        };
        InstanceCycle instanceCycle(const NodeRef& instance, const FrameRange& range) const;
        // The frame of its symbol an instance shows at a frame of what it is in.
        double instanceFrameAt(const NodeRef& instance, double frame) const;

        // ---- Animation layers (AN-18; the table and its edits are GraphDocument's) ----
        struct MergeResult {
            std::uint32_t into = 0;          // the layer it went into (0: the base)
            std::size_t params = 0;          // parameters whose animation was folded
            std::size_t everyFrame = 0;      // of them, those keyed on every frame (the rest got keys at the union of both key times)
        };
        // Folds the layer into the one directly below it (the base for the bottom layer) and removes it, as one undo step ("Merge Layer
        // <name>"). Each parameter it animates gets, on the layer below, what makes the parameter come out the same there: keys at the union
        // of both key times when the layer adds or subtracts (Add, Subtract, or automatic on an additive parameter) at a weight that is not
        // keyed, else a key on every frame of the frame range and of the keys. Each is checked by sampling every frame, every key and the
        // middle between keys; keys at the union that fail it become a key on every frame. Throws std::runtime_error (nothing changed) when
        // either layer is locked or does not apply (muted, or another layer is soloed), the layer below cannot take a value (its weight is
        // 0 at a frame, its mode cannot reach the value), or the animation spans too many frames to check.
        MergeResult mergeAnimLayer(std::uint32_t id);
        // AN-19: merges the layer down step by step (into the one below, that into the next, ...) until the Base holds the result of it
        // and of every layer below it, as one undo step ("Bake Layer <name> into Base"); the counts add up the steps. Refused as
        // mergeAnimLayer refuses any step (nothing changed).
        MergeResult bakeAnimLayer(std::uint32_t id);

        // Adds a filled circle (a circle node into a fill node, in a shape object wired into the object's merge on top of what is there) as one
        // undo step; returns the fill.
        NodeRef addCircle(const NodeRef& object, float cx, float cy, float radius, const newui::Color& fill);

        // ---- Lights (EX-32, docs/image-effects-plan.md) ----
        // A light is a shape object whose chain is one light node (LightNode), so it is moved, hidden, copied and keyed as a shape is.
        bool isLight(const NodeRef& object) const { return lightNodeOf(object).valid(); }
        // The light node inside the light; kNoNode for another node.
        NodeRef lightNodeOf(const NodeRef& object) const;
        // Every light, bottom first.
        std::vector<NodeRef> lights();
        // Its values at the current time; std::runtime_error when it is no light.
        Light light(const NodeRef& object) const;
        // Adds one on top of a layer or group, as one undo step; returns its shape object. An empty label gives "Light <n>".
        NodeRef addLight(const NodeRef& object, const Light& light, const std::string& label = std::string());

        // ---- Pictures (DG-53, docs/images-symbols-undo-plan.md) ----
        // An image is a shape object whose chain starts with one Image node (imagenode.h). The document keeps no list of its pictures: they are
        // what its image nodes hold, and a save writes each once.
        bool isImage(const NodeRef& object) const { return imageNodeOf(object).valid(); }
        // The Image node inside the image; kNoNode for another node.
        NodeRef imageNodeOf(const NodeRef& object) const;
        // Every image, bottom first.
        std::vector<NodeRef> images();
        // The images that these nodes are or are in, each once.
        std::vector<NodeRef> imagesAmong(const std::vector<NodeRef>& nodes);
        // The picture an image shows; null when it is missing, or for another node.
        PictureHandle pictureOf(const NodeRef& object) const;
        // Adds one on top of a layer or group, as one undo step; returns its shape object. `box` is where the whole picture goes. An empty label
        // gives the picture's file name without its extension. std::runtime_error for no picture or a box without a size.
        NodeRef addImage(const NodeRef& object, const PictureHandle& picture, const BLRect& box, const std::string& label = std::string(),
                         const std::string& description = "Add Image");
        // Where a picture goes that is placed with its middle at `centre`: a point for each pixel, made smaller to fit in 90% of the page.
        BLRect placedPictureBox(const Picture& picture, const BLPoint& centre) const;
        // Gives these images another picture, embedded or linked as it is, as one undo step; their crops and looks stay, and
        // their boxes, in which one of other proportions than the last is centred.
        void setImagePicture(const std::vector<NodeRef>& objects, const PictureHandle& picture, const std::string& description = "Replace Picture");
        // Every image linked to the file `was` shows the picture from now on, as one undo step ("Relink"); returns how many there were.
        std::size_t relinkImages(const std::string& was, const PictureHandle& picture);
        // Takes the bytes of these images' linked files into the document, as one undo step; returns how many were linked and not missing.
        std::size_t embedImages(const std::vector<NodeRef>& objects);
        // What an image misses: the path of the linked file that is gone, or "an embedded picture"; else empty.
        std::string missingPictureOf(const NodeRef& object) const;
        // A sentence saying so, for the image `ref` is or is in; empty when it has its picture.
        std::string missingPictureHint(const NodeRef& ref);
        // A sentence saying that the shape `ref` is or is in is a mesh, which only the canvas shows; empty when it is none.
        std::string meshHint(const NodeRef& ref);
        // missingFontHint, missingPictureHint, pointEditHint (pathediting.h) or meshHint, whichever has something to say.
        std::string missingHint(const NodeRef& ref);
        // The linked files that are gone, sorted, each once.
        std::vector<std::string> missingPictures() const;
        // Where a save puts embedded pictures: in the .curvy file, which is then a zip package, or in a folder beside it ("drawing.assets" for
        // "drawing.curvy"), the file staying plain text. A document without them is plain text either way. Not an undo step.
        enum class PictureStorage { Package, Folder };
        PictureStorage pictureStorage() const { return pictureStorage_; }
        void setPictureStorage(PictureStorage storage);
        static std::string pictureFolderOf(const std::string& path);

        // ---- Text (TX-11, docs/text-plan.md) ----
        // A text is a shape object whose chain starts with a Text node and a Glyphs node (textnode.h).
        bool isText(const NodeRef& object) const { return textNodeOf(object).valid(); }
        // The Text node inside the text; kNoNode for another node.
        NodeRef textNodeOf(const NodeRef& object) const;
        // Whether the text wraps in a box.
        bool isAreaText(const NodeRef& object) const;
        // Every text, bottom first.
        std::vector<NodeRef> texts();
        // From where the text's layout is (textLayoutOf, its (0, 0) at the text's x and y) to the document, at the current time.
        jitnodes::Matrix2D textToDocument(const NodeRef& object);
        // The same with the curve of a path text in it, which textToDocument leaves out: what the caret, a click and the overlays go by.
        TextPlace textPlace(const NodeRef& object);
        // The topmost visible, unlocked text whose lines or box are within `reach` of a document point; kNoNode when there is none.
        NodeRef textAt(const BLPoint& at, double reach);
        // The box of an area text in the space textToDocument takes: (0, 0) to its width and height.
        BLBox textBox(const NodeRef& object) const;
        // One step of a drag of that box's sides (no undo step): `box` is in the same space, and the text's x, y, width and height become it.
        void setTextBoxLive(const NodeRef& object, const BLBox& box);
        // ---- Text on a path (TX-15) ----
        // A path text follows the outline of another shape object, which stays its own: it is on it wherever either of them is moved or grouped,
        // and its own object transform does not take it off. Its place along the curve is a share of the curve's length.
        bool isPathText(const NodeRef& object) const;
        // Where on which curve a text runs.
        // @reflect ignore=true
        struct TextOnPath {
            NodeRef curve;          // a shape object
            float offset = 0.0f;    // percent, from where the reading starts; the text's alignment is about that point
            bool below = false;     // hangs under the curve instead of standing on it
            bool reverse = false;   // reads from the curve's end to its start
        };
        // The object a path text follows; kNoNode when it is gone, or for another text.
        NodeRef textCurveOf(const NodeRef& object) const;
        // The path texts that follow an object, bottom first.
        std::vector<NodeRef> textsOn(const NodeRef& curve);
        // The curve a text on this object (or the one this node is in) would follow, on the page at the current time; nothing when none can.
        std::optional<MeasuredCurve> curveOf(const NodeRef& node);
        // Where along it a new text goes that starts nearest to a point, reading from left to right there.
        TextOnPath textOnPathAt(const NodeRef& curve, const BLPoint& at);
        // The visible curve nearest to a point that no text follows yet; kNoNode when there is none.
        NodeRef nearestFreeCurve(const BLPoint& at);
        // Puts a text on a curve, as one undo step. A scale of its local transform goes into its size and the rest of that transform goes.
        // std::runtime_error when the curve is none.
        void putTextOnPath(const NodeRef& object, const TextOnPath& path);
        // Makes these path texts point texts that start where they started on their curves, as one undo step; returns how many there were.
        std::size_t detachTexts(const std::vector<NodeRef>& objects);
        // The point of the curve a path text is aligned about, on the page; nothing without a curve.
        std::optional<BLPoint> pathTextStart(const NodeRef& object);
        // One step of a drag of that point (no undo step): it goes to the place on the curve nearest to `at`.
        void slidePathTextLive(const NodeRef& object, const BLPoint& at);

        // What a text says from now on, without an undo step: `inserted` characters took the place of `removed` ones at `at`, and the kerning
        // overrides behind them go along. setGraphString finds out by itself where the text changed; this is for a caller that knows.
        void editTextLive(const NodeRef& object, const std::string& text, std::size_t at, std::size_t removed, std::size_t inserted);
        // The text's kerning overrides (textlayout.h).
        KerningOverrides textKerning(const NodeRef& object) const;
        // Replaces them: as one undo step, or live for a drag, whose own step the caller records.
        void setTextKerning(const NodeRef& object, const KerningOverrides& kerning);
        void setTextKerningLive(const NodeRef& object, const KerningOverrides& kerning);
        // The texts that these nodes are or are in, each once.
        std::vector<NodeRef> textsAmong(const std::vector<NodeRef>& nodes);
        // Float parameters of these texts' Text nodes, as one undo step. Throws LayerRefusal, changing nothing, when the active animation
        // layer cannot take one.
        void setTextFloats(const std::vector<NodeRef>& objects, const std::map<std::string, float>& values, const std::string& description);
        void setTextFont(const std::vector<NodeRef>& objects, const std::string& font);
        // The same for Text nodes, wherever they are: as one undo step, or live for a preview, which records nothing.
        void setTextNodesFont(const std::vector<NodeRef>& nodes, const std::string& font, const std::string& description);
        void setTextNodesFontLive(const std::vector<NodeRef>& nodes, const std::string& font);
        // Takes out all kerning overrides of these texts, as one undo step.
        void clearTextKerning(const std::vector<NodeRef>& objects);
        // ---- Text animation (TX-17) ----
        // Animates each of these texts with a preset (textAnimationPresets), or gives it a text animator that does nothing yet for an empty
        // name, all as one undo step: animators after the ones it has, keyed from `start` (seconds; the current time without one) for
        // `duration` (by the preset and the text's length without one, inside the played frames where there is room). The typewriter keys the
        // Text node's reveal instead. Returns the nodes that carry the keys. std::runtime_error when a text is none, or a name is unknown.
        std::vector<NodeRef> animateTexts(const std::vector<NodeRef>& objects, const std::string& preset, std::optional<double> start = std::nullopt,
                                          std::optional<double> duration = std::nullopt);
        // The text animators of a text, in the order they work.
        std::vector<NodeRef> textAnimatorsOf(const NodeRef& object) const;
        // The font the text asks for when it is not installed, so the text is drawn in a substitute; else empty.
        std::string missingFontOf(const NodeRef& object) const;
        // A sentence saying so, for the text `ref` is or is in; empty when its font is installed.
        std::string missingFontHint(const NodeRef& ref);
        // Those of the whole document, sorted, each once.
        std::vector<std::string> missingFonts() const;
        // A font the document's texts ask for. Texts in asset instances are the asset's: they are counted apart, and replaceFont leaves them.
        // @reflect ignore=true
        struct UsedFont {
            std::string name;
            bool installed = false;
            std::size_t texts = 0;
            std::size_t inAssets = 0;
        };
        // Sorted by name.
        std::vector<UsedFont> usedFonts() const;
        // The Text nodes that ask for this font, those in asset instances left out.
        std::vector<NodeRef> textNodesIn(const std::string& font) const;
        // Gives every such text another font, as one undo step; returns how many there were.
        std::size_t replaceFont(const std::string& font, const std::string& by);

        // The transform of a whole layer or group: the parameters of its transform node (tx ty rot sx sy skew px py; degrees, pivot in the
        // object's own space). Throws std::runtime_error when `object` is not a sound layer or group.
        std::map<std::string, float> objectTransform(const NodeRef& object);
        // Sets the named parameters (the others keep their values) as one undo step; an unknown name throws and changes nothing.
        void setObjectTransform(const NodeRef& object, const std::map<std::string, float>& values);

        // Keys the move, turn, scale and skew (keyedTransformParams) of each node's transform at the current time, as one undo step: a layer's
        // or group's object transform, or a shape's local transform, which a shape without one is given first. Any node of a shape's chain
        // stands for the shape; a node that is neither is skipped, and so is a parameter driven by an expression. Returns how many
        // transforms gained a key. In Object mode (DG-39) a shape's keys go on the object transform of the shape object it is in. A camera's
        // are its framing (cameras::framingParams).
        std::size_t keyTransforms(const std::vector<NodeRef>& nodes, TransformMode mode = TransformMode::Local);
        // Removes those parameters' keys at the current time, as one undo step; returns how many transforms lost one.
        std::size_t unkeyTransforms(const std::vector<NodeRef>& nodes, TransformMode mode = TransformMode::Local);
        static const std::vector<std::string>& keyedTransformParams();

        // The transform of one shape: a transform node right after the shape's generator, before its fill and stroke, named after the shape
        // ("circle1_xform", AN-22; older files keep "localXform<n>"). `node` is any
        // node of the shape's chain; these throw std::runtime_error when it is not part of a shape (a layer or group has objectTransform).
        // localTransformOf: the existing transform node, or an invalid ref.
        NodeRef localTransformOf(const NodeRef& node);
        // Makes the transform node when the shape has none (one undo step; nothing happens when it has one) and returns it.
        NodeRef addLocalTransform(const NodeRef& node);
        // The same, but makes no undo step: for an edit that records one step itself from a snapshot taken before (a live drag). The transform is
        // the one resolveTransformTarget finds in Local mode (a node inside an asset instance gets the instance); it throws its refusals.
        NodeRef ensureLocalTransformLive(const NodeRef& node);
        // DG-38: what a change of `picked` in `mode` writes to (resolveTransformTarget), the local transform made (no undo step) when the
        // target says where one goes. Throws std::runtime_error with the target's message when it is refused.
        NodeRef transformTargetLive(const NodeRef& picked, TransformMode mode);
        // A transform that does nothing yet has its pivot at the origin of the space it works in, which is a poor place to rotate or scale from. This moves
        // the pivot of the layer's or group's transform (or of the shape's local one, when it has one) to the centre of what it holds, and does nothing
        // (false) when the transform already changes something or has a pivot of its own. No undo step: it changes no result, and the caller's step covers it.
        // The transform is the one `mode` picks (transformObjectOf: an object transform, else the shape's local one).
        bool centrePivotIfIdentity(const NodeRef& objectOrShape, TransformMode mode = TransformMode::Local);
        // Where that centre is: in the space the transform's pivot is in (the layer's or group's contents, or the shape's own), or nothing when
        // it holds no shape. Reads only.
        std::optional<std::pair<float, float>> defaultPivot(const NodeRef& objectOrShape, TransformMode mode = TransformMode::Local);
        // The parameters (as objectTransform); the identity values when the shape has no transform node yet. Does not create one.
        std::map<std::string, float> shapeTransform(const NodeRef& node);
        // Sets the named parameters, making the transform node first when needed, all as one undo step; an unknown name throws and changes nothing.
        void setShapeTransform(const NodeRef& node, const std::map<std::string, float>& values);

        // AN-16, the transform offset (docs/animation-layers-plan.md, section 2): a static matrix on an item's transform node, applied after its
        // values. An item is a layer or group (its object transform) or a shape (its local transform; any node of its chain stands for it).
        // The transform node an item's offset is on: an object's own, or the shape's local transform; invalid when the shape has none or
        // `item` is neither.
        NodeRef itemTransform(const NodeRef& item, TransformMode mode = TransformMode::Local);
        // The item `node` stands for (a shape object, a layer or group, a hand-built bare chain's last node), or kNoNode; see removeItems.
        NodeRef itemOf(const NodeRef& node);
        // The transform an object (layer, group or shape object) applies to its contents, which is the object itself; for anything else,
        // itemTransform. What the space of an object's contents is made of (contentToDocumentAt) and what carries an item into a new parent.
        NodeRef ownTransformOf(const NodeRef& node);
        // The item's offset; the identity when it has no transform node.
        jitnodes::Matrix2D transformOffset(const NodeRef& item);
        // The matrix the transform node `xform` applies at time t (its values, then its offset).
        jitnodes::Matrix2D transformMatrixAt(const NodeRef& xform, double t);
        enum class TransformPart { All, Move, Rotate, Scale };   // Scale is scale and skew
        struct OffsetResult {
            std::size_t changed = 0;
            std::vector<std::string> refused;   // one line per item left as it was: its name and why
        };
        // Zero: the chosen part of each item's values (as they are at the current time) goes into its offset, and the values show zero (scale
        // 1). Extract: the offset goes back into the values and becomes the identity. Both keep every frame looking the same: keyed values
        // are rewritten (keys at the same times, else a key on every frame) and checked at every frame of the frame range and at every key;
        // an item that cannot be kept so (a value driven by an expression would have to change, the check fails) is refused and left as it
        // was. Reset: the offset becomes the identity and the values stay, so the item moves. One undo step for the items changed, none when
        // nothing changed; an item with nothing to do counts neither as changed nor as refused.
        // `mode` picks the transform as transformItems does (Object: the object transform of the shape object around a shape).
        OffsetResult zeroTransforms(const std::vector<NodeRef>& items, TransformPart part, TransformMode mode = TransformMode::Local);
        OffsetResult extractOffsets(const std::vector<NodeRef>& items, TransformMode mode = TransformMode::Local);
        OffsetResult resetOffsets(const std::vector<NodeRef>& items, TransformMode mode = TransformMode::Local);
        static std::optional<TransformPart> transformPartFromName(const std::string& name);   // all, move, rotate, scale

        // The fill and stroke of one shape: the curvyFill / curvyStroke node in its chain (`node` is any node of it; throws std::runtime_error
        // when it is part of no shape). Parameters: visible r g b alpha opacity, plus evenOdd on a fill and width on a stroke.
        enum class LookKind { Fill, Stroke };
        // The node's parameters, or nothing when the shape has no such node.
        std::optional<std::map<std::string, float>> shapeLook(const NodeRef& node, LookKind kind);
        // Sets the named parameters as one undo step, making the node first when the shape has none (a fill goes after the shape's local
        // transform, or its generator; a stroke after the fill). An unknown name throws and changes nothing.
        void setShapeLook(const NodeRef& node, LookKind kind, const std::map<std::string, float>& values);
        // One part's colour (r g b alpha) at the current time, as the colour button shows it: nullopt (none) when the shape has no such node or
        // hides it (visible 0).
        std::optional<newui::Color> shapeColor(const NodeRef& node, LookKind kind);
        // The shapes among `nodes`, each once (as its generator), in order; a layer or group stands for every shape inside it, at any depth.
        std::vector<NodeRef> shapesAmong(const std::vector<NodeRef>& nodes);
        // Sets one part's colour on every shape of `shapes` (visible 1 and r g b alpha, making the node where a shape has none); nullopt hides
        // it (visible 0) and makes no node. The values go in as any parameter edit does (writeGraphFloat): a keyed colour, or any while
        // auto-key is on, gets a key at the current time. A colour unties the part from a linked swatch (swatchlinks::untie).
        // The live one records no undo step (a drag: snapshot before, commitGraphEdit at the end).
        void setShapesColor(const std::vector<NodeRef>& shapes, LookKind kind, const std::optional<newui::Color>& color);
        // A write the active animation layer refuses throws LayerRefusal from setShapesColor (nothing changed); the live one, as the live
        // scrub below, returns false instead (onLayerRefused has reported it) so a drag goes on.
        bool setShapesColorLive(const std::vector<NodeRef>& shapes, LookKind kind, const std::optional<newui::Color>& color);
        // A scrub entry (scrubtags.h) set to a shown value: writeScrubValue, then everything that depends on the graph follows. The live one
        // records no undo step (a held-key scrub: snapshot before, commitGraphEdit at the end); `start` is the colour's HSB when the scrub
        // began. setScrubValue is one undo step ("Scrub <label>") from the colour as it is now.
        bool setScrubValueLive(const ScrubEntry& entry, double value, const newui::HSVColor& start);
        void setScrubValue(const ScrubEntry& entry, double value);
        // Swaps the fill and stroke colours (none included) of every shape of `shapes`, as one undo step.
        void swapShapesColors(const std::vector<NodeRef>& shapes);
        // The shape's fill or stroke node; kNoNode when it has none.
        NodeRef lookNodeOf(const NodeRef& from, LookKind kind);
        // The gradient a shape's fill or stroke is painted with at the current time; nothing for a solid, hidden or missing one.
        std::optional<Gradient> shapeGradient(const NodeRef& from, LookKind kind);
        // Paints the fill or stroke with this gradient (made and shown when there is none), or with its colour again; one undo step.
        // setShapeLook and setShapesColor with a colour make it solid too.
        void setShapeGradient(const NodeRef& from, LookKind kind, const std::optional<Gradient>& gradient);
        // The same for some shapes without an undo step, as setShapesColorLive; false when the active animation layer refused one.
        using ShapeGradients = std::vector<std::pair<NodeRef, Gradient>>;
        bool setShapeGradientsLive(const ShapeGradients& gradients, LookKind kind);
        // Paints the shapes' fills or strokes with a gradient swatch, each keeping its own axis; a linked one ties them to it, until their colour,
        // kind or stops are changed by hand. One undo step. Throws std::runtime_error for a swatch without a gradient.
        void applyGradientSwatch(const std::vector<NodeRef>& shapes, LookKind kind, const Swatch& swatch);

        // ---- Paths: shapes whose points are stored in the graph ----
        struct PathPoint {
            float x = 0.0f;
            float y = 0.0f;
            // The stroke's width here as a multiple of the stroke width (pen pressure); stored as the point attribute `w`, and only when some
            // point is not 1.
            float w = 1.0f;
        };
        // The look of a new path: a fill and/or a stroke (neither leaves the bare geometry in the object's merge).
        struct PathLook {
            bool hasFill = true;
            newui::Color fill{0.0f, 0.0f, 0.0f, 1.0f};
            bool hasStroke = false;
            newui::Color stroke{0.0f, 0.0f, 0.0f, 1.0f};
            float strokeWidth = 1.0f;
            // Paints them with a gradient; the colour's alpha is then their opacity.
            std::optional<Gradient> fillGradient, strokeGradient;
            // A calligraphic pen: a `calligraphy` node after the points sweeps the path with a nib, and the outlines take the fill (`hasFill`,
            // `fill`) in place of a stroke. The nib's long diameter, its tilt in degrees and its thickness as a percentage of its length.
            bool calligraphy = false;
            float nibWidth = 8.0f;
            float nibAngle = 45.0f;
            float nibRoundness = 25.0f;
            // A scatter brush: an `artwork` node holding shape `scatterShape` of scattershapes and a `strokeScatter` node after the points stand
            // copies along the path; the copies take the fill (`hasFill`, `fill`). The other values are the node's parameters of the same names.
            bool scatter = false;
            std::size_t scatterShape = 0;
            float scatterSize = 1.0f;
            float scatterSpacing = 100.0f;
            float scatterStray = 0.0f;
            float scatterSizeVariation = 0.0f;
            float scatterRotation = 0.0f;
            bool scatterFollowPath = true;
            // An input asset (the node type of an asset whose first input is the stroke): an instance of it goes between the points and the
            // rest of the look and turns the raw stroke into the points the shape is made from. Empty: none.
            std::string inputAsset;
        };
        // Makes the new, empty shape object `holder` an instance of the symbol `definition`.
        static void showInstance(class ObjectNode& holder, const jitnodes::Node& definition);
        // Adds the nodes of `look` after `from` (the input asset instance, a nib or scatter, a fill, a stroke) in `net` and returns the last one.
        // Used by addPath and addStroke, and by the stroke session to build its preview chain.
        static jitnodes::NodeId appendLook(jitnodes::Network& net, jitnodes::NodeId from, const PathLook& look);
        // Adds a `geometry` node holding `raw` (one polyline of at least two points, with whatever point attributes the stroke recorded) and the
        // look after it, in a shape object on top of the object's merge, as one undo step. Returns the last node of the
        // chain. Throws when `object` is not a layer or group,
        // `raw` is not one polyline, or the input asset is not installed.
        NodeRef addStroke(const NodeRef& object, const jitnodes::GeometryHandle& raw, const PathLook& look, const std::string& name = "");
        // The node type of the input asset instance in `node`'s stroke chain (a stroke added with an input asset), looking upstream and then,
        // for a node before the instance, downstream as far as the object's merge; empty when the chain has none.
        std::string strokeAssetOf(const NodeRef& node) const;
        // Rebuilds every asset instance made from an older registration of `assetType` (the ones in strokes, anywhere in the document) as one
        // undo step; returns how many. 0 leaves the undo stack alone.
        std::size_t reprocessStrokes(const std::string& assetType);
        // Adds a `geometry` node holding one primitive through `points` (a polyline, or with `cubic` Bezier control points in SVG order: anchor,
        // out handle, in handle, anchor ...; 3n+1 points open, 3n closed), a fill and/or stroke after it, in a shape object on top of the object's
        // merge, as one undo step. Returns the last node of the chain. Throws when `object` is not a layer or group or the points do
        // not fit the primitive.
        NodeRef addPath(const NodeRef& object, const std::vector<PathPoint>& points, bool closed, bool cubic, const PathLook& look, const std::string& name = "");
        // The same for anchors with handles, in the space of the object's contents: one primitive per contour, cubic where an anchor has a
        // handle, with their types. Throws as well when a contour has fewer than two anchors.
        NodeRef addPath(const NodeRef& object, const PathPoints& points, const PathLook& look, const std::string& name = "");
        // Adds a generator of the shape types (shapeTypes: rect, ellipse, polygon, star, circle, line) with `params` set, a fill and/or stroke after it
        // (appendLook), in a shape object on top of `object`'s merge, as one undo step "Add <title>" (shapeTitle). The generator is named `name`, else
        // after its type ("rect1"). Returns the last node of the chain. Throws std::runtime_error, changing nothing, when `object` is not a layer or
        // group, the type is not a shape type, or a parameter is not one of the generator's floats.
        NodeRef addShape(const NodeRef& object, const std::string& type, const std::map<std::string, float>& params, const PathLook& look,
                         const std::string& name = "");
        // Adds a text on top of a layer or group, its first baseline starting at (x, y), as one undo step; returns its shape object. With a
        // `box` (its width and height) it is area text, wrapped in the box whose top left corner is (x, y). An empty
        // font is the default one. A font that is not installed is kept by name (missingFonts). With `path` it runs along that curve. Throws
        // std::runtime_error for another parent, a size or a side of the box that is not above 0, or a curve that is none.
        NodeRef addText(const NodeRef& object, const std::string& text, float x, float y, const std::string& font, float size, const PathLook& look,
                        const std::string& name = std::string(), const std::optional<BLSize>& box = std::nullopt,
                        const std::optional<TextOnPath>& path = std::nullopt);
        // Where a drawing tool puts a new shape: the isolated layer or group, else the active layer, else the topmost layer, else a new layer
        // (added as its own undo step). With `create` false nothing is added: kNoNode stands for that new layer.
        NodeRef drawingTarget(const SelectionModel& selection, bool create = true);
        // The matrix from the content of the layer or group `object` to the document at the current time: its transform and those of the layers
        // and groups around it, offsets included; the identity for kNoNode.
        jitnodes::Matrix2D contentToDocument(const NodeRef& object);
        // The generator (a node of shapeTypes) at the start of `node`'s chain; kNoNode for a path, an object or another chain.
        NodeRef shapeGenerator(const NodeRef& node) const;
        // The node whose result is the generator's outline: the Glyphs node after a Text node, else the generator.
        NodeRef outlineNodeOf(const NodeRef& generator) const;
        // Bakes a shape into a path (docs/pen-plan.md, PI-27): a node that holds the points it has now, with their types, in place of its chain
        // up to `node`; for the shape object, a look or a brush up to its last edit node, before its transforms. Keys and expressions of what is
        // baked go. Texts become outlines. Returns the path's node; one undo step "Make Path". Throws std::runtime_error with the reason when
        // there is nothing to bake.
        NodeRef makePath(const NodeRef& node);
        // The same without an undo step.
        NodeRef makePathLive(const NodeRef& node);
        // An edit node behind `after` in its chain, without an undo step.
        NodeRef insertEditNodeLive(const NodeRef& after);
        // Replaces the shape's generator by a `geometry` node holding the outline it makes now (its expressions and keys go), wired where the
        // generator was, under the generator's name, as one undo step "Convert to Path"; its points can then be edited. Returns the path node.
        // A text becomes a path of its glyphs' contours, one shape per glyph, where they are drawn now (along its curve, when it has one).
        // Throws std::runtime_error, changing nothing, when `node`'s chain starts with no generator of shapeTypes, or it draws nothing.
        NodeRef convertToPath(const NodeRef& node);
        // The same for the texts these nodes are or are in, as one undo step "Convert to Outlines"; returns how many became paths (one that
        // draws nothing stays a text).
        std::size_t convertTextsToOutlines(const std::vector<NodeRef>& texts);

        // AN-22: references to parameters, what "Copy reference" and "Paste reference" carry.
        // The expression that reads `param` of `node` from anywhere in the document: `ch("/A/G/circle1/circle1_xform/tx")`. Throws
        // std::runtime_error for no such node or no such float parameter.
        std::string parameterReference(const NodeRef& node, const std::string& param) const;
        // True when `text` is such an expression and nothing else.
        static bool isParameterReference(const std::string& text);
        // `reference` as `reader` reads it: `ch()` of the shortest relative path, or of the absolute one when `absolute`. Throws
        // std::runtime_error when `reference` is no parameterReference text or its parameter is not in this document.
        std::string referenceFrom(const NodeRef& reader, const std::string& reference, bool absolute);
        // Sets `param` of `reader` to referenceFrom(reader, reference, absolute), as one undo step "Paste Reference". Returns why not (no
        // reference, a parameter gone, a parameter reading itself, an expression the parser refuses), empty when done.
        std::string pasteReference(const NodeRef& reader, const std::string& param, const std::string& reference, bool absolute);
        // TC-16: renames the layer, group or shape object `object` (any node of a shape's chain stands for its shape object) to `label`, as one
        // undo step "Rename": the node name becomes identifierOf(label), made unique in its network (kept when it already is that), through
        // Network::renameNode so expressions that name it follow; a shape object's "<old>_geo" geometry node becomes "<new>_geo"; the label
        // tag (objectLabel) is kept only while the label differs from the new name. Leading and trailing spaces are dropped. Returns the
        // object. Throws std::runtime_error, changing nothing, for an empty label or a node that stands for no object.
        NodeRef renameObject(const NodeRef& object, const std::string& label);
        // Gives the object `label` and keeps its node name (what the shape tools do: Rectangle1 shows as "Rectangle 1"), as one undo step
        // "Rename"; the tag goes when the label is the name. Throws as renameObject.
        NodeRef setObjectLabel(const NodeRef& object, const std::string& label);
        // What the hints call `node`: the label (objectLabel) of the object it is or stands for (itemOf), else its own name; "" for no node.
        std::string itemLabel(const NodeRef& node);
        // The points of the outline `item`'s chain starts with (a shape object: its shape's): a path's (pathPoints), or what its generator
        // makes now (read only).
        std::vector<PathPoint> outlinePoints(const NodeRef& item);
        // The `geometry` node that feeds `node` along input 0 (the node itself when it is one); an invalid ref when there is none.
        NodeRef pathNodeOf(const NodeRef& node) const;
        // Points of a `geometry` node, all primitives in order.
        std::vector<PathPoint> pathPoints(const NodeRef& pathNode) const;
        // Replaces the points as one undo step. Same count: the points move. Another count: only for a single primitive, whose kind and closed
        // flag stay (a cubic one must still fit its layout).
        void setPathPoints(const NodeRef& pathNode, const std::vector<PathPoint>& points);
        // Opens or closes a single-primitive path as one undo step (a cubic one must still fit).
        void setPathClosed(const NodeRef& pathNode, bool closed);
        bool pathClosed(const NodeRef& pathNode) const;
        bool pathCubic(const NodeRef& pathNode) const;

        // The geometry the document's render node draws: the cooked result of whatever node is wired into it (the layers' merge), with each
        // primitive carrying its fill.* / stroke.* attributes. Null when there is no render node (nothing is displayed, so there is nothing to pick
        // or edit), nothing is wired into it, or the graph fails to cook. Not const because cooking caches in the network.
        jitnodes::GeometryHandle artwork();
        // After an import or a load each line of a text is a box of its size, with its first letter's shape key, until something needs the
        // outlines. artwork() and cook() give outlines; these two give them only for the texts that reach into `area` (points) or belong to
        // `nodes`, and leave the others as they are: for drawing and picking a part of a large document.
        // @reflect ignore=true
        jitnodes::GeometryHandle artworkIn(const BLRect& area);
        jitnodes::GeometryHandle artworkOf(const std::vector<NodeRef>& nodes);
        // Outlines for every text (`which`: only these Glyphs nodes); for a caller that cooks the network itself.
        // @reflect ignore=true
        void showTexts(const std::function<bool(const NodeRef& glyphs)>& which = {});
        std::size_t unseenTexts() const { return unseen_.glyphs.size(); }
        using GraphDocument::cook;
        jitnodes::GeometryHandle cook(const NodeRef& ref) override;
        // The node whose picture is shown: the display node when it is a renderer, else the document's own render node; invalid when there is none.
        jitnodes::NodeId rendererNode() const;
        // Gives the document a renderer when it has none (the user deleted it): the full Render node, or with `proxy` the outline-only Proxy
        // Renderer, wired after the layers' merge (made too if missing) and shown. One undo step; returns the existing renderer when there is one.
        jitnodes::NodeId createRenderNode(bool proxy = false);
        // True when the document's render node is the outline-only Proxy Renderer.
        bool rendererIsProxy() const;
        // Swaps the document's render node between the full Render node and the Proxy Renderer: the same node id, name, place, wiring, tags and
        // page parameters, one undo step. Throws std::runtime_error when the document has no render node; does nothing when it already is that kind.
        void setRendererProxy(bool proxy);

        // ---- Render output ----
        // The image output node (jitnodes imageOut) that a render to disk writes, Houdini style: the render node says how the page is drawn
        // (its outputScale is the resolution), the output node where the frames go, in which format and which frames. outputNode is the first
        // one at the root wired from the end of the image chain, else from a node before it; invalid when there is none.
        NodeRef outputNode() const;
        // outputNode, or a new one wired from the image display node with `path` and the frame range as its frames, as one undo step. Throws
        // std::runtime_error when the document has no render node.
        NodeRef ensureOutputNode(const std::string& path);

        // ---- Image effects (EX-27, docs/image-effects-plan.md) ----
        // The picture goes from the render node through image nodes to the image display node (jitnodes Network::imageDisplayNode, tagged
        // document:image). All of it is graph: these read the wires and edit nodes and wires, so an edit in the graph view shows here too.
        // Each edit is one undo step and throws std::runtime_error when refused.
        // The image nodes in the order the picture goes through them.
        std::vector<NodeRef> imageEffects() const;
        // False when the wires do not lead from the render node to the image display node.
        bool imageEffectsJoined() const;
        // The node whose picture Camera view and the Preview panel show; the render node when none was set, invalid without one.
        NodeRef imageDisplay() const;
        // The render node (or an invalid ref) or an image node of the document's own graph.
        void setImageDisplay(const NodeRef& node);
        // Adds an effect (a type of effectTypes()) at the end; in an empty document it makes the render node too. The image outputs wired to the old end follow it.
        NodeRef addImageEffect(const std::string& type);
        // Deletes it and joins its neighbours, as deleting it in the graph view does.
        void removeImageEffect(const NodeRef& effect);
        void moveImageEffect(const NodeRef& effect, std::size_t index);

        // A layer or group whose structure is not what the document expects (a missing or doubled merge, a merge that is not shown), found
        // when a file loads. Loading changes nothing: the user decides whether to repair, because the odd structure may be deliberate.
        struct ObjectProblem {
            NodeRef object;
            std::string text;
        };
        const std::vector<ObjectProblem>& objectProblems() const { return objectProblems_; }
        // Repairs every flagged object as one undo step and clears the flags.
        void repairObjectProblems();

        // How many times the whole document was replaced (New, a load). Node ids start again each time, so what holds a node of the document
        // for longer than one call (a script's handle) remembers this and treats a different value as "the node is gone".
        std::uint64_t replaceCount() const { return replaceCount_; }

        // True while the document loads or saves itself, on whatever thread. Its own setters and newBlank throw std::runtime_error then.
        bool isLocked() const { return locked_.load(); }
        // Runs `work` with the document locked as a save locks it, on the caller's thread: how an export reads the document held still
        // (docs/io-plan.md section 3). Throws std::runtime_error, without running it, when the document is already locked.
        void runLocked(const std::function<void(const SketchDocument&)>& work);

        // Where load() and save() report how far they are and look for a cancel; a cancelled load leaves the document as it was and a
        // cancelled save writes nothing (both return false). Null (the default) means neither.
        void setTaskProgress(TaskProgress* progress) { taskProgress_ = progress; }
        // Why the last load or save refused (empty when it gave no reason); read after it has finished.
        const std::string& lastError() const { return lastError_; }

    protected:
        // The nodes that hold a layer, a group and the document together (a layer's or group's own transform and merge, the root merge and the
        // render node) cannot be deleted, and the transform's and the render node's input is fixed. Wiring into a merge stays free: that is how shapes join.
        std::string refuseGraphEdit(const NodeRef& node, bool removing) const override;
        // Also refuses a removal that would leave no artboard.
        std::string refuseGraphRemoval(const std::vector<NodeRef>& nodes) const override;
        std::string refuseGraphCopy(const NodeRef& node) const override;
        // Hands the render nodes the active artboard before anything draws.
        void graphChanged() override;
        // Nothing is added inside a locked layer, group or shape object, or one inside a locked one, and an artboard only at the root.
        std::string refuseGraphAdd(std::uint32_t scope, const std::string& type) const override;
        // AN-22: a `transform` added inside a shape object is named after the shape, "<shape>_xform" (then _xform2 ...).
        std::string defaultNodeName(std::uint32_t scope, const std::string& type) const override;
        // The tags that mark layers, groups and the document's own nodes cannot be added to or taken off a node: the document finds them by tag.
        std::string refuseTagEdit(const NodeRef& node, const std::vector<std::string>& tags) const override;
        // Those of refuseTagEdit and what starts with expose:, label:, swatch:, object: or document:. Of a parameter: kind:, group:, channel:,
        // combine:, choices:, quantity: and keys:, and on an instance the limits copied with them, unit:, min: and max:.
    public:
        bool isInternalTag(const NodeRef& node, const std::string& tag, const std::string& param = std::string()) const override;

    protected:
        void mendBeforeRemoval(const NodeRef& node) override;
        // The parameters of the instances of every symbol the edit touched.
        std::string settleGraphEdit(std::uint64_t since) override;
        // The kerning overrides of a text go along with its letters when it says something else.
        void mendAfterString(const NodeRef& node, const std::string& name, const std::string& before) override;
        void writeTextOnPath(const NodeRef& object, const TextOnPath& path);
        void writeDetached(const NodeRef& object);
        // The lens flares that use a light follow its name.
        void mendAfterRename(const NodeRef& node, const std::string& oldName, const std::string& oldLabel) override;
        // The .curvy file (docs/native-format.md): meta, then the page setup and other non-node information, the optional view, then the node graph.
        bool readFromFile(const std::string& path) override;
        bool writeToFile(const std::string& path) override;

    private:
        void requireSymbol(const NodeRef& symbol) const;
        // `symbol` contains an instance of `other`, however deep.
        bool symbolHolds(const NodeRef& symbol, const NodeRef& other) const;
        // Throws when an instance of `symbol` at `place` would put the symbol inside itself.
        void refuseNesting(const NodeRef& symbol, const NodeRef& place) const;
        // The same for the instances in these items, and for one whose symbol this document does not have.
        void checkInstances(const std::vector<NodeRef>& items) const;
        std::string freeSymbolLabel(const std::string& wanted, const NodeRef& except = kNoNode) const;
        // Gives an empty shape object the instance node that shows `definition`.
        // How an instance runs through its symbol, read before the copies that take its place are made.
        struct InstanceTiming {
            bool still = false;      // holds `heldFrame`
            bool plain = false;      // a constant speed, forwards: the keys can be moved to where the instance has them
            double heldFrame = 0.0;
            double speed = 1.0;
            double offset = 0.0;
        };
        InstanceTiming timingOf(const jitnodes::InstanceNode& instance) const;
        void retimeCopies(jitnodes::Network& copies, const InstanceTiming& timing);
        std::vector<NodeRef> detachLive(const NodeRef& object);
        // Makes the instance's parameter read the definition's.
        void follow(const NodeRef& instanceNode, const std::string& spare, const NodeRef& target, const std::string& param, bool text);
        // Gives every instance of the symbol the parameters it exposes and takes off the others; the names of those that had a value of their own.
        std::vector<std::string> settleInstances(const NodeRef& symbol);
        std::vector<std::string> pendingRewrites_;
        bool movingItems_ = false;   // what is being deleted comes back elsewhere, so texts stay on it
        // mergeAnimLayer's work without its undo step; throws (leaving the graph part-changed: the caller restores it) when refused.
        MergeResult foldAnimLayer(std::uint32_t id);
        NodeRef relabelObject(const NodeRef& node, const std::string& text, bool rename);
        // A geometry node holding what `make` returns for its shape key, and the look, in a shape object on top of `object`: one step "Add Path".
        NodeRef addPathGeometry(const NodeRef& object, const std::function<jitnodes::GeometryHandle(const std::string& key)>& make,
                                const PathLook& look, const std::string& name);
        // A copy of what this node makes now, null when that is nothing; and a points node holding it put in the generator's place.
        std::shared_ptr<jitnodes::Geometry> outlineToKeep(const NodeRef& last);
        // `last`: the node of the generator's chain whose result `outline` is.
        NodeRef replaceByPath(const NodeRef& generator, const NodeRef& last, const std::shared_ptr<jitnodes::Geometry>& outline);
        // outlineNodeOf, or the last of the edit nodes right behind it.
        NodeRef editedOutlineOf(const NodeRef& generator) const;
        // The item is locked, or a layer or group it is in is.
        bool lockedWithin(const NodeRef& item);
        void setItemOrder(const NodeRef& parent, const std::vector<NodeRef>& order, const std::string& description);
        // The items `nodes` stand for, without those inside another of them (unless that one is locked and `unlessLocked`).
        std::set<NodeRef> topItems(const std::vector<NodeRef>& nodes, bool unlessLocked);
        // Moves an item (a shape's generator, a layer's or group's node) by (dx, dy) in document space through its transform, as
        // transformItems does; no undo step, no event.
        void moveItemBy(const NodeRef& item, float dx, float dy);
        // The same for items copied together: a text on a curve that is one of them, or inside one, goes along with the curve.
        void moveCopiesBy(const std::vector<NodeRef>& copies, float dx, float dy);
        // `item` is one of `items` or inside one.
        bool isWithin(const NodeRef& item, const std::vector<NodeRef>& items) const;
        // ED-06: one item being transformed (ItemTransformSession): its transform node, and what it was when read.
        struct ItemTarget {
            NodeRef item;
            NodeRef xform;
            jitnodes::Matrix2D values;            // what its values did when read (pivot included, offset not)
            jitnodes::Matrix2D offset;
            jitnodes::Matrix2D parent;            // its parent's content to the document
            jitnodes::TransformValues start;
            bool written[6] = {false, false, false, false, false, false};   // tx ty rot sx sy skew written since it was read
            // TC-16: a rect / ellipse / polygon / star generator whose size a scale writes instead of the transform (scaleShapeSize), its
            // parameters as read, and whether they were written since. EX-32: a light's node, whose x and y take every transform.
            NodeRef generator;
            std::map<std::string, float> sizeStart;
            bool sizeWritten = false;
        };
        // TC-16: the generator parameters that make the item's shape drawn through `m` (document space) by changing its size and place
        // instead of its transform: only when `m` scales (a move is no size change), the scale is axis-aligned in the generator's own space,
        // and the shape keeps its kind (an unturned rect or ellipse; a polygon or star scaled the same both ways, not mirrored), and no value
        // to change is driven by an expression. False otherwise: the transform takes it.
        bool solveShapeSize(const ItemTarget& target, const jitnodes::Matrix2D& m, std::map<std::string, float>& out);
        // Writes them (writeGraphFloat), or with null puts back those written before.
        void writeShapeSize(ItemTarget& target, const std::map<std::string, float>* values);
        // Reads the item's transform at the current time, giving a shape a local transform (live) when it has none and centring a pivot that
        // does nothing yet. False with `why` when its parent is scaled to nothing.
        bool readItemTarget(const NodeRef& item, ItemTarget& out, std::string& why, TransformMode mode = TransformMode::Local);
        // The values that make the item drawn through `m` too; `changed` says which of tx ty rot sx sy skew differ from what was read. False
        // with `why` when the result flattens or a value to change is driven by an expression.
        bool solveItemTarget(const ItemTarget& target, const jitnodes::Matrix2D& m, jitnodes::TransformValues& out, bool changed[6], std::string& why);
        // Writes them (writeGraphFloat): the changed values, and those written before that are back to what was read. No event.
        void writeItemTarget(ItemTarget& target, const jitnodes::TransformValues& values, const bool changed[6]);
        friend class ItemTransformSession;
        friend class ArtboardSession;
        friend class CameraSession;
        // Gives the transform node `xform` the offset `offset` and rewrites its values so that offset x values(t) is wanted(t) at every time:
        // plain values are set, keyed ones get keys at the key times (else a key on every frame), checked at every frame and key. `rotationShift`
        // says how far the new rotation is from the old one at a time, to choose among the rotations that give the same matrix; `moreKeyTimes`
        // are times where `wanted` has keys of its own (a group's), which get keys too, and `wantedAnimated` says `wanted` changes over time
        // by itself (a group's expression). False, with `why` and nothing changed, when that cannot be done. No undo step, no event.
        bool rewriteTransform(const NodeRef& xform, const jitnodes::Matrix2D& offset, const std::function<jitnodes::Matrix2D(double)>& wanted,
                              const std::function<double(double)>& rotationShift, const std::set<double>& moreKeyTimes, bool wantedAnimated,
                              std::string& why);
        // Whether the transform node's values have keys or an expression; their key times are added to `keyTimes`.
        bool transformAnimation(const NodeRef& xform, std::set<double>& keyTimes);
        // ED-04: keeps what `item` draws while it moves to a parent whose space is `relative(t)` from its old one (old parent's content to new
        // parent's content): a static one goes into the item's offset, an animated one rewrites its values (rewriteTransform). A shape that
        // needs it is given a local transform. `shift` is how far the rotation turns at t compared with now. False with `why` when it cannot.
        bool carryItem(const NodeRef& item, const std::function<jitnodes::Matrix2D(double)>& relative, const std::function<double(double)>& shift,
                       bool animated, const std::set<double>& keyTimes, std::string& why);
        // The matrix from `object`'s content to the document at t (the transforms of it and the layers and groups around it; identity for
        // kNoNode); `animated` and `keyTimes` gather their animation, `rotation` the sum of their rotations at t.
        jitnodes::Matrix2D contentToDocumentAt(const NodeRef& object, double t, double* rotation = nullptr);
        bool chainAnimation(const NodeRef& object, std::set<double>& keyTimes);
        // Before a move of `moving` (items, each with its nodes) out of their network into `target`'s: the `node.param` and `parent.param`
        // references the move would split (a moving node reading one that stays, or the other way round, or parent. that would read another
        // layer or group) become paths to the same parameters, live, so relinkMovedPaths can follow them.
        void splitReferencesToPaths(const std::vector<NodeRef>& moving, const NodeRef& target);
        // After an edit that moved nodes (`moves`, from jitnodes::allPathLinks's `links` taken before it): points every path at its target's
        // new place as its own undo step (merged by the caller), or throws std::runtime_error, changing nothing, when a target is gone.
        void relinkMovedPaths(const std::vector<jitnodes::PathLink>& links, const jitnodes::ChainMoves& moves);
        // Keeps what relinkPaths rewrote for onPathsRewritten, which flushRewrites fires (after the edit's undo step) and forgets.
        void reportRewrites(const jitnodes::Relinked& relinked);
        void flushRewrites();
        // The refusal of a move of `items` into `parent` (a parent scaled to nothing), then carryItem for each, live; a refusal restores the
        // graph to `before` and throws std::runtime_error with the reason.
        void carryInto(const std::vector<NodeRef>& items, const NodeRef& parent, const jitnodes::GraphSnapshot& before);
        OffsetResult editOffsets(const std::vector<NodeRef>& items, const std::string& description, TransformMode mode,
                                 const std::function<bool(const NodeRef& xform, std::string& why)>& edit);
        // pasteItems; with `place` false the items stay where their nodes put them (a move between parents, which carryItem made exact).
        // `moves`, when given, is set to where each copied node went (from where it was copied, as copyItems wrote it).
        // Each symbol the items show, those inside symbols too, after the ones it shows itself.
        std::vector<NodeRef> symbolsWithin(const std::vector<NodeRef>& items) const;
        // Finds or adds the symbol `clip` for a paste and says in `moves` what it is called here.
        void pasteSymbol(const jitnodes::NodeClip& clip, std::uint32_t uid, bool sameDocument, jitnodes::ChainMoves& moves);
        std::vector<NodeRef> pasteCopiedItems(const std::string& text, const NodeRef& parent, float dx, float dy, bool place,
                                              jitnodes::ChainMoves* moves = nullptr, const std::string& description = std::string());
        // The box of what the items (a shape's generator, a layer's or group's node) draw in the cooked artwork; false when nothing.
        bool itemsBounds(const std::vector<NodeRef>& items, double& x0, double& y0, double& x1, double& y1);
        // Locks the document for as long as it lives, so readFromFile / writeToFile set it first and release it on the way out.
        class LockGuard {
        public:
            explicit LockGuard(SketchDocument& document) : document_(document) { document_.locked_.store(true); }
            ~LockGuard() { document_.locked_.store(false); }
            LockGuard(const LockGuard&) = delete;
            LockGuard& operator=(const LockGuard&) = delete;

        private:
            SketchDocument& document_;
        };

        // The texts whose letters are still boxes.
        struct Unseen {
            struct Place {
                std::uint32_t uid = 0;
                BLBox box;
            };
            std::unordered_map<std::uint32_t, NodeRef> glyphs;   // the Glyphs nodes, by uid
            std::vector<Place> places;                            // where they are in `placed`
            jitnodes::GeometryHandle placed;
            std::uint64_t mark = 0;                               // changesSince's, when they were last looked at
        };
        void leaveTextsUntilSeen();
        void showText(std::uint32_t uid);
        void showTextsOf(const std::vector<NodeRef>& nodes);
        void placeTexts(const jitnodes::Geometry& geometry);
        Unseen unseen_;

        // Visits every Image node, those in asset instances too.
        void forEachImageNode(const std::function<void(const NodeRef& node)>& visit) const;
        // The embedded pictures a save writes, by their key; null for a missing one.
        std::map<std::string, PictureHandle> embeddedPictures(const std::function<bool(const NodeRef& node)>& among = nullptr) const;
        // The file's `pictures` section, when there is anything to say.
        void writePictures(json5::builder& b, const std::string& path) const;
        // Writes the pictures that the folder beside `path` does not have yet.
        void writePictureFolder(const std::string& path) const;

        void requireUnlocked() const;
        // Visits every Text node; `inAsset`: it is in an asset instance.
        void forEachTextNode(const std::function<void(const NodeRef& node, bool inAsset)>& visit) const;
        void install(const std::string& name, float width, float height, float ppi, ColorSpace colorMode, const newui::Color& pageColor,
                     const DocumentUnits& units = DocumentUnits());
        void changed();
        // Runs `edit` (which changes palettes_ and must not throw after it has changed anything) and records the before and after as one undo step.
        // `withGraph`: the edit also changes nodes (linked swatches), and undo and redo restore the graph with the palettes.
        void editPalettes(const std::string& description, const std::function<void()>& edit, bool withGraph = false);
        // Same for guides_: runs `edit` and records the before and after as one undo step (nothing when the list did not change).
        void editGuides(const std::string& description, const std::function<void()>& edit);
        void requireGuidesUnlocked() const;
        // Same for trace_ (the shapes only; visible and locked are not part of a step).
        void editTrace(const std::string& description, const std::function<void()>& edit);
        // Every node of every network, subnets included.
        void forEachNode(const std::function<void(jitnodes::Network&, jitnodes::NodeId)>& visit);
        // Every colour row of the graph: the node, its colour and the swatch link it is tied to (0 for none).
        struct ColorRow {
            NodeRef node;
            Swatch color;
            std::uint32_t link = 0;
        };
        std::vector<ColorRow> colorRows();
        // Gives the colour rows tied to swatch `link` the swatch's colour (`color` null: drops the tie and keeps their colours).
        void applyLink(std::uint32_t link, const Swatch* color);
        Palette& paletteAt(std::size_t index);
        Swatch& swatchAt(std::size_t palette, std::size_t index);
        void clampActivePalette();
        void palettesChanged() {
            onPalettesChanged(*this);
        }
        void findObjectProblems(const jitnodes::Network& network, std::vector<jitnodes::NodeId>& path);

        std::vector<ObjectProblem> objectProblems_;
        std::uint64_t replaceCount_ = 0;
        std::atomic<bool> locked_{false};
        TaskProgress* taskProgress_ = nullptr;
        std::string lastError_;

        // The active artboard's values; the default page for a graph without artboards (one loaded with graphFromText).
        Artboard page() const;
        void requireArtboard(const NodeRef& node) const;
        // setGraphFloats when there is something to write.
        void editArtboard(const NodeRef& node, const std::map<std::string, float>& values, const std::string& description);
        // Why the artboard cannot be given `rect` now, "" when it can; and giving it, with no undo step and nothing fired.
        std::string refuseArtboardRect(const NodeRef& node, const BLRect& rect);
        void writeArtboardRect(const NodeRef& node, const BLRect& rect);
        // Gives a graph without artboards its page, as one undo step.
        void addPage(const BLRect& rect, const newui::Color& color, const std::string& description);
        mutable jitnodes::NodeId activeArtboard_ = jitnodes::invalidNodeId;   // activeArtboard() picks the first when it is gone
        void requireCamera(const NodeRef& node) const;
        void requireImageEffect(const NodeRef& node) const;
        // The changed values, with no undo step or event.
        void writeCameraFraming(const NodeRef& node, const BLPoint& centre, double zoom, double rotation);
        // Tells the render nodes the active artboard and camera.
        void pushActive();
        mutable jitnodes::NodeId activeCamera_ = jitnodes::invalidNodeId;     // activeCamera() picks the first when it is gone

        std::string name_ = "Untitled";
        float ppi_ = 72.0f;
        DocumentUnits units_;
        ColorSpace colorMode_ = ColorSpace::RGB;
        std::vector<Palette> palettes_ = {makeDefaultPalette()};
        std::size_t activePalette_ = 0;
        std::vector<Swatch> recent_;
        std::vector<Guide> guides_;
        RulerOrigin rulerOrigin_;
        bool guidesLocked_ = false;
        bool guidesVisible_ = false;
        TraceLayer trace_;
        ViewState viewState_;
        std::string snapshot_;
        PictureStorage pictureStorage_ = PictureStorage::Package;
        FrameRange frameRange_;
        std::optional<FrameRange> workRange_;   // as set; workRange() clips it
        DocumentMetadata metadata_;
        int savedFormatVersion_ = 0;
        std::string savedAppVersion_;
        bool stampingSave_ = false;   // save() is writing: writeToFile stamps created / modified
        // One undo step `description` that gives the metadata the editable fields of `after` (created and modified stay).
        void editMetadata(const std::string& description, const DocumentMetadata& after);
    };

}
