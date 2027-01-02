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

        // Any function (sampled, exponential, stitched or a calculator's), or an array of them, one for each component: its outputs go after what
        // is in `out`. False for one that cannot be read.
        bool evaluate(const Object& function, const std::vector<double>& inputs, std::vector<double>& out, int depth = 0);

        // The operators of a calculator function.
        enum class Calc { Abs, Add, And, Atan, Bitshift, Ceiling, Copy, Cos, Cvi, Cvr, Div, Dup, Eq, Exch, Exp, False, Floor, Ge, Gt, Idiv, If, Ifelse, Index, Le, Ln, Log,
                          Lt, Mod, Mul, Ne, Neg, Not, Or, Pop, Roll, Round, Sin, Sqrt, Sub, True, Truncate, Xor };
        // A step of a calculator function: a number, an operator, or a block for the if or ifelse after it.
        struct Step {
            enum Kind { Number, Operator, Block };
            Kind kind = Number;
            double value = 0.0;
            int operation = 0;
            std::vector<Step> block;
        };
        using Program = std::vector<Step>;
        // The program of a calculator function; null for one that cannot be read.
        const Program* programOf(const Object& function);
        // A sampled function before its Range cuts it off, which is done between the samples and not at them.
        bool evaluateSampled(const Object& function, const Object& dict, const std::vector<double>& inputs, std::vector<double>& out);

    private:
        static bool parseProgram(const std::string& text, std::size_t& at, Program& out, int depth);
        static bool runProgram(const Program& program, std::vector<double>& stack);
        bool evaluateProgram(const Object& function, const Object& dict, const std::vector<double>& inputs, std::vector<double>& out);

        const File& file_;
        std::map<int, std::string> samples_;
        std::map<int, Program> programs_;   // empty for one that cannot be read
    };

}
