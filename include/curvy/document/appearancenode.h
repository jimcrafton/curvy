#pragma once

#include "curvy/document/gradient.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/node.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const fillNodeType = "curvyFill";
    inline const char* const strokeNodeType = "curvyStroke";

    // A fill or stroke of the shapes that reach it. It passes the geometry on with the look stamped onto every primitive as attributes, so
    // the cooked result describes itself and the nodes after it (transforms, warps, merges) carry the look along. An invisible one passes its
    // input on untouched. Stamped, per primitive:
    //   fill   - fill.r fill.g fill.b fill.a (alpha already times opacity, sRGB 0..1), fill.evenOdd
    //   stroke - stroke.r stroke.g stroke.b stroke.a, stroke.width, stroke.cap, stroke.join, stroke.miter
    // With a gradient (docs/gradients-plan.md, PN-11): fill.paint or stroke.paint, a string attribute whose table holds the paints and whose
    // ids are 0 for a solid one; the points keep where they are in the gradient's space (fill.u fill.v); and fill.a is the opacity alone.
    // PaintColumns reads them.
    // @reflect ignore=true
    class AppearanceNode : public jitnodes::Node {
    public:
        enum class Kind { Fill, Stroke };

        AppearanceNode(const char* type, Kind kind);

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;
        bool dependsOnPlayhead() const override;

        Kind part() const { return kind_; }
        // Whether the paint is a gradient, or a function paint, now.
        bool hasGradient() const { return getFloat("paint") >= 0.5f; }
        // The paint at a time, its other parameters as last evaluated; a node without stops of its own has those its colour starts with.
        Gradient gradientAt(double time) const;

        // The stops are one list, the parameter `stops`. Each key of `stopsKey` holds a list instead (docs/gradients-plan.md): its value is the
        // number of a list kept in `stopLists`, and between two keys with as many stops the colours and offsets go over with the key's ease;
        // a key with another count holds.
        static constexpr const char* stopsParam = "stops";
        static constexpr const char* stopListsParam = "stopLists";
        static constexpr const char* stopsKeyParam = "stopsKey";
        Gradient::Stops stopsAt(double time) const;
        // A function paint's program (FunctionPaint) and the numbers it reads as a, b, c and d. One that cannot run paints with the plain colour.
        static constexpr const char* functionParam = "function";
        static constexpr const char* numberParams[4] = {"functionA", "functionB", "functionC", "functionD"};
        bool hasFunction() const { return Gradient::Kind(int(getFloat("paint") + 0.5f)) == Gradient::Kind::Function; }
        // Paints with the gradient, as plain values.
        void setGradient(const Gradient& gradient);
        // Replaces the one list that holds at all times; the keys go.
        void setStops(const Gradient::Stops& stops);
        // Puts the stops in the key at `time`, which keeps its ease, or in a new linear one.
        void keyStops(double time, const Gradient::Stops& stops);
        // The list a key value names, as text; and a list stored for a key, whose value is returned. One no key names goes at the next edit.
        std::string stopListOf(float value) const;
        float addStopList(const std::string& stops);
        // The same change in the one list and in every key's (a linked swatch's colour).
        void editStops(const std::function<void(GradientStop&)>& edit);
        // The parameters only a gradient uses, without `paint`.
        static const std::vector<std::string>& gradientParams();

    private:
        void stamp(jitnodes::Geometry& geometry, jitnodes::CookContext& context) const;
        void stampPaint(jitnodes::Geometry& geometry, jitnodes::CookContext& context, const std::string& prefix) const;
        void stampInputs(jitnodes::Geometry& geometry, const Gradient& paint, jitnodes::AttribArray& paints) const;
        // A gradient, or a function paint that can run.
        bool paintsWithMore() const;
        std::map<int, std::string> stopLists() const;
        void storeStopLists(std::map<int, std::string> lists, bool onlyUsed);
        Gradient::Stops listStops(float value) const;
        static void fillColumn(jitnodes::Geometry& geometry, const std::string& name, float value);

        Kind kind_;
    };

    void registerAppearanceNodes();

}
