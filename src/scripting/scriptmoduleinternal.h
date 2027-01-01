#pragma once

// What the files of the `curvy` Python module share (scriptmodule.cpp and the script*.cpp bind files): the script-side classes, the
// conversions between Python values and document values, and the bind functions registerCurvyModule calls. Private to src/scripting.

#include "curvy/scripting/scriptmodule.h"

#include "curvy/document/inputattributes.h"
#include "curvy/document/inputstroke.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/userassetlibrary.h"

#include <pyGuard.h>
#include <pyHandles.h>

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace py = pybind11;

namespace curvy {

    namespace scripting::detail {

        using Rgba = std::tuple<float, float, float, float>;
        using OptionalRgba = std::optional<Rgba>;
        using PointList = std::vector<std::pair<float, float>>;

        void notifyFileHook(bool contentReplaced);

        // Held by every script object that reaches into the document: a document that closed turns into an error, not a crash.
        class DocumentGuard {
        public:
            DocumentGuard(SketchDocument& document, ScriptTransaction& transaction)
                : document_(&document), transaction_(&transaction) {}

            SketchDocument& get() const {
                if (document_.get() == nullptr) {
                    throw std::runtime_error("the document is closed");
                }
                return *document_.get();
            }

            ScriptTransaction& transaction() const { return *transaction_; }

        private:
            ScriptDocumentRef document_;
            ScriptTransaction* transaction_;
        };

        // Around a call that moves or clears the undo history: what the script did so far is closed as a step first and a new one starts
        // after, so the depth the transaction noted stays meaningful.
        class HistoryChange {
        public:
            explicit HistoryChange(const DocumentGuard& guard) : document_(guard.get()), transaction_(guard.transaction()) {
                covered_ = transaction_.covers(document_);
                if (covered_) {
                    transaction_.end();
                }
            }

            ~HistoryChange() {
                if (covered_) {
                    transaction_.begin(document_);
                }
            }

            HistoryChange(const HistoryChange&) = delete;
            HistoryChange& operator=(const HistoryChange&) = delete;

        private:
            SketchDocument& document_;
            ScriptTransaction& transaction_;
            bool covered_ = false;
        };

        class ScriptDocument {
        public:
            ScriptDocument(SketchDocument& document, ScriptTransaction& transaction, SelectionModel* selection, SnapOptions* snap)
                : guard_(std::make_shared<DocumentGuard>(document, transaction)), selection_(selection), snap_(snap) {}

            SketchDocument& get() const { return guard_->get(); }
            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            SelectionModel* selection() const { return selection_; }
            SnapOptions* snap() const { return snap_; }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            SelectionModel* selection_;
            SnapOptions* snap_;
        };

        NodeRef refOf(SketchDocument& document, const py::object& value);
        py::object wrapNode(SketchDocument& document, const NodeRef& ref);

        // `doc.assets`: the asset operations that rewrite nodes, as undo steps of the document (the functions of jitnodes.assets act on a bare
        // network and would bypass the document's undo stack and shape sync).
        class ScriptAssets {
        public:
            explicit ScriptAssets(std::shared_ptr<DocumentGuard> guard) : guard_(std::move(guard)) {}

            std::size_t updateInstances(const std::optional<std::string>& name) const {
                jitnodes::python::EventRestriction::checkLibrary("update_instances");
                SketchDocument& doc = guard_->get();
                const jitnodes::GraphSnapshot before = doc.snapshotGraph();
                const std::size_t count = jitnodes::updateAssetInstances(doc.network(), name ? *name : std::string());
                if (count > 0) {
                    doc.commitGraphEdit(before, "Update assets");
                }
                return count;
            }

            py::object unlock(const py::object& node) const {
                SketchDocument& doc = guard_->get();
                const NodeRef ref = refOf(doc, node);
                jitnodes::python::EventRestriction::checkNode(node.cast<const jitnodes::python::PyNode&>().network(), ref.id, "unlock");
                jitnodes::Network& network = doc.networkOf(ref.scope);
                if (!doc.hasNode(ref) || !network.node(ref.id).isAssetInstance() || doc.instanceNodeOf(ref) == ref) {
                    throw std::runtime_error("the node is not an asset instance");
                }
                const jitnodes::GraphSnapshot before = doc.snapshotGraph();
                jitnodes::unlockAssetInstance(network, ref.id);
                doc.commitGraphEdit(before, "Unlock asset");
                return wrapNode(doc, ref);
            }

