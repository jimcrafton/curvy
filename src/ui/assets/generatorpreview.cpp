#include "curvy/ui/assets/generatorpreview.h"

#include "curvy/document/teststrokes.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/models.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr std::uint32_t kPressureColor = 0xFF5BA8FFu;
        constexpr std::uint32_t kSpeedColor = 0xFF7BD88Fu;
        constexpr std::uint32_t kWidthColor = 0xFFFFB454u;
        constexpr std::uint32_t kBeforeColor = 0xFF8A8A8Au;

        template <typename T>
        T* find(View& root, const std::string& name) {
            return dynamic_cast<T*>(root.findView(name));
        }

        void drawText(BLContext& ctx, const std::string& text, double x, double baseline, std::uint32_t color) {
            const Font font = uiFont(12.0f, ControlSize::Mini);   // the chart captions, like the preview's Mini side bar
            const BLFont* blFont = font.blFont();
            if (blFont != nullptr && blFont->is_valid()) {
                ctx.set_fill_style(BLRgba32(color));
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baseline)), *blFont, text.c_str(), text.size());
            }
        }

    }

    StrokePlotView::StrokePlotView() {
        setVisible(true);
    }

    void StrokePlotView::setSeries(std::vector<Series> series, double seconds) {
        series_ = std::move(series);
        seconds_ = seconds;
        style().markDirty();
    }

    void StrokePlotView::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const double left = double(client.left()) + 8.0, top = double(client.top()) + 8.0;
        const double width = std::max(1.0, double(client.width()) - 16.0), height = std::max(1.0, double(client.height()) - 28.0);

        std::map<std::string, std::pair<float, float>> ranges;
        for (const Series& line : series_) {
            for (const float v : line.values) {
                auto [at, fresh] = ranges.emplace(line.name, std::make_pair(v, v));
                if (!fresh) {
                    at->second.first = std::min(at->second.first, v);
                    at->second.second = std::max(at->second.second, v);
                }
            }
        }
        ctx.save();
        ctx.set_stroke_width(1.5);
        double legendX = left;
        std::map<std::string, bool> listed;
        for (const Series& line : series_) {
            if (line.values.size() < 2) {
                continue;
            }
            const auto [low, high] = ranges[line.name];
            const double span = std::max(1e-6, double(high - low));
            BLPath path;
            for (std::size_t i = 0; i < line.values.size(); ++i) {
                const double px = left + width * double(i) / double(line.values.size() - 1);
                const double py = top + height - (double(line.values[i] - low) / span) * height;
                if (i == 0) {
                    path.move_to(px, py);
                } else {
                    path.line_to(px, py);
                }
            }
            ctx.set_stroke_style(BLRgba32(line.dashed ? kBeforeColor : line.color));
            if (line.dashed) {
                BLStrokeOptions options;
                options.dash_array.append(4.0);
                options.dash_array.append(3.0);
                ctx.set_stroke_options(options);
            }
            ctx.stroke_path(path);
            if (line.dashed) {
                ctx.set_stroke_options(BLStrokeOptions());
                ctx.set_stroke_width(1.5);
            }
            if (!line.dashed && !listed[line.name]) {
                listed[line.name] = true;
                drawText(ctx, line.name, legendX, top + height + 18.0, line.color);
                legendX += 8.0 + 6.0 * double(line.name.size());
            }
        }
        char end[32];
        std::snprintf(end, sizeof(end), "%.2f s", seconds_);
        const std::uint32_t muted = UIColorManager::colorFor(UIColorRole::MutedText).toBLRgba32().value;
        drawText(ctx, "0 s", left, top + height + 8.0, muted);
        drawText(ctx, end, left + width - 40.0, top + height + 8.0, muted);
        ctx.restore();
    }

    StrokeSampleView::StrokeSampleView() {
        setVisible(true);
    }

    void StrokeSampleView::setGeometry(jitnodes::GeometryHandle geometry) {
        geometry_ = std::move(geometry);
        style().markDirty();
    }

    void StrokeSampleView::setWidthScale(double scale) {
        widthScale_ = std::max(0.1, scale);
        style().markDirty();
    }

    void StrokeSampleView::paint(BLContext& ctx) {
        if (!geometry_ || geometry_->pointCount() < 2) {
            return;
        }
        const jitnodes::Geometry& g = *geometry_;
        const std::vector<float> xs = StrokePreview::column(geometry_, "x");
        const std::vector<float> ys = StrokePreview::column(geometry_, "y");
        if (xs.size() != g.pointCount() || ys.size() != g.pointCount()) {
            return;
        }
        double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
        for (std::size_t i = 0; i < g.pointCount(); ++i) {
            minX = std::min(minX, double(xs[i]));
            maxX = std::max(maxX, double(xs[i]));
            minY = std::min(minY, double(ys[i]));
            maxY = std::max(maxY, double(ys[i]));
        }
        const Rect client = getClientBounds();
        const double pad = 14.0;
        const double scale = std::min((double(client.width()) - 2.0 * pad) / std::max(1.0, maxX - minX), (double(client.height()) - 2.0 * pad) / std::max(1.0, maxY - minY));
        const double offsetX = double(client.left()) + (double(client.width()) - (maxX - minX) * scale) * 0.5 - minX * scale;
        const double offsetY = double(client.top()) + (double(client.height()) - (maxY - minY) * scale) * 0.5 - minY * scale;
        std::vector<float> widths = StrokePreview::column(geometry_, "w");
        if (widths.size() != g.pointCount()) {
            widths = StrokePreview::column(geometry_, "pressure");
        }
        ctx.save();
        ctx.set_stroke_caps(BL_STROKE_CAP_ROUND);
        ctx.set_stroke_style(UIColorManager::colorFor(UIColorRole::ControlText).toBLRgba32());
        for (std::size_t i = 0; i + 1 < g.pointCount(); ++i) {
            const double w = widths.size() == g.pointCount() ? 0.5 * double(widths[i] + widths[i + 1]) : 1.0;
            ctx.set_stroke_width(std::max(0.6, w * widthScale_ * scale));
            ctx.stroke_line(BLPoint(offsetX + double(xs[i]) * scale, offsetY + double(ys[i]) * scale),
                            BLPoint(offsetX + double(xs[i + 1]) * scale, offsetY + double(ys[i + 1]) * scale));
        }
        ctx.restore();
    }

    GeneratorPreviewStrip::GeneratorPreviewStrip() {
        setName("generatorPreview");
        setVisible(false);   // shown by setShown()
        View* loaded = Bundle::instance().loadView("generatorPreview");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            return;
        }
        content_->setName("generatorPreviewContent");   // the strip itself is generatorPreview, which automation finds by name
        content_->setVisible(true);
        addChild(content_);
        const Size size = content_->bounds().size();
        content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setBounds(Rect(0.0f, 0.0f, size.width, size.height));

        if (auto* holder = find<SubView>(*content_, "strokePlots")) {
            plots_ = new StrokePlotView();
            plots_->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
            holder->addChild(plots_);
        }
        if (auto* holder = find<SubView>(*content_, "strokeSample")) {
            sample_ = new StrokeSampleView();
            sample_->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
            holder->addChild(sample_);
        }
        connect(onSizeChanged, [this](View&, const Size&) {
            fit();
            return SyncReturn::Handled;
        });
        pressure_ = find<Toggle>(*content_, "previewShowPressure");
        speed_ = find<Toggle>(*content_, "previewShowSpeed");
        width_ = find<Toggle>(*content_, "previewShowW");
        before_ = find<Toggle>(*content_, "previewBefore");
        for (Toggle* toggle : {pressure_, speed_, width_, before_}) {
            if (toggle != nullptr) {
                connect(toggle->onCheckedChanged, [this](Toggle&) {
                    if (!updating_) {
                        refresh();
                    }
                    return SyncReturn::Handled;
                });
            }
        }
        choice_ = find<DropDownList>(*content_, "previewStrokeChoice");
        if (choice_ != nullptr) {
            auto* model = new StringListModel();
            for (const std::string& name : strokeChoices()) {
                model->addItem(name);
            }
            choice_->setModel(model);
            choice_->setSelectedIndex(1);
            connect(choice_->onSelectionChanged, [this](DropDownList& list) {
                if (!updating_ && list.selectedIndex().has_value()) {
                    chooseStroke(strokeChoices().at(*list.selectedIndex()));
                }
                return SyncReturn::Handled;
            });
        }
    }

    void GeneratorPreviewStrip::setShown(bool shown) {
        auto* host = dynamic_cast<SubView*>(parent());
        if (host != nullptr && host != watchedParent_) {
            watchedParent_ = host;
            connect(host->onSizeChanged, [this](View&, const Size&) {
                fit();
                return SyncReturn::Handled;
            });
        }
        if (isVisible() != shown) {
            setVisible(shown);
            if (host != nullptr) {
                host->updateLayout();
                host->style().markDirty();
            }
        }
        if (shown) {
            refresh();
        }
    }

    void GeneratorPreviewStrip::fit() {
        auto* host = dynamic_cast<SubView*>(parent());
        if (content_ == nullptr || host == nullptr || fitting_ || !isVisible() || host->getClientBounds().width() <= 0.0f) {
            return;
        }
        // The strip is as wide as the graph area; the plots take what the side column and the stroke sample leave.
        float width = host->getClientBounds().width();
        if (View* nodes = host->findView("graphNodes")) {
            if (nodes->bounds().width() > 300.0f) {
                width = std::min(width, nodes->bounds().width());   // the graph area's own width: the parent may not have been laid out to the window yet
            }
        }
        if (width < 300.0f) {
            return;
        }
        fitting_ = true;
        const float height = bounds().height();
        setBounds(Rect(bounds().left(), bounds().top(), width, height));
        content_->setBounds(Rect(0.0f, 0.0f, width, height));
        if (View* inner = content_->findView("previewStrip")) {
            inner->setBounds(Rect(0.0f, 0.0f, width, height));
        }
        content_->updateLayout();
        for (View* child : {static_cast<View*>(plots_), static_cast<View*>(sample_)}) {
            if (child != nullptr && child->parent() != nullptr) {
                const Rect holder = child->parent()->bounds();
                child->setBounds(Rect(0.0f, 0.0f, holder.width(), holder.height()));
            }
        }
        fitting_ = false;
    }

    void GeneratorPreviewStrip::setSubject(const jitnodes::Network* network, jitnodes::NodeId subnet) {
        network_ = network;
        subnet_ = subnet;
        if (isVisible()) {
            refresh();
        }
    }

    void GeneratorPreviewStrip::setLastStroke(const StrokeData& stroke) {
        last_ = stroke;
        if (isVisible() && chosen_ == "Last stroke") {
            refresh();
        }
    }

    std::vector<std::string> GeneratorPreviewStrip::strokeChoices() const {
        std::vector<std::string> names = {"Last stroke"};
        for (const std::string& name : TestStrokes::names()) {
            names.push_back(name);
        }
        return names;
    }

    bool GeneratorPreviewStrip::chooseStroke(const std::string& name) {
        const std::vector<std::string> names = strokeChoices();
        const auto at = std::find(names.begin(), names.end(), name);
        if (at == names.end()) {
            return false;
        }
        chosen_ = name;
        if (choice_ != nullptr) {
            updating_ = true;
            choice_->setSelectedIndex(std::size_t(at - names.begin()));
            updating_ = false;
        }
        refresh();
        return true;
    }

    void GeneratorPreviewStrip::showAttribute(const std::string& name, bool shown) {
        Toggle* toggle = name == "pressure" ? pressure_ : name == "speed" ? speed_ : name == "w" ? width_ : nullptr;
        if (toggle != nullptr) {
            toggle->setChecked(shown);
        }
    }

    void GeneratorPreviewStrip::showBefore(bool shown) {
        if (before_ != nullptr) {
            before_->setChecked(shown);
        }
    }

    bool GeneratorPreviewStrip::attributeShown(const std::string& name) const {
        const Toggle* toggle = name == "pressure" ? pressure_ : name == "speed" ? speed_ : width_;
        return toggle == nullptr || toggle->isChecked();
    }

    StrokeData GeneratorPreviewStrip::strokeFor(const std::string& name) const {
        if (name == "Last stroke") {
            return last_.size() >= 2 ? last_ : TestStrokes::make("Slow curve");
        }
        return TestStrokes::make(name);
    }

    void GeneratorPreviewStrip::refresh() {
        if (content_ == nullptr || !isVisible()) {
            return;
        }
        fit();
        preview_.setStroke(strokeFor(chosen_));
        if (network_ != nullptr && subnet_ != jitnodes::invalidNodeId) {
            preview_.compute(*network_, subnet_);
        }
        message_ = preview_.error();

        const bool withBefore = before_ == nullptr || before_->isChecked();
        std::vector<StrokePlotView::Series> series;
        const std::pair<const char*, std::uint32_t> attributes[] = {{"pressure", kPressureColor}, {"speed", kSpeedColor}, {"w", kWidthColor}};
        for (const auto& [name, color] : attributes) {
            if (!attributeShown(name)) {
                continue;
            }
            if (withBefore && preview_.before() != preview_.after()) {
                StrokePlotView::Series before;
                before.name = name;
                before.values = StrokePreview::column(preview_.before(), name);
                before.dashed = true;
                series.push_back(std::move(before));
            }
            StrokePlotView::Series after;
            after.name = name;
            after.values = StrokePreview::column(preview_.after() ? preview_.after() : preview_.before(), name);
            after.color = color;
            series.push_back(std::move(after));
        }
        if (plots_ != nullptr) {
            plots_->setSeries(std::move(series), preview_.stroke().duration());
        }
        if (sample_ != nullptr) {
            sample_->setGeometry(preview_.after());
        }
    }

}
