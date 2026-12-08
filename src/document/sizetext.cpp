#include "curvy/document/sizetext.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/base/units.h"

#include <cmath>

namespace curvy {

    std::string SizeText::format(const SketchDocument& document, double points) {
        const DocumentUnits& units = document.units();
        return Units::format(Units::toDisplay(points, Quantity::Length, units, double(document.ppi())), units.length, 2);
    }

    bool SizeText::parseSigned(const SketchDocument& document, const std::string& text, double& points) {
        double parsed = 0.0;
        if (!Units::parseQuantity(text, Quantity::Length, document.units(), double(document.ppi()), parsed) || !std::isfinite(parsed)) {
            return false;
        }
        points = parsed;
        return true;
    }

    bool SizeText::parse(const SketchDocument& document, const std::string& text, double& points) {
        double parsed = 0.0;
        if (!parseSigned(document, text, parsed) || parsed <= 0.0) {
            return false;
        }
        points = parsed;
        return true;
    }

}
