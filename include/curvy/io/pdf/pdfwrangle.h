#pragma once

// PDF functions as wrangle code (docs/gradients-plan.md, PN-15): what a function-based shading paints, as the program of a function paint.

#include "curvy/io/pdf/pdfcolor.h"

#include <blend2d/blend2d.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curvy::pdf {

    // Builds one program. What a file's functions work out is held as a graph of expressions, so the stack of a calculator function needs only
    // be run through once, and what is used twice is worked out once. Throws std::runtime_error for what wrangle code cannot say.
    // @reflect ignore=true
    class WrangleBuilder {
    public:
        using Value = int;
        using Color = std::array<Value, 3>;

        WrangleBuilder(const File& file, ColorReader& colors) : file_(file), colors_(colors) {}

        Value number(double value);
        Value x() { return make("x", {}); }
        Value y() { return make("y", {}); }
        // An operator of wrangle code ("+", "<", "?", "neg") or the name of one of its functions.
        Value make(const std::string& what, std::vector<Value> of);
        // x and y as a matrix moves them.
        std::array<Value, 2> moved(const BLMatrix2D& m);
        Value inside(Value v, double low, double high);

        // The outputs of a function, or of an array of them.
        std::vector<Value> call(const Object& function, const std::vector<Value>& inputs, int depth = 0);
        Color colorOf(const ColorSpace& space, const std::vector<Value>& components);

        // The program that leaves this colour and alpha.
        std::string program(const Color& color, Value alpha) const;

    private:
        struct Node {
            std::string what;
            std::vector<Value> of;
            double value = 0.0;   // of a "number"
        };
        struct Printed {
            std::string text;
            int strength = 9;
        };

        std::vector<Value> sampled(const Object& function, const Object& dict, const std::vector<Value>& inputs);
        void run(const ColorReader::Program& program, std::vector<Value>& stack);
        Value rampOf(const std::vector<double>& values);
        Value truthOf(Value v);
        Value valueOf(Value v);
        bool isNumber(Value v) const { return nodes_[std::size_t(v)].what == "number"; }
        bool isTruth(Value v) const;
        double at(Value v) const { return nodes_[std::size_t(v)].value; }
        Printed print(Value v, const std::map<Value, std::string>& names) const;

        const File& file_;
        ColorReader& colors_;
        std::vector<Node> nodes_;
        std::map<std::string, Value> known_;
        std::vector<std::string> ramps_;
    };

}
