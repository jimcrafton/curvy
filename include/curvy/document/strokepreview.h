#pragma once

#include "curvy/document/inputattributes.h"
#include "curvy/document/inputstroke.h"

#include <jitnodes/graph/network.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy {

    // A test stroke run through an input asset, for the library graph's strip: `before()` is the stroke with the standard attributes, `after()` what
    // the asset made of it. The asset is the subnet being edited (so an edit that is not published yet shows at once) or an installed one. A cook that
    // fails leaves `after()` null and its text in error().
    // @reflect ignore=true
    class StrokePreview {
    public:
        void setStroke(StrokeData stroke);
        const StrokeData& stroke() const { return stroke_; }

        // Cooks the subnet `subnet` of `network` (an input asset under construction) on the stroke.
        void compute(const jitnodes::Network& network, jitnodes::NodeId subnet);
        // Cooks the installed input asset `type` on the stroke; "" shows no asset (after() is the same as before()).
        void computeAsset(const std::string& type);

        const jitnodes::GeometryHandle& before() const { return before_; }
        const jitnodes::GeometryHandle& after() const { return after_; }
        const std::string& error() const { return error_; }

        // The float point attributes of `geometry`, and one as a column; empty for a name it does not have.
        static std::vector<std::string> attributeNames(const jitnodes::GeometryHandle& geometry);
        static std::vector<float> column(const jitnodes::GeometryHandle& geometry, const std::string& name);

    private:
        void cook(const std::function<jitnodes::NodeId(jitnodes::Network&)>& makeAsset);

        StrokeData stroke_;
        jitnodes::GeometryHandle before_;
        jitnodes::GeometryHandle after_;
        std::string error_;
    };

}
