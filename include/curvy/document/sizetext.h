#pragma once

#include <string>

namespace curvy {

    class SketchDocument;

    // A length as the options card shows and takes it: in the document's length unit with the unit's name ("120 mm"), and typed with or
    // without a unit (a bare number is in the document's unit). Static and stateless.
    // @reflect ignore=true
    class SizeText {
    public:
        static std::string format(const SketchDocument& document, double points);
        // False for text that is not a length greater than zero.
        static bool parse(const SketchDocument& document, const std::string& text, double& points);
        // The same for a position: any finite length, zero and negative included.
        static bool parseSigned(const SketchDocument& document, const std::string& text, double& points);
    };

}