            // Publishes a subnet of the document as an input asset (a file in the user's library folder, installed), so it can be named by
            // curvy.input.process() and Object.add_stroke(). Not undoable: the document is not changed.
            std::string publishInput(const py::object& node, const std::string& name) const {
                jitnodes::python::EventRestriction::checkLibrary("publish_input");
                SketchDocument& doc = guard_->get();
                const NodeRef ref = refOf(doc, node);
                if (!doc.hasNode(ref) || doc.node(ref).childNetwork() == nullptr) {
                    throw std::invalid_argument("the node is not a subnet");
                }
                const std::filesystem::path& folder = userassetlibrary::activeUserFolder();
                if (folder.empty()) {
                    throw std::runtime_error("the input asset library folder is not known (no editor window)");
                }
                const std::string type = name.empty() ? doc.node(ref).name() : name;
                const std::string problem = userassetlibrary::publish(doc.networkOf(ref.scope), ref.id, type, folder);
                if (!problem.empty()) {
                    throw std::invalid_argument(problem);
                }
                return type;
            }

            // Puts the registered definition of the input asset back into the subnet. One undo step.
            void revertInput(const py::object& node, const std::string& name) const {
                SketchDocument& doc = guard_->get();
                const NodeRef ref = refOf(doc, node);
                if (!doc.hasNode(ref) || doc.node(ref).childNetwork() == nullptr) {
                    throw std::invalid_argument("the node is not a subnet");
                }
                const jitnodes::GraphSnapshot before = doc.snapshotGraph();
                const std::string problem = userassetlibrary::revert(doc.networkOf(ref.scope), ref.id, name);
                if (!problem.empty()) {
                    throw std::invalid_argument(problem);
                }
                doc.commitGraphEdit(before, "Revert input asset");
            }

            std::string strokeAsset(const py::object& node) const {
                SketchDocument& doc = guard_->get();
                return doc.strokeAssetOf(refOf(doc, node));
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
        };

        // A layer or a group.
        class ScriptObject {
        public:
            ScriptObject(std::shared_ptr<DocumentGuard> guard, NodeRef ref)
                : guard_(std::move(guard)), ref_(ref), replaceCount_(guard_->get().replaceCount()) {}

            // Ids start again when the whole document is replaced (New, open), so an object from before may share its id with an
            // unrelated one now: it counts as gone.
            bool stale() const { return guard_->get().replaceCount() != replaceCount_; }

            SketchDocument& document() const {
                if (stale()) {
                    throw std::runtime_error("the object no longer exists");
                }
                return guard_->get();
            }
            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            const NodeRef& ref() const { return ref_; }
            const NodeRef& liveRef() const {
                (void)document();
                return ref_;
            }

            // The object may have been deleted or replaced (undo, move) since the script got it.
            jitnodes::Node& node() const {
                SketchDocument& doc = document();
                if (!doc.hasNode(ref_)) {
                    throw std::runtime_error("the object no longer exists");
                }
                return doc.node(ref_);
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            NodeRef ref_;
            std::uint64_t replaceCount_;
        };

        // An object that is a light (SketchDocument::isLight).
        class ScriptLight : public ScriptObject {
        public:
            using ScriptObject::ScriptObject;

            Light values() const { return document().light(liveNode()); }
            // Its light node's parameters, as one undo step.
            void set(const std::map<std::string, float>& values) const;

        private:
            const NodeRef& liveNode() const {
                (void)node();
                return ref();
            }
        };

        // The picture of a file, linked or embedded; std::runtime_error when it cannot be read.
        PictureHandle pictureFrom(const std::string& path, bool linked);

        // An object that is an image (SketchDocument::isImage).
        class ScriptImage : public ScriptObject {
        public:
            using ScriptObject::ScriptObject;

            const jitnodes::Node& imageNode() const { return document().node(inner()); }
            // Its Image node's parameters, as one undo step.
            void set(const std::map<std::string, float>& values, const std::string& description) const;
            // Shows the picture of this file, linked or embedded. std::runtime_error when it cannot be read.
            void setFile(const std::string& path, bool linked) const;

        private:
            NodeRef inner() const;
        };

        // A symbol's definition (SketchDocument::isSymbol), and an object that is an instance of one.
        class ScriptSymbol : public ScriptObject {
        public:
            using ScriptObject::ScriptObject;
        };
        class ScriptInstance : public ScriptObject {
        public:
            using ScriptObject::ScriptObject;
        };
        void bindSymbols(py::module_& module);

