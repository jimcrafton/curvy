#pragma once

#include <cstddef>
#include <string>

namespace curvy {

    // Where a language's checker refuses a text: 1-based line and column of the offending token (the end is the same place when the checker
    // gives none), and its own message ("invalid syntax", "unterminated string literal ...", "wrangle parse error ...").
    struct SyntaxProblem {
        int line = 1;
        int column = 1;
        int endLine = 1;
        int endColumn = 1;
        std::string message;

        // At a byte of the code.
        static SyntaxProblem at(const std::string& code, std::size_t offset, const std::string& message);
        // What jitnodes::parseWrangle threw for this code; the message is its own without where it is.
        static SyntaxProblem ofWrangle(const std::string& code, const std::string& what);
    };

}
