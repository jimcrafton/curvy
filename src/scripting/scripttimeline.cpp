#include "scriptmoduleinternal.h"

#include "curvy/document/timelinecurves.h"
#include "curvy/document/timelinerows.h"

namespace curvy {

    namespace scripting::detail {

        const ScriptTimelineHost*& timelineHost() {
            static const ScriptTimelineHost* host = nullptr;
            return host;
        }

        const ScriptTimelineHost& requireTimeline() {
            const ScriptTimelineHost* host = timelineHost();
            if (host == nullptr || host->timeline == nullptr || host->document == nullptr) {
                throw std::runtime_error("the editor's timeline is not available here");
            }
            return *host;
        }

        // One row of the timeline as a script sees it: a snapshot.
        struct ScriptTimelineRow {
            std::string kind, label, param, expression;
            int depth = 0;
            std::uint32_t layer = 0;
            std::uint32_t layerColour = 0;
            bool open = true, stepped = false, muted = false;
            py::object object, node;
            std::vector<double> frames;
        };

        const char* rowKindName(TimelineRowKind kind) {
            switch (kind) {
                case TimelineRowKind::Document:
                    return "document";
                case TimelineRowKind::Layer:
                    return "layer";
                case TimelineRowKind::Group:
                    return "group";
                case TimelineRowKind::Camera:
                    return "camera";
                case TimelineRowKind::Artboard:
                    return "artboard";
                case TimelineRowKind::Weights:
                    return "weights";
                case TimelineRowKind::Instance:
                    return "instance";
                case TimelineRowKind::Weight:
                    return "weight";
                case TimelineRowKind::Param:
                    break;
            }
            return "param";
        }