        // An object that is a stored path (storedPathOf).
        class ScriptPath : public ScriptObject {
        public:
            using ScriptObject::ScriptObject;

            // Its geometry node.
            NodeRef pathNode() const;
        };
        void bindPath(py::module_& module);
        // Document.point_selection.
        // Document.join.
        py::object joinPaths(const ScriptDocument& d, const ScriptPath& first, long firstIndex, const ScriptPath& second, long secondIndex);
        py::list pointSelectionOf(const ScriptDocument& d);
        void setPointSelection(const ScriptDocument& d, const std::vector<std::pair<py::object, std::vector<long>>>& points);

        // An object that is a text (SketchDocument::isText).
        class ScriptText : public ScriptObject {
        public:
            using ScriptObject::ScriptObject;

            const jitnodes::Node& textNode() const { return document().node(inner()); }
            // Its Text node's parameters, each call one undo step.
            void setFloat(const std::string& name, float value) const;
            void setString(const std::string& name, const std::string& value) const;
            // Area text wrapped in a box this wide and high, or point text for none.
            void setBox(const std::optional<std::pair<float, float>>& box) const;
            // This much of it shows, by characters unless it is by words or lines already, or all of it for none.
            void setReveal(const std::optional<float>& amount) const;

        private:
            NodeRef inner() const;
        };

        // What is selected in the editor: shared with the canvas, graph view and panels, so a script's change shows there and a user's
        // pick is what the script reads. Changing it is not an undo step.
        class ScriptSelection {
        public:
            ScriptSelection(std::shared_ptr<DocumentGuard> guard, SelectionModel& model) : guard_(std::move(guard)), model_(&model) {}

            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            SelectionModel& model() const {
                SketchDocument& doc = guard_->get();
                if (model_->document() != &doc) {
                    throw std::runtime_error("the selection no longer belongs to this document");
                }
                return *model_;
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            SelectionModel* model_;
        };

        // curvy.input.Stroke: the samples of one pen or mouse stroke, a plain copy that touches no document. `processed` is the geometry an
        // input asset made from it (null before curvy.input.process): its attributes may differ from the samples' (an asset adds, drops
        // and reshapes them).
        struct ScriptStroke {
            StrokeData data;
            jitnodes::GeometryHandle processed;

            jitnodes::GeometryHandle geometry() const {
                return processed ? processed : InputAttributePipeline::standard().build(data);
            }
        };

        // Conversions and lookups (scriptmoduleinternal.cpp).
        py::list wrapObjects(const std::shared_ptr<DocumentGuard>& guard, const std::vector<NodeRef>& refs);
        py::object wrapObject(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref);
        py::object wrapAny(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref);
        py::object wrapOptional(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref);
        std::vector<NodeRef> refsOf(SketchDocument& document, const py::sequence& values);
        std::uint32_t scopeFor(SketchDocument& document, const py::object& parent);
        jitnodes::KeyInterp interpFrom(const std::string& name);
        const char* interpName(jitnodes::KeyInterp interp);
        jitnodes::KeyTangent tangentFrom(const std::string& name);
        std::uint32_t layerArg(SketchDocument& document, const py::handle& layer);
        std::vector<KeyRef> keyRefsOf(SketchDocument& document, const py::iterable& keys);
        py::list keyTuples(SketchDocument& document, const std::vector<KeyRef>& keys);
        newui::Color colorOf(const Rgba& value);
        Rgba rgbaOf(const newui::Color& color);
        std::string colorModeName(ColorSpace mode);
        ColorSpace colorModeFrom(const std::string& name);
        LengthUnit lengthUnitFrom(const std::string& name);
        AngleUnit angleUnitFrom(const std::string& name);
        py::list nodesOfShapeKeys(const ScriptDocument& d, const std::vector<std::string>& keys);
        std::string criterionText(const py::handle& value, bool colour);
        std::vector<std::string> keysWhere(const ScriptDocument& d, const py::kwargs& criteria);
        TransformMode transformModeArg(const std::string& mode);
        NodeRef pathNodeFor(SketchDocument& document, const py::object& node);
        jitnodes::Primitive outlinePrimitive(SketchDocument& document, const py::object& node);
        std::size_t pointIndex(std::size_t size, long index);
        std::map<std::string, float> lookValues(const OptionalRgba& color);
        ShapePart scrubPartOf(const std::string& part);
        py::object lookColor(SketchDocument& document, const py::object& node, SketchDocument::LookKind kind);
        std::vector<SketchDocument::PathPoint> pathPointsOf(const PointList& points);
        PointList pointListOf(const std::vector<SketchDocument::PathPoint>& points);
        jitnodes::GeometryHandle strokeForDocument(const ScriptStroke& stroke, bool withAsset);
        SketchDocument::PathLook lookOf(const OptionalRgba& fill, const OptionalRgba& stroke, float strokeWidth);
        std::vector<NodeRef> itemRefs(SketchDocument& doc, const py::iterable& items);
        jitnodes::Matrix2D matrixFrom(const py::sequence& values);
        jitnodes::Matrix2D aroundPoint(const jitnodes::Matrix2D& m, const BLPoint& at);
        BLPoint aboutPoint(const ScriptDocument& d, const py::iterable& items, const py::object& about);
        py::tuple transformItemsBy(const ScriptDocument& d, const py::iterable& items, const jitnodes::Matrix2D& m, const std::string& description,
                                   const std::string& mode);
        py::object addShapeTo(const ScriptObject& o, const std::string& type, const std::map<std::string, float>& params, const OptionalRgba& fill,
                              const OptionalRgba& stroke, float strokeWidth, const std::string& name);

