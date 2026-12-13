#include "curvy/ui/tools/freehandtool.h"

#include "curvy/document/artworkpainter.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/base/curvefit.h"
#include "curvy/document/userassetlibrary.h"
#include "curvy/document/scattershapes.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/strokeproxy.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    std::string& FreehandTool::savedInputAsset() const {
        Settings& settings = context_.settings;
        return mode_ == Mode::Scatter ? settings.scatterInputAsset : mode_ == Mode::Paintbrush ? settings.paintbrushInputAsset : settings.pencilInputAsset;
    }

    FreehandTool::FreehandTool(ToolContext context, Mode mode) : context_(std::move(context)), mode_(mode) {
        inputAsset_ = savedInputAsset();
        if (!inputAsset_.empty() && !jitnodes::NodeRegistry::instance().has(inputAsset_)) {
            inputAsset_.clear();
        }
    }

    void FreehandTool::setSmoothing(int value) {
        smoothing_ = std::max(0, std::min(100, value));
    }

    void FreehandTool::setStrokeWidth(double value) {
        strokeWidth_ = std::max(0.1, std::min(200.0, value));
    }

    void FreehandTool::setNibWidth(double value) {
        nibWidth_ = std::max(0.5, std::min(200.0, value));
    }

    void FreehandTool::setNibAngle(double degrees) {
        nibAngle_ = std::max(-180.0, std::min(180.0, degrees));
    }

    void FreehandTool::setNibRoundness(double percent) {
        nibRoundness_ = std::max(1.0, std::min(100.0, percent));
    }

    void FreehandTool::setScatterShape(std::size_t index) {
        scatterShape_ = std::min(index, scattershapes::count() - 1);
    }

    void FreehandTool::setScatterSize(double value) {
        scatterSize_ = std::max(0.1, std::min(20.0, value));
    }

    void FreehandTool::setScatterSpacing(double percent) {
        scatterSpacing_ = std::max(10.0, std::min(1000.0, percent));
    }

    void FreehandTool::setScatterStray(double percent) {
        scatterStray_ = std::max(0.0, std::min(500.0, percent));
    }

    void FreehandTool::setScatterSizeVariation(double percent) {
        scatterSizeVariation_ = std::max(0.0, std::min(100.0, percent));
    }

    void FreehandTool::setScatterRotation(double degrees) {
        scatterRotation_ = std::max(0.0, std::min(180.0, degrees));
    }

    void FreehandTool::cancel() {
        if (drawing_ || !samples_.empty()) {
            if (session_) {
                session_->cancel();
                session_.reset();
            }
            drawing_ = false;
            samples_.clear();
            pressures_.clear();
            context_.canvas.style().markDirty();
        }
    }

    bool FreehandTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        samples_.assign(1, event.document);
        pressures_.assign(1, std::max(0.05f, event.pressure));
        if (!inputAsset_.empty() && jitnodes::NodeRegistry::instance().has(inputAsset_)) {
            session_ = std::make_unique<StrokeSession>(context_.document, currentLook(true));
            session_->setMinDistance(1.0 / double(context_.canvas.zoom()));
            session_->setBrushInPreview(mode_ != Mode::Paintbrush);
            session_->begin(event);
        }
        drawing_ = true;
        context_.canvas.style().markDirty();
        return true;
    }

    void FreehandTool::inputMove(const ToolEvent& event) {
        if (!drawing_) {
            return;
        }
        const double gap = 1.5 / double(context_.canvas.zoom());
        const BLPoint& last = samples_.back();
        if (std::hypot(event.document.x - last.x, event.document.y - last.y) >= gap) {
            samples_.push_back(event.document);
            pressures_.push_back(std::max(0.05f, event.pressure));
            context_.canvas.style().markDirty();
        }
        if (session_) {
            session_->update(event, event.time);
            context_.canvas.style().markDirty();
        }
    }

    void FreehandTool::inputUp(const ToolEvent& event) {
        if (!drawing_) {
            return;
        }
        inputMove(event);
        if (session_) {
            finishSession(event);
            return;
        }
        finish();
    }

    bool FreehandTool::keyDown(const ToolKeyEvent& event) {
        if (drawing_ && event.vk == vkEscape) {
            cancel();
            return true;
        }
        return false;
    }

    NodeRef FreehandTool::targetObject() {
        SketchDocument& document = context_.document;
        const NodeRef& isolated = context_.selection.isolation();
        if (isolated.valid()) {
            return isolated;
        }
        const NodeRef& active = context_.selection.activeLayer();
        if (active.valid() && document.hasNode(active)) {
            return active;
        }
        const std::vector<NodeRef> layers = document.childrenOf();
        if (!layers.empty()) {
            return layers.back();
        }
        return document.addLayer();
    }

    // The pressure at each anchor (anchors sit on samples, so the nearest sample gives it, averaged with its neighbours against jitter); empty
    // when the pressure hardly changed.
    std::vector<float> FreehandTool::anchorWidths(const std::vector<BLPoint>& points, const std::vector<float>& pressure, const std::vector<curvefit::Anchor>& anchors) {
        std::vector<float> widths;
        if (pressure.size() != points.size() || pressure.empty()) {
            return widths;
        }
        const auto range = std::minmax_element(pressure.begin(), pressure.end());
        if (*range.second - *range.first < 0.05f) {
            return widths;
        }
        for (const curvefit::Anchor& anchor : anchors) {
            std::size_t nearest = 0;
            double best = 1e300;
            for (std::size_t i = 0; i < points.size(); ++i) {
                const double distance = std::hypot(points[i].x - anchor.point.x, points[i].y - anchor.point.y);
                if (distance < best) {
                    best = distance;
                    nearest = i;
                }
            }
            const std::size_t from = nearest >= 2 ? nearest - 2 : 0;
            const std::size_t to = std::min(points.size() - 1, nearest + 2);
            float sum = 0.0f;
            for (std::size_t i = from; i <= to; ++i) {
                sum += pressure[i];
            }
            widths.push_back(sum / float(to - from + 1));
        }
        return widths;
    }

    SketchDocument::PathLook FreehandTool::currentLook(bool pressureWidths) const {
        const Settings& settings = context_.settings;
        SketchDocument::PathLook look;
        // A brush's outline is the stroke it draws: it takes the stroke colour, the fill colour when the stroke is none, else black.
        const newui::Color brush = settings.nextStroke.value_or(settings.nextFill.value_or(newui::Color(0.0f, 0.0f, 0.0f, 1.0f)));
        if (mode_ == Mode::Scatter) {
            const scattershapes::Entry& shape = scattershapes::entry(scatterShape_);
            look.hasFill = true;
            look.hasStroke = false;
            look.fill = newui::Color(shape.r, shape.g, shape.b, 1.0f);
            look.scatter = true;
            look.scatterShape = scatterShape_;
            look.scatterSize = float(scatterSize_);
            look.scatterSpacing = float(scatterSpacing_);
            look.scatterStray = float(scatterStray_);
            look.scatterSizeVariation = float(scatterSizeVariation_);
            look.scatterRotation = float(scatterRotation_);
            look.scatterFollowPath = scatterFollowPath_;
        } else if (mode_ == Mode::Paintbrush) {
            look.hasFill = true;
            look.hasStroke = false;
            look.fill = brush;
            look.calligraphy = true;
            look.nibWidth = float(nibWidth_);
            look.nibAngle = float(nibAngle_);
            look.nibRoundness = float(nibRoundness_);
        } else if (pressureWidths || !inputAsset_.empty()) {
            // A round nib scaled by `w` along the path, in the graph, rather than a stroke the canvas would have to widen: pen pressure, or an
            // input asset that shapes `w`.
            look.hasFill = true;
            look.hasStroke = false;
            look.fill = brush;
            look.calligraphy = true;
            look.nibWidth = float(strokeWidth_);
            look.nibAngle = 0.0f;
            look.nibRoundness = 100.0f;
        } else {
            look.hasFill = settings.nextFill.has_value();
            look.fill = settings.nextFill.value_or(look.fill);
            look.hasStroke = settings.nextStroke.has_value();
            look.stroke = settings.nextStroke.value_or(look.stroke);
            look.strokeWidth = float(strokeWidth_);
        }
        look.inputAsset = inputAsset_;
        return look;
    }

    bool FreehandTool::finishSession(const ToolEvent& event) {
        std::unique_ptr<StrokeSession> session = std::move(session_);
        samples_.clear();
        pressures_.clear();
        drawing_ = false;
        context_.canvas.style().markDirty();
        try {
            lastPath_ = session->finish(event, targetObject(), "Stroke");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        if (!lastPath_.valid()) {
            return false;
        }
        if (context_.strokeRecorded) {
            context_.strokeRecorded(session->data());
        }
        context_.say("Stroke added with " + inputAsset_);
        return true;
    }

    bool FreehandTool::finish() {
        std::vector<BLPoint> points = std::move(samples_);
        std::vector<float> pressure = std::move(pressures_);
        samples_.clear();
        pressures_.clear();
        drawing_ = false;
        context_.canvas.style().markDirty();
        if (points.size() < 3) {
            return false;
        }
        const double zoom = double(context_.canvas.zoom());
        double length = 0.0;
        for (std::size_t i = 1; i < points.size(); ++i) {
            length += std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
        }
        if (length * zoom < 4.0) {
            return false;   // a click, not a stroke
        }
        // A hand shakes: smooth the samples lightly first (the ends stay put) so the fit follows the stroke rather than the tremor. The option
        // moves the fit tolerance from 0.5 to 5.5 screen pixels.
        points = curvefit::smooth(points, 2);
        const std::vector<curvefit::Anchor> anchors = curvefit::fit(points, (0.5 + 0.05 * double(smoothing_)) / zoom);
        if (anchors.size() < 2) {
            return false;
        }
        const std::vector<float> widths = anchorWidths(points, pressure, anchors);
        std::vector<SketchDocument::PathPoint> controls;
        const std::vector<BLPoint> controlPoints = curvefit::controlPoints(anchors);
        for (std::size_t k = 0; k < controlPoints.size(); ++k) {
            // Control points run anchor, out, in, anchor, ...: a handle takes the width of the anchor it belongs to.
            const std::size_t anchor = (k + 1) / 3;
            controls.push_back({float(controlPoints[k].x), float(controlPoints[k].y), widths.empty() ? 1.0f : widths[std::min(anchor, widths.size() - 1)]});
        }
        SketchDocument::PathLook look = currentLook(!widths.empty());
        look.inputAsset.clear();
        try {
            const bool brushed = mode_ != Mode::Pencil;
            lastPath_ = context_.document.addPath(targetObject(), controls, false, true, look, brushed ? "Brush Path" : "Freehand Path");
            context_.say(brushed ? "Brush stroke added" : "Freehand path added");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        return true;
    }

    std::vector<ToolOption> FreehandTool::modeOptions() {
        ToolOption smoothing;
        smoothing.id = "smoothing";
        smoothing.label = "Smoothing";
        smoothing.kind = ToolOption::Kind::Number;
        smoothing.min = 0.0;
        smoothing.max = 100.0;
        smoothing.reset = 40.0;
        smoothing.get = [this]() { return double(smoothing_); };
        smoothing.set = [this](double value) { setSmoothing(int(std::lround(value))); };
        smoothing.enabled = [this]() { return inputAsset_.empty(); };   // an input asset does its own processing

        const auto number = [](const char* id, const char* label, double low, double high, double reset, std::function<double()> get, std::function<void(double)> set) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Number;
            option.min = low;
            option.max = high;
            option.reset = reset;
            option.get = std::move(get);
            option.set = std::move(set);
            return option;
        };
        if (mode_ == Mode::Scatter) {
            ToolOption shape;
            shape.id = "scatterShape";
            shape.label = "Shape";
            shape.kind = ToolOption::Kind::Choice;
            for (std::size_t i = 0; i < scattershapes::count(); ++i) {
                shape.choices.push_back(scattershapes::entry(i).name);
            }
            shape.reset = 0.0;
            shape.get = [this]() { return double(scatterShape_); };
            shape.set = [this](double value) { setScatterShape(std::size_t(std::max(0.0, value))); };
            ToolOption follow;
            follow.id = "scatterFollowPath";
            follow.label = "Follow path";
            follow.kind = ToolOption::Kind::Toggle;
            follow.reset = 1.0;
            follow.get = [this]() { return scatterFollowPath_ ? 1.0 : 0.0; };
            follow.set = [this](double value) { setScatterFollowPath(value >= 0.5); };
            return {smoothing, shape, number("scatterSize", "Size", 0.1, 20.0, 1.0, [this]() { return scatterSize_; }, [this](double v) { setScatterSize(v); }),
                    number("scatterSpacing", "Spacing", 10.0, 1000.0, 170.0, [this]() { return scatterSpacing_; }, [this](double v) { setScatterSpacing(v); }),
                    number("scatterStray", "Scatter", 0.0, 500.0, 25.0, [this]() { return scatterStray_; }, [this](double v) { setScatterStray(v); }),
                    number("scatterSizeVariation", "Size variation", 0.0, 100.0, 40.0, [this]() { return scatterSizeVariation_; }, [this](double v) { setScatterSizeVariation(v); }),
                    number("scatterRotation", "Rotation", 0.0, 180.0, 0.0, [this]() { return scatterRotation_; }, [this](double v) { setScatterRotation(v); }), follow};
        }
        if (mode_ == Mode::Paintbrush) {
            return {smoothing, number("nibWidth", "Nib size", 0.5, 100.0, 8.0, [this]() { return nibWidth_; }, [this](double v) { setNibWidth(v); }),
                    number("nibAngle", "Nib angle", -180.0, 180.0, 45.0, [this]() { return nibAngle_; }, [this](double v) { setNibAngle(v); }),
                    number("nibRoundness", "Nib roundness", 1.0, 100.0, 25.0, [this]() { return nibRoundness_; }, [this](double v) { setNibRoundness(v); })};
        }
        ToolOption width;
        width.id = "strokeWidth";
        width.label = "Stroke width";
        width.kind = ToolOption::Kind::Number;
        width.min = 0.1;
        width.max = 50.0;
        width.reset = 2.0;
        width.get = [this]() { return strokeWidth_; };
        width.set = [this](double value) { setStrokeWidth(value); };
        return {smoothing, width};
    }

    std::vector<ToolOption> FreehandTool::options() {
        std::vector<ToolOption> list = modeOptions();
        ToolOption asset;
        asset.id = "inputAsset";
        asset.label = "Input asset";
        asset.kind = ToolOption::Kind::Choice;
        asset.choices.push_back("None");
        for (const jitnodes::AssetEntry& entry : userassetlibrary::list()) {
            asset.choices.push_back(entry.label.empty() ? entry.name : entry.label);
        }
        asset.reset = 0.0;
        asset.get = [this]() {
            const std::vector<jitnodes::AssetEntry> entries = userassetlibrary::list();
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].name == inputAsset_) {
                    return double(i + 1);
                }
            }
            return 0.0;
        };
        asset.set = [this](double value) {
            const std::vector<jitnodes::AssetEntry> entries = userassetlibrary::list();
            const std::size_t index = std::size_t(std::max(0.0, value));
            inputAsset_ = index >= 1 && index <= entries.size() ? entries[index - 1].name : std::string();
            savedInputAsset() = inputAsset_;
            if (context_.saveSettings) {
                context_.saveSettings();
            }
        };
        list.push_back(std::move(asset));

        ToolOption edit;
        edit.id = "editInputAsset";
        edit.label = "Asset";
        edit.kind = ToolOption::Kind::Action;
        edit.choices = {"Edit in library..."};
        edit.enabled = [this]() { return !inputAsset_.empty(); };
        edit.set = [this](double) {
            if (!inputAsset_.empty() && context_.editInputAsset) {
                context_.editInputAsset(inputAsset_);
            }
        };
        list.push_back(std::move(edit));
        return list;
    }

    void FreehandTool::paintOverlay(BLContext& ctx) const {
        if (mode_ == Mode::Paintbrush && drawing_) {
            // The proxy of the brush stroke: the path as the input asset left it (its pressure as the nib scale), else the raw samples with the
            // pen's pressure. The real stroke is added on release.
            std::vector<BLPoint> view;
            std::vector<float> scales;
            const jitnodes::GeometryHandle processed = session_ ? session_->preview() : jitnodes::GeometryHandle();
            if (processed && processed->primitiveCount() > 0) {
                const jitnodes::Primitive& path = processed->primitives()[0];
                const jitnodes::AlignedArray<float>* w = processed->findPointAttrib("w");
                for (std::uint32_t i = path.start; i < path.start + path.count; ++i) {
                    view.push_back(context_.canvas.toView(BLPoint(processed->x()[i], processed->y()[i])));
                    scales.push_back(w != nullptr && (*w)[i] > 0.0f ? (*w)[i] : 1.0f);
                }
            } else {
                for (std::size_t i = 0; i < samples_.size(); ++i) {
                    view.push_back(context_.canvas.toView(samples_[i]));
                }
                scales = pressures_;
            }
            strokeproxy::paint(ctx, view, scales, strokeproxy::nibBandWidth(nibWidth_, nibRoundness_) * double(context_.canvas.zoom()));
            return;
        }
        if (session_ && session_->preview() && session_->preview()->primitiveCount() > 0) {
            const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
            ArtworkPainter::paint(ctx, *session_->preview(), double(context_.document.pageWidth()), double(context_.document.pageHeight()), origin.x, origin.y,
                                  double(context_.canvas.zoom()), {});
            return;
        }
        if (samples_.size() < 2) {
            return;
        }
        BLPath path;
        const BLPoint first = context_.canvas.toView(samples_[0]);
        path.move_to(first.x, first.y);
        for (std::size_t i = 1; i < samples_.size(); ++i) {
            const BLPoint p = context_.canvas.toView(samples_[i]);
            path.line_to(p.x, p.y);
        }
        ctx.set_stroke_style(BLRgba32(0xFF202020u));
        ctx.set_stroke_join(BL_STROKE_JOIN_ROUND);
        ctx.set_stroke_caps(BL_STROKE_CAP_ROUND);
        const double full = std::max(1.0, (mode_ == Mode::Paintbrush ? nibWidth_ * 0.5 : (mode_ == Mode::Scatter ? 1.5 : strokeWidth_)) * double(context_.canvas.zoom()));
        const auto range = std::minmax_element(pressures_.begin(), pressures_.end());
        if (pressures_.size() == samples_.size() && *range.second - *range.first >= 0.05f) {
            // The line swells with the pen as it will once drawn: each piece as wide as the mean pressure at its two ends says.
            for (std::size_t i = 1; i < samples_.size(); ++i) {
                const BLPoint a = context_.canvas.toView(samples_[i - 1]);
                const BLPoint b = context_.canvas.toView(samples_[i]);
                ctx.set_stroke_width(std::max(1.0, full * 0.5 * double(pressures_[i - 1] + pressures_[i])));
                ctx.stroke_line(a.x, a.y, b.x, b.y);
            }
            return;
        }
        ctx.set_stroke_width(full);
        ctx.stroke_path(path);
    }

}
