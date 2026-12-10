#include "curvy/document/sizetext.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/base/units.h"

#include <cmath>

namespace curvy {

    std::string sizetext::format(const SketchDocument& document, double points) {
        const DocumentUnits& units = document.units();
        return units::format(units::toDisplay(points, Quantity::Length, units, double(document.ppi())), units.length, 2);
    }

    bool sizetext::parseSigned(const SketchDocument& document, const std::string& text, double& points) {
        double parsed = 0.0;
        if (!units::parseQuantity(text, Quantity::Length, document.units(), double(document.ppi()), parsed) || !std::isfinite(parsed)) {
            return false;
        }
        points = parsed;
        return true;
    }

    bool sizetext::parse(const SketchDocument& document, const std::string& text, double& points) {
        double parsed = 0.0;
        if (!parseSigned(document, text, parsed) || parsed <= 0.0) {
            return false;
        }
        points = parsed;
        return true;
    }

}