        // A function that runs `original` on the main thread (scriptmodule.cpp, see setScriptMainThreadPoster).
        py::object guarded(const py::object& original);
        // Raises ValueError with `error` unless it is empty (scriptrings.cpp; the rings and scrubs calls use it).
        void requireDone(const std::string& error);

        // The editor hosts the setters in scriptmodule.cpp fill (each defined in the file of its bind function).
        ScriptCommandHost*& commandHost();
        ScriptRings*& ringsHost();
        ScriptScrubs*& scrubsHost();
        const ScriptActivityHost*& activityHost();
        const FormatRegistry*& formatsHost();
        const ScriptTimelineHost*& timelineHost();

        // The bind functions, in the order registerCurvyModule calls them.
        void bindSwatches(py::module_& module);
        // Gradient, GradientStop, Fill and Stroke, and Document.fill_of and stroke_of.
        void bindGradients(py::module_& module);
        void bindSelection(py::module_& module);
        void bindObject(py::module_& module);
        // curvy.Document, made in scriptdocument.cpp; its methods are added by area in the files named after them, in this order.
        void bindDocument(py::module_& module);
        py::class_<ScriptDocument> documentClass(py::module_& module);
        void bindDocumentItems(py::module_& module);
        void bindDocumentShapes(py::module_& module);
        void bindDocumentTrace(py::module_& module);
        void bindDocumentAnimation(py::module_& module);
        void bindDocumentMetadata(py::module_& module);
        // `curvy.Artboard`: an artboard of a document, by its node.
        class ScriptArtboard {
        public:
            ScriptArtboard(std::shared_ptr<DocumentGuard> guard, NodeRef ref)
                : guard_(std::move(guard)), ref_(ref), replaceCount_(guard_->get().replaceCount()) {}

            // Raises when the artboard was deleted, or the whole document replaced (ids start again then).
            SketchDocument& document() const {
                SketchDocument& doc = guard_->get();
                if (doc.replaceCount() != replaceCount_ || !artboards::isArtboard(doc.network(), ref_.id)) {
                    throw std::runtime_error("the artboard no longer exists");
                }
                return doc;
            }
            const NodeRef& ref() const { return ref_; }
            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            Artboard values() const { return document().artboard(ref_); }
            bool same(const ScriptArtboard& other) const {
                return &guard_->get() == &other.guard_->get() && ref_ == other.ref_ && replaceCount_ == other.replaceCount_;
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            NodeRef ref_;
            std::uint64_t replaceCount_;
        };
        // The artboard's reference, checked to be one of this document.
        inline NodeRef artboardRef(const ScriptDocument& d, const ScriptArtboard& artboard) {
            if (&artboard.document() != &d.get()) {
                throw std::invalid_argument("the artboard belongs to another document");
            }
            return artboard.ref();
        }
        // Artboard, and the Document's artboards.
        void bindArtboards(py::module_& module);
        // Camera, the Document's cameras and what its render shows.
        void bindCameras(py::module_& module);
        void bindCommands(py::module_& curvy);
        void bindRings(py::module_& curvy);
        void bindScrubs(py::module_& curvy);
        void bindActivity(py::module_& curvy);
        // curvy.formats and the Document's import_file, place and export_file.
        void bindFormats(py::module_& curvy);
        void bindTimeline(py::module_& curvy);
        void bindInput(py::module_& curvy);

    }

}
