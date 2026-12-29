#pragma once

// The pictures of a PDF file (docs/images-symbols-undo-plan.md, DG-54).

#include "curvy/base/backgroundtask.h"
#include "curvy/document/picture.h"
#include "curvy/io/pdf/pdfcolor.h"
#include "curvy/io/pdf/pdfobjects.h"

#include <newui/color.h>

#include <blend2d/blend2d.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curvy::pdf {

    // What a JPEG says about itself before its pixels.
    // @reflect ignore=true
    struct JpegHeader {
        int width = 0;
        int height = 0;
        int components = 0;
        std::string profile;   // its ICC colour profile; empty without one
    };

    // Nothing for bytes that are no JPEG, or one of a kind DCTDecode does not have (lossless, arithmetic coding).
    std::optional<JpegHeader> jpegHeader(const std::string& bytes);

    // The JPEG without its EXIF data: a PDF shows it as it is stored, whatever its orientation there says.
    std::string withoutExif(const std::string& bytes);

    // The dictionary of an inline image with the names an image XObject has.
    Object fullNames(const Object& inlineImage);

    // Makes pictures of a file's images. A JPEG is kept as it is where it shows the same by itself; everything else (raw samples, soft
    // masks, colours other than its own) becomes a PNG.
    // @reflect ignore=true
    class ImageReader {
    public:
        explicit ImageReader(const File& file) : file_(file), colors_(file) {}

        // `image`, with its stream's data as File::streamOf gives it. A stencil mask is painted in `ink`. Null for an image curvy cannot read.
        PictureHandle read(const Object& image, std::string data, const std::string& rest, const Object& resources, const newui::Color& ink,
                           const std::string& name);

    private:
        struct Samples {
            int width = 0;
            int height = 0;
            int components = 0;
            int bits = 8;
            std::string data;   // rows of whole bytes
        };

        // How opaque each pixel is, for a picture of its own size.
        struct Mask {
            int width = 0;
            int height = 0;
            std::vector<std::uint8_t> alpha;
        };

        bool samplesOf(const Object& image, std::string data, const std::string& rest, int components, Samples& out) const;
        std::vector<double> decodeOf(const Object& image, const ColorSpace& space, int bits) const;
        // The mask an SMask or Mask stream makes; no alpha when it cannot be read.
        Mask maskOf(const Object& reference, bool soft) const;
        BLImage colored(const Samples& samples, const ColorSpace& space, const std::vector<double>& decode, const std::vector<Object>& hidden);

        const File& file_;
        ColorReader colors_;
        const Object nothing_{};
    };

    // An image XObject and the resources its names are looked up in.
    // @reflect ignore=true
    struct ImageSource {
        const Object* image = nullptr;
        const Object* resources = nullptr;
    };

    // Reads images, by object number, on several threads. One that cannot be read is null.
    std::map<int, PictureHandle> readImages(const File& file, const std::map<int, ImageSource>& images, TaskProgress& progress, float from, float to);

}
