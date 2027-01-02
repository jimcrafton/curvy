#pragma once

// A function paint as PDF's calculator functions (type 4), so that the program that shows the file works the colours out itself
// (docs/gradients-plan.md, PN-15).

#include "curvy/document/functionpaint.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy::pdf {

    // @reflect ignore=true
    class Calculator {
    public:
        // The program as it is for this paint: its numbers, its time and the attributes it reads are written as numbers.
        Calculator(const Gradient& paint, float intensity);

        // Why it cannot be one ("makes it too long for a PDF function"); empty when it can.
        const std::string& problem() const { return problem_; }
        // From x and y to red, green and blue, and to the alpha.
        const std::string& colors() const { return colors_; }
        const std::string& alphas() const { return alphas_; }
        // The alpha when it is the same everywhere.
        const std::optional<double>& alpha() const { return alpha_; }

        // What a fill or stroke node has to say of its program: why it cannot run, or why it goes to PDF as a picture. Empty for most.
        static std::string noteOf(const std::string& program);

    private:
        class Writer;
        std::string problem_, colors_, alphas_;
        std::optional<double> alpha_;
    };

}
