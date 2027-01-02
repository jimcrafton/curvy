#pragma once

// PDF shadings (docs/gradients-plan.md, PN-13): axial and radial ones as gradients; those by a function of the place (type 1) as
// function paints (PN-15); the meshes (types 4 to 7) drawn into a picture, until curvy has paints for them (PN-16).

#include "curvy/document/gradient.h"
#include "curvy/io/pdf/pdfcolor.h"
#include "curvy/io/pdf/pdfobjects.h"

#include <blend2d/blend2d.h>

#include <optional>
#include <string>
#include <vector>

namespace curvy::pdf {

    // A shading as a file refers to it, with the resources its names are looked up in and the way from its space to the page.
    // @reflect ignore=true
    struct Shading {
        const Object* reference = nullptr;
        const Object* resources = nullptr;
        BLMatrix2D toPage = BLMatrix2D::make_identity();
        bool pattern = false;   // of a shading pattern, which shows its Background, not of the sh operator

        explicit operator bool() const { return reference != nullptr; }
    };

    // @reflect ignore=true
    class ShadingReader {
    public:
        ShadingReader(const File& file, ColorReader& colors) : file_(file), colors_(colors) {}

        int typeOf(const Shading& shading) const;
        // An axial or radial one in user space on the page. Where it does not go on past an end that `reach` has places beyond, it ends in a
        // clear stop. Nothing for the other types, or when its colours cannot be read. `exact` is false for circles that do not hold each other.
        std::optional<Gradient> gradientOf(const Shading& shading, const BLBox& reach, bool& exact);
        // One by a function of the place, or `plain` where there is none, as a function paint on the page; a soft mask's shading of that kind is its
        // alpha. Nothing when its functions cannot be said in wrangle code.
        std::optional<Gradient> functionOf(const Shading* shading, const newui::Color& plain, const Shading* mask, const BLBox& reach);
        // Any other one over `area` of the page, `scale` pixels to the point; the image is that of `box`. Empty when it cannot be read.
        BLImage drawn(const Shading& shading, const BLPath& area, BLFillRule rule, const BLBox& box, double scale);

    private:
        // A corner of a mesh's triangle: where it is, and its colour, or in `r` what its function makes a colour of.
        struct Corner {
            double x = 0.0, y = 0.0;
            float r = 0.0f, g = 0.0f, b = 0.0f;
        };
        using Triangles = std::vector<Corner>;   // three corners each

        const Object& dictOf(const Shading& shading) const { return file_.resolve(*shading.reference); }
        std::optional<newui::Color> colorAt(const Object& function, const ColorSpace& space, const std::vector<double>& inputs);
        Gradient::Stops stopsOf(const Object& function, const ColorSpace& space, double t0, double t1);
        bool trianglesOf(const Shading& shading, const ColorSpace& space, double scale, Triangles& out);

        const File& file_;
        ColorReader& colors_;
    };

}