        void bindTimeline(py::module_& curvy) {
            py::module_ timeline = curvy.def_submodule("timeline", "The editor's timeline: its rows and the keys picked in it.");
            py::class_<ScriptTimelineRow>(timeline, "Row", "One row of the timeline (a snapshot).")
                .def_readonly("kind", &ScriptTimelineRow::kind, "'document', 'layer', 'group', 'camera', 'artboard' (one with keys), 'param', 'weights' (the Layer weights group) or 'weight' (a layer's keyed weight; `layer` says which).")
                .def_readonly("depth", &ScriptTimelineRow::depth)
                .def_readonly("label", &ScriptTimelineRow::label)
                .def_readonly("object", &ScriptTimelineRow::object, "The layer, group, camera or artboard (a node handle); None for the document.")
                .def_readonly("node", &ScriptTimelineRow::node, "A parameter row's node (a node handle), else None.")
                .def_readonly("param", &ScriptTimelineRow::param)
                .def_readonly("layer", &ScriptTimelineRow::layer, "The animation layer whose keys a parameter row shows (its id; 0 the base).")
                .def_readonly("open", &ScriptTimelineRow::open)
                .def_readonly("layer_colour", &ScriptTimelineRow::layerColour,
                              "The animation layer's colour (0xRRGGBB) its keys and tag are drawn in; 0 on the base.")
                .def_readonly("muted", &ScriptTimelineRow::muted, "The row's animation layer is muted (the row is drawn dimmed).")
                .def_readonly("frames", &ScriptTimelineRow::frames, "The frames that hold a key (summary rows: every key under the row).")
                .def_readonly("expression", &ScriptTimelineRow::expression)
                .def_readonly("stepped", &ScriptTimelineRow::stepped, "Every key holds its value: the row is drawn as exposure cells.")
                .def("__repr__", [](const ScriptTimelineRow& r) { return "Row(" + r.kind + ", '" + r.label + "')"; });

            timeline.def("rows", []() {
                const ScriptTimelineHost& host = requireTimeline();
                std::vector<ScriptTimelineRow> rows;
                for (const TimelineRow& row : host.timeline->rows().rows()) {
                    ScriptTimelineRow out;
                    out.kind = rowKindName(row.kind);
                    out.label = row.label;
                    out.depth = row.depth;
                    out.param = row.param;
                    out.layer = row.layer;
                    out.layerColour = row.layerColour;
                    out.muted = row.muted;
                    out.expression = row.expression;
                    out.open = row.open;
                    out.stepped = row.stepped;
                    out.frames = row.keyFrames;
                    out.object = row.object.valid() ? wrapNode(*host.document, row.object) : py::none();
                    out.node = row.node.valid() ? wrapNode(*host.document, row.node) : py::none();
                    rows.push_back(std::move(out));
                }
                return rows;
            }, "The timeline's rows, top first, as Row objects.");
            timeline.def("scope", []() {
                return requireTimeline().timeline->rows().scope() == TimelineScope::All ? "all" : "selected";
            }, "'selected' (the objects of the selection, every one when nothing is selected) or 'all'.");
            timeline.def("set_scope", [](const std::string& scope) {
                if (scope != "selected" && scope != "all") {
                    throw std::invalid_argument("scope is 'selected' or 'all', not '" + scope + "'");
                }
                requireTimeline().timeline->rows().setScope(scope == "all" ? TimelineScope::All : TimelineScope::Selected);
            }, py::arg("scope"));
            timeline.def("set_open", [](const py::object& object, bool open) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->rows().setOpen(refOf(*host.document, object), open);
            }, py::arg("object"), py::arg("open"), "Opens or closes a layer's or group's rows.");
            timeline.def("selected_keys", []() {
                const ScriptTimelineHost& host = requireTimeline();
                return keyTuples(*host.document, host.timeline->selectedKeys());
            }, "The keys picked in the timeline, each (node, param, frame).");
            timeline.def("select_keys", [](const py::iterable& keys) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->setSelectedKeys(keyRefsOf(*host.document, keys));
            }, py::arg("keys"), "Picks these keys (each (node, param, frame)) in the timeline; keys that do not exist are left out.");
            timeline.def("pinned", []() { return requireTimeline().timeline->rows().isPinned(); },
                         "True while the rows keep the objects that were selected when they were pinned.");
            timeline.def("set_pinned", [](bool pinned) {
                TimelineRowModel& rows = requireTimeline().timeline->rows();
                rows.setPinned(pinned);
            }, py::arg("pinned"), "Pins the rows to the objects selected now, or lets them follow the selection again.");
            timeline.def("copy_keys", []() {
                ScriptTimeline& controller = *requireTimeline().timeline;
                controller.copySelectedKeys();
                return controller.copiedKeys().size();
            }, "Copies the picked keys (as the ring's Copy does); returns how many.");
            timeline.def("paste_keys", [](std::optional<int> frame) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->pasteKeys(frame);
                return keyTuples(*host.document, host.timeline->selectedKeys());
            }, py::arg("frame") = py::none(),
               "Pastes the copied keys on the parameters they came from, the earliest at `frame` (the playhead when None); one undo step. "
               "Returns the pasted keys, each (node, param, frame), which are now the picked ones.");
            timeline.def("mode", []() { return requireTimeline().timeline->isCurves() ? "curves" : "keys"; },
                         "'keys' (rows of keys) or 'curves' (one graph of value against time).");
            timeline.def("set_mode", [](const std::string& mode) {
                if (mode != "keys" && mode != "curves") {
                    throw py::value_error("mode is 'keys' or 'curves', not '" + mode + "'");
                }
                requireTimeline().timeline->setCurves(mode == "curves");
            }, py::arg("mode"));
            timeline.def("normalised", []() { return requireTimeline().timeline->isNormalised(); },
                         "Curves mode: True when each curve spans the height, False for one shared value scale.");
            timeline.def("set_normalised", [](bool on) { requireTimeline().timeline->setNormalised(on); }, py::arg("on"));
            timeline.def("fit_curves", []() { requireTimeline().timeline->fitCurves(); }, "Frames the shown curves again (the Fit button).");
            timeline.def("full_view", []() { return requireTimeline().timeline->isFullView(); },
                         "True while the timeline has the canvas area (the 'Canvas > Dope sheet' crumb).");
            timeline.def("set_full_view", [](bool on) {
                ScriptTimeline& controller = *requireTimeline().timeline;
                controller.setFullView(on);
                if (on && !controller.isFullView()) {
                    throw std::runtime_error("the full view needs an open document");
                }
            }, py::arg("on"));
            timeline.def("curve_shown", [](const py::object& node, const std::string& param) {
                const ScriptTimelineHost& host = requireTimeline();
                return host.timeline->isCurveShown(CurveId(refOf(*host.document, node), param));
            }, py::arg("node"), py::arg("param"), "Whether a parameter's curve shows in Curves mode (its row's chip).");
            timeline.def("set_curve_shown", [](const py::object& node, const std::string& param, bool shown) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->setCurveShown(CurveId(refOf(*host.document, node), param), shown);
            }, py::arg("node"), py::arg("param"), py::arg("shown"));
            timeline.def("edited_curve", []() -> py::object {
                const ScriptTimelineHost& host = requireTimeline();
                const std::optional<CurveId> curve = host.timeline->editedCurve();
                if (!curve || !host.document->hasNode(curve->first)) {
                    return py::none();
                }
                return py::make_tuple(wrapNode(*host.document, curve->first), curve->second);
            }, "The (node, param) only Curves mode edits (the others are thin guides), or None when every shown curve takes edits.");
            timeline.def("set_edited_curve", [](const py::object& node, const std::optional<std::string>& param) {
                const ScriptTimelineHost& host = requireTimeline();
                if (node.is_none()) {
                    host.timeline->setEditedCurve(std::nullopt);
                    return;
                }
                if (!param) {
                    throw py::value_error("set_edited_curve needs the parameter's name with a node");
                }
                host.timeline->setEditedCurve(CurveId(refOf(*host.document, node), *param));
            }, py::arg("node"), py::arg("param") = py::none(), "Edits only this curve; set_edited_curve(None) edits every shown curve again.");
            for (const char* name : {"rows", "scope", "set_scope", "set_open", "selected_keys", "select_keys", "pinned", "set_pinned", "copy_keys",
                                     "paste_keys", "mode", "set_mode", "normalised", "set_normalised", "fit_curves", "full_view", "set_full_view",
                                     "curve_shown", "set_curve_shown", "edited_curve", "set_edited_curve"}) {
                timeline.attr(name) = guarded(timeline.attr(name));
            }
        }

    }

}
