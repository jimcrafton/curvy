#include "curvy/scripting/wranglecheck.h"

#include <jitnodes/jit/exprParser.h>

#include <stdexcept>

namespace curvy {

    const std::vector<WrangleFunction>& wrangleFunctions() {
        static const std::vector<WrangleFunction> functions = {
            {"min", 2}, {"max", 2}, {"abs", 1}, {"sqrt", 1}, {"clamp", 3}, {"lerp", 3}, {"floor", 1},
            {"ceil", 1}, {"sin", 1}, {"cos", 1}, {"exp", 1}, {"log", 1}, {"pow", 2},
            {"tan", 1}, {"asin", 1}, {"acos", 1}, {"atan", 1}, {"atan2", 2}, {"radians", 1}, {"degrees", 1},
            {"fmod", 2}, {"fract", 1}, {"smoothstep", 3}, {"fit", 5}, {"hsv", 4}, {"hsl", 4},
        };
        return functions;
    }

    std::optional<SyntaxProblem> checkWrangle(const std::string& code) {
        try {
            std::vector<jitnodes::WrangleParam> declared;
            jitnodes::parseWrangle(code, {"a", "b", "c", "d"}, {}, &declared);
            return std::nullopt;
        } catch (const std::runtime_error& error) {
            return SyntaxProblem::ofWrangle(code, error.what());
        }
    }

}
