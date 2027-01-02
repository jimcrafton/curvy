#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace jitnodes {
    class Node;
}

namespace curvy {

    // What an export draws as a picture because its format has nothing for it (docs/gradients-plan.md, PN-17), each object and kind once.
    // @reflect ignore=true
    class DrawnPictures {
    public:
        // @reflect ignore=true
        enum class Kind { PointGradient, ConicGradient, FunctionPaint, Splats };
        // @reflect ignore=true
        enum class Part { Fill, Stroke, None };

        // @reflect ignore=true
        struct Entry {
            Kind kind = Kind::Splats;
            Part part = Part::None;
            std::string object;   // its label; empty for what is of the whole artboard
            std::string key;      // of the first of its shapes drawn as a picture
        };

        // `nodes` are the ones the shape's key names, from the root down.
        void add(Kind kind, Part part, const std::vector<jitnodes::Node*>& nodes, const std::string& key);
        void addSplats();

        bool empty() const { return entries_.empty(); }
        const std::vector<Entry>& entries() const { return entries_; }
        // How many objects it is about; the splats are none.
        std::size_t objectCount() const;

        // "conic gradient"
        static std::string nameOf(Kind kind);
        // "Halo: conic gradient (stroke)"
        static std::string textOf(const Entry& entry);
        // A line for each kind, in the words the imports use: "2 conic gradients, drawn as pictures: Halo, Sun".
        std::vector<std::string> warnings() const;

    private:
        std::vector<Entry> entries_;
        std::set<std::tuple<Kind, Part, std::uint32_t>> seen_;   // by the object's uid
        std::set<std::uint32_t> objects_;
    };

}
