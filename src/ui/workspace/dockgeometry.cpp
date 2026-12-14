#include "curvy/ui/workspace/dockgeometry.h"

#include <algorithm>
#include <cmath>

namespace curvy {

    using newui::Rect;

    float dockMagnification(float distance, const DockMetrics& metrics) {
        if (distance >= metrics.radius) {
            return 1.0f;
        }
        constexpr float kQuarterTurn = 1.5707963f;
        return 1.0f + (metrics.maxScale - 1.0f) * std::cos(std::fabs(distance) / metrics.radius * kQuarterTurn);
    }

    float dockRestWidth(std::size_t count, const DockMetrics& metrics) {
        if (count == 0) {
            return 0.0f;
        }
        return float(count) * metrics.tileWidth + float(count - 1) * metrics.gap;
    }

    std::vector<Rect> dockTileRects(std::size_t count, float left, float pointerX, float amount, const DockMetrics& metrics) {
        std::vector<Rect> tiles;
        if (count == 0) {
            return tiles;
        }
        std::vector<float> widths;
        float total = float(count - 1) * metrics.gap;
        for (std::size_t i = 0; i < count; ++i) {
            const float restCenter = left + float(i) * (metrics.tileWidth + metrics.gap) + metrics.tileWidth / 2.0f;
            const float scale = 1.0f + amount * (dockMagnification(std::fabs(pointerX - restCenter), metrics) - 1.0f);
            widths.push_back(metrics.tileWidth * scale);
            total += metrics.tileWidth * scale;
        }
        const float rest = dockRestWidth(count, metrics);
        const float along = std::clamp((pointerX - left) / rest, 0.0f, 1.0f);
        float x = left - (total - rest) * along;
        const float aspect = metrics.tileHeight / metrics.tileWidth;
        for (float width : widths) {
            tiles.emplace_back(x, metrics.top, width, width * aspect);
            x += width + metrics.gap;
        }
        return tiles;
    }

    int dockIndexAt(const std::vector<Rect>& tiles, float x, const DockMetrics& metrics) {
        for (std::size_t i = 0; i < tiles.size(); ++i) {
            if (x >= tiles[i].left() - metrics.gap / 2.0f && x < tiles[i].right() + metrics.gap / 2.0f) {
                return int(i);
            }
        }
        return -1;
    }

    Rect fitAspect(const Rect& box, float aspect) {
        if (aspect <= 0.0f || box.height() <= 0.0f) {
            return box;
        }
        if (box.width() / box.height() > aspect) {
            const float width = box.height() * aspect;
            return Rect(box.left() + (box.width() - width) / 2.0f, box.top(), width, box.height());
        }
        const float height = box.width() / aspect;
        return Rect(box.left(), box.top() + (box.height() - height) / 2.0f, box.width(), height);
    }

    Rect coverAspect(const Rect& box, float aspect) {
        if (aspect <= 0.0f || box.height() <= 0.0f) {
            return box;
        }
        if (box.width() / box.height() > aspect) {
            const float height = box.width() / aspect;
            return Rect(box.left(), box.top() + (box.height() - height) / 2.0f, box.width(), height);
        }
        const float width = box.height() * aspect;
        return Rect(box.left() + (box.width() - width) / 2.0f, box.top(), width, box.height());
    }

    bool DockSpring::step() {
        velocity += (target - value) * 0.22f;
        velocity *= 0.62f;
        value += velocity;
        if (std::fabs(target - value) < 0.002f && std::fabs(velocity) < 0.002f) {
            jumpTo(target);
            return false;
        }
        return true;
    }

}
