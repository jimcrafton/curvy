#pragma once

#include "curvy/document/gradient.h"

#include <jitnodes/geo/geometry.h>

#include <blend2d/blend2d.h>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace curvy {

    // The gradients a cooked geometry's fills or strokes are painted with (AppearanceNode stamps them), and where each goes: what the painter
    // and the exporters read. The geometry must outlive it.
    // @reflect ignore=true
    class PaintColumns {
    public:
        // @reflect ignore=true
        struct Placed {
            Gradient gradient;
            BLPoint start{0.0, 0.0}, end{0.0, 0.0};   // the axis, in the gradient's space
            BLMatrix2D lean;                 // Gradient::leanOf the axis, in that space
            BLMatrix2D toPage;               // from that space to the geometry's units
            BLBox box{0.0, 0.0, 0.0, 0.0};   // the shape's (a letter's: the whole text's, unless Gradient::perLetter) in that space
            bool ofText = false;
            bool flat = false;               // an axis without a length, or one stop: its last colour everywhere

            BLPoint focus() const { return gradient.focusOver(start, end); }
            BLMatrix2D place() const {
                BLMatrix2D m = lean;
                m.post_transform(toPage);
                return m;
            }
            // How many of the geometry's units one of its space is, on average; 0 when it is squeezed flat.
            double pageScale() const;
            // How far around the box a picture of it reaches, for a stroke of this width in the geometry's units (0 for a fill) and its miters.
            double marginFor(double width) const;
        };

        // `part` is "fill" or "stroke".
        PaintColumns(const jitnodes::Geometry& geometry, const std::string& part);

        bool any() const { return paints_ != nullptr; }
        // Whether a primitive's paint is a gradient.
        bool on(std::uint32_t primitive) const { return id(primitive) != 0; }
        // The paint's number in this geometry, 0 for a solid one.
        std::int32_t id(std::uint32_t primitive) const { return paints_ != nullptr ? paints_->ints()[primitive] : 0; }
        // The paint of a shape with a gradient. The reference holds as long as this does.
        const Placed& at(const jitnodes::ShapeRange& shape);

        // What the key of a letter of a text (GlyphsNode) has before the letter's number; empty for any other shape.
        static std::string_view textOfLetter(std::string_view key);

    private:
        // @reflect ignore=true
        struct Space {
            BLMatrix2D toPage;
            BLBox box{0.0, 0.0, 0.0, 0.0};
        };
        BLMatrix2D fit(const std::vector<jitnodes::ShapeRange>& shapes) const;
        Space spaceOf(const std::vector<jitnodes::ShapeRange>& shapes) const;

        const jitnodes::Geometry& geometry_;
        const jitnodes::AttribArray* paints_ = nullptr;
        const float* u_ = nullptr;
        const float* v_ = nullptr;
        std::map<std::int32_t, Gradient> gradients_;                          // by id
        std::map<std::pair<std::uint32_t, std::int32_t>, Placed> placed_;     // by the first primitive of the shape or text, and id
        std::map<std::string_view, std::vector<jitnodes::ShapeRange>> texts_;
        std::map<std::uint32_t, Space> textSpaces_;                           // by the first primitive: its letters may each have a paint
        bool textsRead_ = false;
    };

}
