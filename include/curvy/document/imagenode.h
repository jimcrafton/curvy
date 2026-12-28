#pragma once

#include "curvy/document/picture.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/node.h>

#include <blend2d/blend2d.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const imageNodeType = "curvyImage";

    // A picture in the artwork (DG-53): a rectangle, as a shape of four points, whose primitive names the picture that fills it, so what moves,
    // hides, picks and copies shapes does the same to it. It is the whole chain of a shape object; a fill or stroke after it is drawn under and over
    // the picture. The node keeps the picture itself by handle: its clones in the undo steps share it, and its parameters only name it.
    // @reflect ignore=true
    class ImageNode : public jitnodes::Node {
    public:
        ImageNode();

        // Null when there is none: a linked file is gone, or an embedded picture's bytes are lost.
        const PictureHandle& picture() const { return picture_; }
        // Embedded, or linked for a picture that is (its `file` is then the path).
        void setPicture(const PictureHandle& picture);
        // The linked file; empty for an embedded picture.
        const std::string& file() const { return getString("file"); }
        // Finds the picture its parameters name, reading a linked file; false when it is missing.
        bool resolve();

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;
        std::size_t ownStateBytes(const jitnodes::Node* other) const override;

    protected:
        void stringChanged(const std::string& name) override;

    private:
        std::string wantedKey() const;

        PictureHandle picture_;
        std::string tried_;   // the key resolve() found nothing for
    };

    // The pictures of cooked artwork, by primitive.
    // @reflect ignore=true
    class PictureColumns {
    public:
        // What fills the box of a primitive.
        // @reflect ignore=true
        struct Fill {
            std::string key;                // pictures::find gives the picture
            double opacity = 1.0;
            bool smooth = true;
            BLBox part{0.0, 0.0, 1.0, 1.0};   // of the picture, as shares of its width and height
        };

        // The geometry must outlive it.
        explicit PictureColumns(const jitnodes::Geometry& geometry);

        bool any() const { return names_ != nullptr; }
        // Whether a primitive is a picture's box.
        bool on(std::uint32_t primitive) const { return names_ != nullptr && !names_->stringAt(primitive).empty(); }
        Fill at(std::uint32_t primitive) const;
        // From a picture's pixels (`width` by `height` of them) to the geometry's units, by the box's first corner and the two next to it;
        // nothing for a box without an area.
        std::optional<BLMatrix2D> placeOf(std::uint32_t primitive, double width, double height) const;
        // How opaque (0 to 1) the picture is at a point of the box, a missing one wholly.
        double alphaAt(std::uint32_t primitive, const BLPoint& at) const;

    private:
        const jitnodes::Geometry& geometry_;
        const jitnodes::AttribArray* names_ = nullptr;
    };

    void registerImageNode();

}
