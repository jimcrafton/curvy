#include "curvy/ui/tools/traceimagetool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kHandlePixels = 6.0;   // how near a corner the press must be to take its handle
        constexpr double kHandleSize = 8.0;
        constexpr double kDragPixels = 3.0;     // a press that moves less than this is a click

        const TraceImage::Corner kCorners[] = {TraceImage::Corner::TopLeft, TraceImage::Corner::TopRight, TraceImage::Corner::BottomRight,
                                               TraceImage::Corner::BottomLeft};
    }

    void TraceImageTool::activate() {
        chosen_.reset();
        mode_ = Mode::Idle;
        context_.canvas.style().markDirty();
    }

    void TraceImageTool::cancel() {
        if (mode_ != Mode::Idle) {
            mode_ = Mode::Idle;
            context_.canvas.style().markDirty();
        }
    }

    std::optional<std::size_t> TraceImageTool::chosen() const {
        if (chosen_.has_value() && *chosen_ < context_.document.trace().images().size()) {
            return chosen_;
        }
        return std::nullopt;
    }

    void TraceImageTool::choose(std::optional<std::size_t> index) {
        chosen_ = index;
        mode_ = Mode::Idle;
        context_.canvas.style().markDirty();
    }

    std::optional<TraceImage::Corner> TraceImageTool::cornerAt(const Point& view) const {
        const std::optional<std::size_t> index = chosen();
        if (!index.has_value()) {
            return std::nullopt;
        }
        const TraceImage& image = context_.document.trace().images()[*index];
        for (const TraceImage::Corner which : kCorners) {
            const BLPoint at = context_.canvas.toView(image.corner(which));
            if (std::abs(at.x - double(view.x)) <= kHandlePixels && std::abs(at.y - double(view.y)) <= kHandlePixels) {
                return which;
            }
        }
        return std::nullopt;
    }

    std::optional<TraceImage> TraceImageTool::shown() const {
        const std::optional<std::size_t> index = chosen();
        if (!index.has_value()) {
            return std::nullopt;
        }
        const TraceImage& image = context_.document.trace().images()[*index];
        if (mode_ == Mode::Moving) {
            return image.translated(pointer_.x - pressed_.x, pointer_.y - pressed_.y);
        }
        if (mode_ == Mode::Resizing) {
            return image.withCornerAt(corner_, pointer_);
        }
        return image;
    }

    bool TraceImageTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        const TraceLayer& trace = context_.document.trace();
        pressed_ = event.document;
        pointer_ = event.document;
        if (const std::optional<TraceImage::Corner> handle = cornerAt(event.view)) {
            corner_ = *handle;
            mode_ = Mode::Resizing;
        } else {
            const std::size_t hit = trace.imageAt(event.document);
            if (hit < trace.images().size()) {
                chosen_ = hit;
                mode_ = Mode::Moving;
            } else {
                chosen_.reset();
                mode_ = Mode::Idle;
            }
        }
        context_.canvas.style().markDirty();
        return true;
    }

    void TraceImageTool::inputMove(const ToolEvent& event) {
        if (mode_ == Mode::Idle) {
            return;
        }
        pointer_ = event.document;
        context_.canvas.style().markDirty();
    }

    void TraceImageTool::inputUp(const ToolEvent& event) {
        if (mode_ == Mode::Idle) {
            return;
        }
        pointer_ = event.document;
        const double zoom = double(context_.canvas.zoom());
        const bool dragged = std::hypot(pointer_.x - pressed_.x, pointer_.y - pressed_.y) * zoom >= kDragPixels;
        const std::optional<std::size_t> index = chosen();
        const std::optional<TraceImage> result = dragged ? shown() : std::nullopt;
        mode_ = Mode::Idle;
        if (index.has_value() && result.has_value()) {
            try {
                context_.document.setTraceImage(*index, *result);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
        }
        context_.canvas.style().markDirty();
    }

    bool TraceImageTool::keyDown(const ToolKeyEvent& event) {
        if (event.vk == vkEscape) {
            if (mode_ != Mode::Idle) {
                cancel();
                return true;
            }
            if (chosen().has_value()) {
                choose(std::nullopt);
                return true;
            }
            return false;
        }
        if ((event.vk == vkDelete || event.vk == vkBackSpace) && mode_ == Mode::Idle && chosen().has_value()) {
            const std::size_t index = *chosen();
            chosen_.reset();
            try {
                context_.document.removeTraceImage(index);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
            context_.canvas.style().markDirty();
            return true;
        }
        return false;
    }

    void TraceImageTool::paintOverlay(BLContext& ctx) const {
        const std::optional<TraceImage> image = shown();
        if (!image.has_value()) {
            return;
        }
        const BLRgba32 accent(Theme::argb(Theme::current().accent));
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        ctx.set_stroke_width(2.0);
        ctx.set_stroke_style(accent);
        ctx.stroke_rect(BLRect(origin.x + image->x * zoom, origin.y + image->y * zoom, image->width * zoom, image->height * zoom));
        ctx.set_fill_style(accent);
        for (const TraceImage::Corner which : kCorners) {
            const BLPoint at(origin.x + image->corner(which).x * zoom, origin.y + image->corner(which).y * zoom);
            ctx.fill_rect(BLRect(at.x - kHandleSize * 0.5, at.y - kHandleSize * 0.5, kHandleSize, kHandleSize));
        }
    }

    std::vector<ToolOption> TraceImageTool::options() {
        const auto side = [this](const std::string& id, const std::string& label, bool isWidth) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Text;
            option.enabled = [this] { return chosen().has_value(); };
            option.text = [this, isWidth] {
                const std::optional<std::size_t> index = chosen();
                if (!index.has_value()) {
                    return std::string();
                }
                const TraceImage& image = context_.document.trace().images()[*index];
                return sizetext::format(context_.document, isWidth ? image.width : image.height);
            };
            option.setText = [this, isWidth](const std::string& typed) {
                const std::optional<std::size_t> index = chosen();
                double value = 0.0;
                if (!index.has_value() || !sizetext::parse(context_.document, typed, value)) {
                    context_.say("'" + typed + "' is not a length");
                    return false;
                }
                const TraceImage image = context_.document.trace().images()[*index];
                const double ratio = image.height / image.width;
                const double width = isWidth ? value : (lockProportions_ ? value / ratio : image.width);
                const double height = isWidth ? (lockProportions_ ? value * ratio : image.height) : value;
                try {
                    context_.document.setTraceImage(*index, image.withSize(width, height));
                } catch (const std::runtime_error& problem) {
                    context_.say(problem.what());
                    return false;
                }
                return true;
            };
            return option;
        };
        ToolOption lock;
        lock.id = "traceImageLock";
        lock.label = "Keep proportions";
        lock.kind = ToolOption::Kind::Toggle;
        lock.reset = 1.0;
        lock.get = [this] { return lockProportions_ ? 1.0 : 0.0; };
        lock.set = [this](double value) { lockProportions_ = value >= 0.5; };

        ToolOption opacity;
        opacity.id = "traceImageOpacity";
        opacity.label = "Opacity %";
        opacity.kind = ToolOption::Kind::Number;
        opacity.min = 0.0;
        opacity.max = 100.0;
        opacity.reset = TraceImage::kDefaultOpacity * 100.0;
        opacity.get = [this] {
            const std::optional<std::size_t> index = chosen();
            return index.has_value() ? context_.document.trace().images()[*index].opacity * 100.0 : TraceImage::kDefaultOpacity * 100.0;
        };
        opacity.set = [this](double value) {
            const std::optional<std::size_t> index = chosen();
            if (!index.has_value()) {
                return;
            }
            TraceImage image = context_.document.trace().images()[*index];
            image.opacity = std::clamp(value / 100.0, 0.0, 1.0);
            try {
                context_.document.setTraceImage(*index, image);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
        };
        opacity.enabled = [this] { return chosen().has_value(); };
        return {side("traceImageWidth", "Width", true), side("traceImageHeight", "Height", false), lock, opacity};
    }

}
