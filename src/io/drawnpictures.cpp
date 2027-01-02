#include "curvy/io/drawnpictures.h"

#include "curvy/document/objectnode.h"

#include <jitnodes/graph/node.h>

#include <algorithm>

namespace curvy {

    void DrawnPictures::add(Kind kind, Part part, const std::vector<jitnodes::Node*>& nodes, const std::string& key) {
        const jitnodes::Node* object = nullptr;
        for (const jitnodes::Node* node : nodes) {
            if (node == nullptr) {
                break;
            }
            if (object == nullptr || objecttree::asShapeObject(*object) == nullptr || objecttree::asShapeObject(*node) != nullptr) {
                object = node;
            }
        }
        const std::uint32_t uid = object != nullptr ? object->uid() : 0;
        if (!seen_.insert({kind, part, uid}).second) {
            return;
        }
        objects_.insert(uid);
        entries_.push_back(Entry{kind, part, object != nullptr ? objectLabel(*object) : std::string(), key});
    }

    void DrawnPictures::addSplats() {
        if (seen_.insert({Kind::Splats, Part::None, 0}).second) {
            entries_.push_back(Entry());
        }
    }

    std::size_t DrawnPictures::objectCount() const {
        return objects_.size();
    }

    std::string DrawnPictures::nameOf(Kind kind) {
        switch (kind) {
            case Kind::PointGradient:
                return "point gradient";
            case Kind::ConicGradient:
                return "conic gradient";
            case Kind::FunctionPaint:
                return "function paint";
            case Kind::Splats:
                break;
        }
        return "splats";
    }

    std::string DrawnPictures::textOf(const Entry& entry) {
        if (entry.kind == Kind::Splats) {
            return "All splats on the artboard";
        }
        return entry.object + ": " + nameOf(entry.kind) + (entry.part == Part::Stroke ? " (stroke)" : " (fill)");
    }

    std::vector<std::string> DrawnPictures::warnings() const {
        constexpr std::size_t kMostNames = 10;
        std::vector<std::string> lines;
        for (const Kind kind : {Kind::PointGradient, Kind::ConicGradient, Kind::FunctionPaint, Kind::Splats}) {
            std::size_t count = 0;
            std::vector<std::string> names;
            for (const Entry& entry : entries_) {
                if (entry.kind != kind) {
                    continue;
                }
                ++count;
                if (!entry.object.empty() && std::find(names.begin(), names.end(), entry.object) == names.end()) {
                    names.push_back(entry.object);
                }
            }
            if (count == 0) {
                continue;
            }
            if (kind == Kind::Splats) {
                lines.push_back("splats, drawn as a picture");
                continue;
            }
            std::string line = std::to_string(count) + " " + nameOf(kind) + (count == 1 ? ", drawn as a picture" : "s, drawn as pictures");
            for (std::size_t i = 0; i < names.size() && i < kMostNames; ++i) {
                line += (i == 0 ? ": " : ", ") + names[i];
            }
            if (names.size() > kMostNames) {
                line += " and " + std::to_string(names.size() - kMostNames) + " more";
            }
            lines.push_back(line);
        }
        return lines;
    }

}
