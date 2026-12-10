#include "curvy/base/curvefit.h"

#include <jitnodes/geo/curveFit.h>

namespace curvy {

    namespace {
        std::vector<jitnodes::CurveFit::Point> toPoints(const std::vector<BLPoint>& points) {
            std::vector<jitnodes::CurveFit::Point> out;
            out.reserve(points.size());
            for (const BLPoint& p : points) {
                out.push_back({p.x, p.y});
            }
            return out;
        }

        std::vector<BLPoint> toBl(const std::vector<jitnodes::CurveFit::Point>& points) {
            std::vector<BLPoint> out;
            out.reserve(points.size());
            for (const jitnodes::CurveFit::Point& p : points) {
                out.push_back(BLPoint(p.x, p.y));
            }
            return out;
        }
    }

    std::vector<curvefit::Anchor> curvefit::fit(const std::vector<BLPoint>& points, double tolerance) {
        std::vector<Anchor> anchors;
        for (const jitnodes::CurveFit::Anchor& a : jitnodes::CurveFit::fit(toPoints(points), tolerance)) {
            Anchor mapped;
            mapped.point = BLPoint(a.point.x, a.point.y);
            mapped.in = BLPoint(a.in.x, a.in.y);
            mapped.out = BLPoint(a.out.x, a.out.y);
            mapped.hasIn = a.hasIn;
            mapped.hasOut = a.hasOut;
            anchors.push_back(mapped);
        }
        return anchors;
    }

    std::vector<BLPoint> curvefit::smooth(const std::vector<BLPoint>& points, int passes) {
        return toBl(jitnodes::CurveFit::smooth(toPoints(points), passes));
    }

    std::vector<BLPoint> curvefit::controlPoints(const std::vector<Anchor>& anchors) {
        std::vector<BLPoint> points;
        if (anchors.empty()) {
            return points;
        }
        points.push_back(anchors[0].point);
        for (std::size_t i = 1; i < anchors.size(); ++i) {
            const Anchor& from = anchors[i - 1];
            const Anchor& to = anchors[i];
            points.push_back(from.hasOut ? from.out : from.point);
            points.push_back(to.hasIn ? to.in : to.point);
            points.push_back(to.point);
        }
        return points;
    }

}
