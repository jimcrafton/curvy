#pragma once

// PDF colour spaces, functions and shadings, as far as curvy needs them: everything ends as an RGB colour.

#include "curvy/io/pdf/pdfobjects.h"

#include <newui/color.h>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy::pdf {

    // @reflect ignore=true
    struct ColorSpace {
        enum Kind { Gray, Rgb, Cmyk, Lab, Tint, Indexed, Pattern };
        Kind kind = Gray;
        int components = 1;
        const Object* tint = nullptr;            // Tint (Separation, DeviceN): the function from inks to `base`
        std::shared_ptr<const ColorSpace> base;
        std::string table;                       // Indexed: the colours in `base`, a byte for each component
        double low[2] = {-100.0, -100.0};        // Lab: from and to where a and b go
        double high[2] = {100.0, 100.0};

        // What the least and the most a sample of a picture can say stand for, in component `index`.
        double lowest(std::size_t index) const { return kind == Lab && index > 0 && index < 3 ? low[index - 1] : 0.0; }
        double highest(std::size_t index) const { return kind != Lab || index > 2 ? 1.0 : (index == 0 ? 100.0 : high[index - 1]); }
    };

    // Reads colour spaces and evaluates functions of one file; it keeps the sample tables it has decoded.
    // @reflect ignore=true
    class ColorReader {
    public:
        explicit ColorReader(const File& file) : file_(file) {}

        // `space` as written: a name (looked up in the resources' ColorSpace when it is not a device space) or an array.
        ColorSpace spaceOf(const Object& space, const Object& resources, int depth = 0) const;
        newui::Color colorOf(const ColorSpace& space, const std::vector<double>& components);

        // The colour halfway along everything an axial or radial shading runs through; nothing for the other kinds (meshes).
        std::optional<newui::Color> averageOf(const Object& shading, const Object& resources);

    private:
        // Function types 0 (sampled), 2 and 3, or an array of them, one for each component. False for a PostScript function (type 4).
        bool evaluate(const Object& function, const std::vector<double>& inputs, std::vector<double>& out, int depth);
        bool evaluateSampled(const Object& function, const Object& dict, const std::vector<double>& inputs, std::vector<double>& out);

        const File& file_;
        std::map<int, std::string> samples_;
    };

}
