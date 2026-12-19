#include "curvy/ui/graph/nodeicons.h"
#include "curvy/ui/workspace/theme.h"

#include <jitnodes/graph/network.h>

#include <newui/bundle.h>
#include <newui/svgimage.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <tuple>

namespace curvy {

    namespace {

        bool resourceExists(const std::string& relative) {
            static std::map<std::string, bool> known;
            const auto it = known.find(relative);
            if (it != known.end()) {
                return it->second;
            }
            std::error_code error;
            const bool exists = std::filesystem::exists(std::filesystem::u8path(newui::Bundle::instance().resourcePath(relative)), error);
            known[relative] = exists;
            return exists;
        }

        std::string nodeIconPath(const std::string& name) {
            return "icons/nodes/" + name + ".svg";
        }

    }

    NodeIconSource nodeIconSource(const std::string& type, const std::string& categoryIcon) {
        const std::string icon = jitnodes::NodeRegistry::instance().info(type).icon;
        if (icon.rfind("<svg", 0) == 0) {
            return {icon, true};
        }
        for (const std::string& name : {icon, type, categoryIcon, std::string("node")}) {
            if (!name.empty() && resourceExists(nodeIconPath(name))) {
                return {nodeIconPath(name), false};
            }
        }
        return {};
    }

    const BLImage* nodeIconImage(const NodeIconSource& source, int size, std::uint32_t rgb) {
        if (source.source.empty() || size <= 0) {
            return nullptr;
        }
        static std::map<std::tuple<std::string, int, std::uint32_t>, BLImage> made;
        const auto key = std::make_tuple(source.source, size, rgb);
        const auto it = made.find(key);
        if (it != made.end()) {
            return it->second.is_empty() ? nullptr : &it->second;
        }
        BLImage image;
        const bool drawn = source.svgText ? newui::renderSvgText(source.source, size, size, image)
                                          : newui::renderSvgFile(newui::Bundle::instance().resourcePath(source.source), size, size, image);
        if (drawn) {
            BLContext tint(image);
            tint.set_comp_op(BL_COMP_OP_SRC_IN);
            tint.fill_all(BLRgba32(Theme::argb(rgb)));
            tint.end();
        } else {
            image.reset();
        }
        BLImage& kept = made[key];
        kept = image;
        return kept.is_empty() ? nullptr : &kept;
    }

    void paintNodeIcon(BLContext& ctx, const BLRect& box, const NodeIconSource& source, std::uint32_t rgb, bool asset) {
        const double radius = std::max(3.0, box.w * 0.18);
        ctx.set_fill_style(BLRgba32(Theme::argb(rgb, 0x2E)));
        ctx.fill_round_rect(BLRoundRect(box.x, box.y, box.w, box.h, radius));
        const double side = std::floor(box.w * 0.7);
        const int pixels = int(std::lround(side * 2.0));   // drawn at twice the size, so it stays sharp on a scaled display
        if (const BLImage* image = nodeIconImage(source, pixels, rgb)) {
            ctx.blit_image(BLRect(box.x + (box.w - side) * 0.5, box.y + (box.h - side) * 0.5, side, side), *image);
        }
        if (asset) {
            const double dot = std::max(3.0, box.w * 0.17);
            ctx.set_fill_style(BLRgba32(Theme::argb(Theme::current().bgSurface)));
            ctx.fill_circle(BLCircle(box.x + box.w - dot * 0.6, box.y + box.h - dot * 0.6, dot + 1.5));
            ctx.set_fill_style(BLRgba32(Theme::argb(Theme::current().accent)));
            ctx.fill_circle(BLCircle(box.x + box.w - dot * 0.6, box.y + box.h - dot * 0.6, dot));
        }
    }

}
