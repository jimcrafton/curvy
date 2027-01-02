#include "curvy/base/syntaxproblem.h"

#include <algorithm>
#include <cstdlib>

namespace curvy {

    SyntaxProblem SyntaxProblem::ofWrangle(const std::string& code, const std::string& what) {
        const std::string prefix = "wrangle parse error at offset ";
        std::size_t offset = code.size();
        std::string message = what;
        if (const std::size_t colon = what.find(':', prefix.size()); what.compare(0, prefix.size(), prefix) == 0 && colon != std::string::npos) {
            offset = std::size_t(std::strtoull(what.c_str() + prefix.size(), nullptr, 10));
            message = what.substr(colon + 1);
            if (!message.empty() && message.front() == ' ') {
                message.erase(0, 1);
            }
        }
        return at(code, offset, message);
    }

    SyntaxProblem SyntaxProblem::at(const std::string& code, std::size_t offset, const std::string& message) {
        SyntaxProblem problem;
        problem.message = message;
        for (std::size_t i = 0; i < (std::min)(offset, code.size()); ++i) {
            if (code[i] == '\n') {
                ++problem.line;
                problem.column = 1;
            } else if ((static_cast<unsigned char>(code[i]) & 0xC0u) != 0x80u) {   // a UTF-8 continuation byte does not start a character
                ++problem.column;
            }
        }
        problem.endLine = problem.line;
        problem.endColumn = problem.column;
        return problem;
    }

}
