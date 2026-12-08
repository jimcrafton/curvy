#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace curvy {

    // How the trace layer's overlays are drawn: the outline colour and opacity, the perspective guides' colour and opacity (a scale on every
    // alpha the rig paints) and the snap marker's colour and size. A plain value held by Settings (Settings > Drawing); the app hands the
    // chosen one to the painters with setCurrent, which are static and have no settings of their own. Colours are 0xRRGGBB.
    // @reflect ignore=true
    struct TraceLook {
        std::uint32_t lineColor = 0xE040FB;
        double lineOpacity = 0.8;
        std::uint32_t guideColor = 0x00BCD4;
        double guideOpacity = 1.0;
        std::uint32_t snapColor = 0x00C853;
        double snapSize = 5.0;   // the marker's radius in screen pixels

        static constexpr double kMinSnapSize = 2.0;
        static constexpr double kMaxSnapSize = 20.0;

        // The look the painters use.
        static const TraceLook& current() { return currentRef(); }
        static void setCurrent(const TraceLook& look) { currentRef() = look; }

        // 0xAARRGGBB for `rgb` with `alpha` (0..1) scaled by `opacity` (0..1).
        static std::uint32_t argb(std::uint32_t rgb, double alpha, double opacity = 1.0) {
            const double a = std::clamp(alpha * opacity, 0.0, 1.0);
            return (rgb & 0x00FFFFFFu) | (std::uint32_t(std::lround(a * 255.0)) << 24);
        }

        std::uint32_t lineArgb(double alpha = 1.0) const { return argb(lineColor, alpha); }
        std::uint32_t lineOutlineArgb() const { return argb(lineColor, lineOpacity); }
        std::uint32_t guideArgb(double alpha = 1.0) const { return argb(guideColor, alpha, guideOpacity); }
        std::uint32_t snapArgb() const { return argb(snapColor, 1.0); }

    private:
        static TraceLook& currentRef() {
            static TraceLook look;
            return look;
        }
    };

}
