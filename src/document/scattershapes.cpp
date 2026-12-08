#include "curvy/document/scattershapes.h"

#include <cmath>
#include <cstdint>
#include <utility>

namespace curvy {

    namespace {

        constexpr double kPi = 3.14159265358979323846;

        const std::vector<ScatterShapes::Entry>& entries() {
            static const std::vector<ScatterShapes::Entry> list = {
                {"Dots", 0.133f, 0.133f, 0.133f},
                {"Stars", 0.949f, 0.722f, 0.141f},
                {"Squares", 0.2f, 0.4f, 0.8f},
                {"Diamonds", 0.8f, 0.2f, 0.3f},
            };
            return list;
        }

        std::vector<std::pair<double, double>> outline(std::size_t index) {
            std::vector<std::pair<double, double>> points;
            switch (index) {
                case 1: {
                    for (int k = 0; k < 10; ++k) {
                        const double radius = k % 2 == 0 ? 6.0 : 2.5;
                        const double angle = -kPi / 2.0 + kPi * k / 5.0;
                        points.push_back({radius * std::cos(angle), radius * std::sin(angle)});
                    }
                    break;
                }
                case 2: {
                    points = {{-4.0, -4.0}, {4.0, -4.0}, {4.0, 4.0}, {-4.0, 4.0}};
                    break;
                }
                case 3: {
                    points = {{0.0, -6.0}, {4.0, 0.0}, {0.0, 6.0}, {-4.0, 0.0}};
                    break;
                }
                default: {
                    for (int k = 0; k < 16; ++k) {
                        const double angle = 2.0 * kPi * k / 16.0;
                        points.push_back({4.0 * std::cos(angle), 4.0 * std::sin(angle)});
                    }
                    break;
                }
            }
            return points;
        }

    }

    std::size_t ScatterShapes::count() {
        return entries().size();
    }

    const ScatterShapes::Entry& ScatterShapes::entry(std::size_t index) {
        return entries()[index < entries().size() ? index : 0];
    }

    std::size_t ScatterShapes::find(const std::string& name) {
        for (std::size_t i = 0; i < entries().size(); ++i) {
            if (entries()[i].name == name) {
                return i;
            }
        }
        return entries().size();
    }

    std::shared_ptr<jitnodes::Geometry> ScatterShapes::geometry(std::size_t index) {
        const auto points = outline(index < entries().size() ? index : 0);
        auto geometry = std::make_shared<jitnodes::Geometry>();
        geometry->resizePoints(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            geometry->x()[i] = static_cast<float>(points[i].first);
            geometry->y()[i] = static_cast<float>(points[i].second);
        }
        jitnodes::Primitive prim;
        prim.start = 0;
        prim.count = static_cast<std::uint32_t>(points.size());
        prim.closed = true;
        geometry->addPrimitive(prim);
        return geometry;
    }

}
