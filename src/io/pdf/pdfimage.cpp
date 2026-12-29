#include "curvy/io/pdf/pdfimage.h"

#include "curvy/document/pagesnapshot.h"

#include <newui/imagedecode.h>

#include <blend2d/blend2d.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iterator>
#include <new>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>

namespace curvy::pdf {

    namespace {

        constexpr double kMaxPixels = 128.0 * 1024.0 * 1024.0;
        constexpr unsigned kMaxThreads = 16;
        constexpr std::size_t kMaxColors = 1u << 18;

        bool isJpeg(const std::string& filter) { return filter == "DCTDecode" || filter == "DCT"; }
        bool isFax(const std::string& filter) { return filter == "CCITTFaxDecode" || filter == "CCF"; }

        std::uint8_t byteOf(double share) {
            return std::uint8_t(std::clamp(share, 0.0, 1.0) * 255.0 + 0.5);
        }

        std::uint32_t packed(std::uint32_t r, std::uint32_t g, std::uint32_t b) {
            return 0xFF000000u | (r << 16) | (g << 8) | b;
        }

        std::uint32_t packed(const newui::Color& color) {
            return packed(byteOf(color.r), byteOf(color.g), byteOf(color.b));
        }

        std::uint32_t timesAlpha(std::uint32_t pixel, std::uint32_t alpha) {
            const auto part = [&](int shift) { return (((pixel >> shift) & 255u) * alpha + 127u) / 255u << shift; };
            return (alpha << 24) | part(16) | part(8) | part(0);
        }

        std::uint32_t* rowOf(const BLImageData& data, int y) {
            return reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(data.pixel_data) + std::intptr_t(y) * data.stride);
        }

        std::size_t rowBytes(int width, int components, int bits) {
            return (std::size_t(width) * std::size_t(components) * std::size_t(bits) + 7) / 8;
        }

        // One row's samples as a byte each: of 16 bits the upper 8.
        void unpack(const std::string& data, std::size_t row, std::size_t stride, int bits, std::vector<std::uint8_t>& out) {
            const auto* from = reinterpret_cast<const std::uint8_t*>(data.data()) + row * stride;
            if (bits == 8) {
                std::copy(from, from + out.size(), out.begin());
                return;
            }
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (bits == 16) {
                    out[i] = from[i * 2];
                } else {
                    const std::size_t bit = i * std::size_t(bits);
                    out[i] = std::uint8_t((from[bit / 8] >> (8 - bits - int(bit % 8))) & ((1 << bits) - 1));
                }
            }
        }

        // A black and white fax page as the TIFF file it would be, which the system's codecs read.
        std::string faxAsTiff(const std::string& data, int width, int height, double k) {
            std::string out("II*\0\x08\0\0\0", 8);
            const auto two = [&out](std::uint32_t v) {
                out += char(v & 255u);
                out += char((v >> 8) & 255u);
            };
            const auto four = [&](std::uint32_t v) {
                two(v & 0xFFFFu);
                two(v >> 16);
            };
            const std::pair<int, std::uint32_t> entries[] = {{256, std::uint32_t(width)}, {257, std::uint32_t(height)}, {258, 1}, {259, k < 0.0 ? 4u : 3u},
                                                             {262, 0}, {273, 8 + 2 + 10 * 12 + 4}, {277, 1}, {278, std::uint32_t(height)},
                                                             {279, std::uint32_t(data.size())}, {k < 0.0 ? 293 : 292, k > 0.0 ? 1u : 0u}};
            two(std::uint32_t(std::size(entries)));
            for (const auto& [tag, value] : entries) {
                two(std::uint32_t(tag));
                two(4);
                four(1);
                four(value);
            }
            four(0);
            return out + data;
        }

        // The markers of a JPEG before its pixels: each one's code, where it starts and how long it is, with its two marker bytes.
        struct Marker {
            int code = 0;
            std::size_t at = 0;
            std::size_t size = 0;
        };

        std::vector<Marker> markersOf(const std::string& bytes) {
            std::vector<Marker> out;
            const auto byte = [&bytes](std::size_t i) { return std::size_t(std::uint8_t(bytes[i])); };
            if (bytes.size() < 4 || byte(0) != 0xFF || byte(1) != 0xD8) {
                return out;
            }
            std::size_t at = 2;
            while (at + 4 <= bytes.size() && byte(at) == 0xFF) {
                const int code = int(byte(at + 1));
                if (code == 0xFF) {
                    ++at;
                    continue;
                }
                const std::size_t size = 2 + (byte(at + 2) << 8) + byte(at + 3);
                if (code == 0xDA || code == 0xD9 || size < 4 || at + size > bytes.size()) {
                    break;
                }
                out.push_back(Marker{code, at, size});
                at += size;
            }
            return out;
        }

    }

    std::optional<JpegHeader> jpegHeader(const std::string& bytes) {
        JpegHeader header;
        const std::string_view all(bytes), mark("ICC_PROFILE\0", 12);
        for (const Marker& marker : markersOf(bytes)) {
            const std::string_view body = all.substr(marker.at + 4, marker.size - 4);
            const auto byte = [&body](std::size_t i) { return int(std::uint8_t(body[i])); };
            if (marker.code == 0xE2 && body.size() > 14 && body.substr(0, 12) == mark) {
                header.profile += body.substr(14);
            } else if (marker.code >= 0xC0 && marker.code <= 0xCF && marker.code != 0xC4 && marker.code != 0xC8 && marker.code != 0xCC) {
                if (marker.code > 0xC2 || body.size() < 6 || byte(0) != 8) {
                    return std::nullopt;
                }
                header.height = byte(1) * 256 + byte(2);
                header.width = byte(3) * 256 + byte(4);
                header.components = byte(5);
            }
        }
        if (header.width <= 0 || header.height <= 0) {
            return std::nullopt;
        }
        return header;
    }

    std::string withoutExif(const std::string& bytes) {
        std::string out;
        std::size_t from = 0;
        for (const Marker& marker : markersOf(bytes)) {
            if (marker.code == 0xE1 && bytes.compare(marker.at + 4, 4, "Exif") == 0) {
                out.append(bytes, from, marker.at - from);
                from = marker.at + marker.size;
            }
        }
        return from == 0 ? bytes : out + bytes.substr(from);
    }

    Object fullNames(const Object& inlineImage) {
        static const std::pair<const char*, const char*> names[] = {{"W", "Width"}, {"H", "Height"}, {"BPC", "BitsPerComponent"}, {"CS", "ColorSpace"},
                                                                    {"D", "Decode"}, {"DP", "DecodeParms"}, {"F", "Filter"}, {"IM", "ImageMask"},
                                                                    {"I", "Interpolate"}};
        Object out = inlineImage;
        for (auto& [key, value] : out.d) {
            for (const auto& [brief, full] : names) {
                if (key == brief) {
                    key = full;
                    break;
                }
            }
        }
        return out;
    }

    bool ImageReader::samplesOf(const Object& image, std::string data, const std::string& rest, int components, Samples& out) const {
        const double width = numberOf(&file_.get(image, "Width"), 0.0), height = numberOf(&file_.get(image, "Height"), 0.0);
        if (isJpeg(rest)) {
            const std::optional<JpegHeader> header = jpegHeader(data);
            if (!header || double(header->width) * header->height > kMaxPixels) {
                return false;
            }
            out.components = header->components;
            if (header->components == 4) {
                std::vector<std::uint8_t> inks;
                if (!newui::decodeInks(data.data(), data.size(), inks, out.width, out.height)) {
                    return false;
                }
                // A codec takes the inks of a JPEG as stored the wrong way round, as Photoshop does; a PDF has its Decode for that.
                out.data.resize(inks.size());
                std::transform(inks.begin(), inks.end(), out.data.begin(), [](std::uint8_t ink) { return char(255 - ink); });
                return true;
            }
            BLImage pixels;
            BLImageData from;
            data = withoutExif(data);
            if ((header->components != 1 && header->components != 3) || !newui::decodeImage(data.data(), data.size(), pixels) ||
                pixels.get_data(&from) != BL_SUCCESS) {
                return false;
            }
            out.width = pixels.width();
            out.height = pixels.height();
            out.data.reserve(std::size_t(out.width) * std::size_t(out.height) * std::size_t(out.components));
            for (int y = 0; y < out.height; ++y) {
                const std::uint32_t* row = rowOf(from, y);
                for (int x = 0; x < out.width; ++x) {
                    for (int shift = 16; shift > 16 - 8 * out.components; shift -= 8) {
                        out.data += char((row[x] >> shift) & 255u);
                    }
                }
            }
            return true;
        }
        if (!(width >= 1.0) || !(height >= 1.0) || width * height > kMaxPixels) {
            return false;
        }
        out.width = int(width);
        out.height = int(height);
        out.components = components;
        if (isFax(rest)) {
            const Object* parms = image.find("DecodeParms");
            const Object& given = parms != nullptr ? file_.resolve(*parms) : nothing_;
            const Object& own = given.type == Object::Arr && !given.a.empty() ? file_.resolve(given.a.back()) : given;
            if (int(numberOf(&file_.get(own, "Columns"), 1728.0)) != out.width || file_.get(own, "EncodedByteAlign").n != 0.0) {
                return false;
            }
            const std::string tiff = faxAsTiff(data, out.width, out.height, numberOf(&file_.get(own, "K"), 0.0));
            const bool blackIsOne = file_.get(own, "BlackIs1").n != 0.0;
            BLImage pixels;
            BLImageData from;
            if (!newui::decodeImage(tiff.data(), tiff.size(), pixels) || pixels.width() != out.width || pixels.height() != out.height ||
                pixels.get_data(&from) != BL_SUCCESS) {
                return false;
            }
            out.bits = 1;
            const std::size_t stride = rowBytes(out.width, 1, 1);
            out.data.assign(stride * std::size_t(out.height), '\0');
            for (int y = 0; y < out.height; ++y) {
                const std::uint32_t* row = rowOf(from, y);
                for (int x = 0; x < out.width; ++x) {
                    if (((row[x] & 255u) < 128u) == blackIsOne) {
                        out.data[std::size_t(y) * stride + std::size_t(x) / 8] |= char(0x80 >> (x % 8));
                    }
                }
            }
            return true;
        }
        out.bits = file_.get(image, "ImageMask").n != 0.0 ? 1 : int(numberOf(&file_.get(image, "BitsPerComponent"), 8.0));
        if (!rest.empty() || data.empty() || components < 1 || (out.bits != 1 && out.bits != 2 && out.bits != 4 && out.bits != 8 && out.bits != 16)) {
            return false;
        }
        data.resize(rowBytes(out.width, components, out.bits) * std::size_t(out.height), '\0');   // one cut short is blank below
        out.data = std::move(data);
        return true;
    }

    std::vector<double> ImageReader::decodeOf(const Object& image, const ColorSpace& space, int bits) const {
        std::vector<double> out;
        const std::vector<Object>& given = file_.get(image, "Decode").a;
        for (std::size_t i = 0; i < std::size_t(space.components) * 2; ++i) {
            const double usual = space.kind == ColorSpace::Indexed ? (i == 0 ? 0.0 : double((1 << (std::min)(bits, 8)) - 1))
                                                                  : (i % 2 == 0 ? space.lowest(i / 2) : space.highest(i / 2));
            out.push_back(given.size() >= std::size_t(space.components) * 2 ? numberOf(&file_.resolve(given[i]), usual) : usual);
        }
        return out;
    }

    ImageReader::Mask ImageReader::maskOf(const Object& reference, bool soft) const {
        Mask mask;
        const Object& image = file_.resolve(reference);
        std::string data, rest;
        Samples samples;
        if (!file_.streamOf(reference, data, rest) || !samplesOf(image, std::move(data), rest, 1, samples) || samples.components != 1) {
            return mask;
        }
        ColorSpace gray;
        const std::vector<double> decode = decodeOf(image, gray, samples.bits);
        const double top = double((1 << (std::min)(samples.bits, 8)) - 1);
        std::array<std::uint8_t, 256> alphas{};
        for (std::size_t i = 0; i < alphas.size(); ++i) {
            const double value = decode[0] + (std::min)(double(i) / top, 1.0) * (decode[1] - decode[0]);
            alphas[i] = byteOf(soft ? value : 1.0 - value);   // a stencil hides where it says 1
        }
        mask.width = samples.width;
        mask.height = samples.height;
        mask.alpha.resize(std::size_t(samples.width) * std::size_t(samples.height));
        std::vector<std::uint8_t> row(std::size_t(samples.width));
        const std::size_t stride = rowBytes(samples.width, 1, samples.bits);
        for (int y = 0; y < samples.height; ++y) {
            unpack(samples.data, std::size_t(y), stride, samples.bits, row);
            std::transform(row.begin(), row.end(), mask.alpha.begin() + std::ptrdiff_t(y) * samples.width, [&alphas](std::uint8_t v) { return alphas[v]; });
        }
        return mask;
    }

    BLImage ImageReader::colored(const Samples& samples, const ColorSpace& space, const std::vector<double>& decode, const std::vector<Object>& hidden) {
        const std::size_t count = std::size_t(samples.components);
        const int bits = (std::min)(samples.bits, 8);
        const double top = double((1 << bits) - 1);
        std::vector<int> ranges;   // the samples a colour key hides
        if (hidden.size() >= count * 2) {
            for (const Object& each : hidden) {
                ranges.push_back(int(numberOf(&file_.resolve(each), 0.0)) >> (samples.bits - bits));
            }
        }
        BLImage image(samples.width, samples.height, ranges.empty() ? BL_FORMAT_XRGB32 : BL_FORMAT_PRGB32);
        BLImageData to;
        if (image.make_mutable(&to) != BL_SUCCESS) {
            return BLImage();
        }
        const auto value = [&](std::size_t component, std::size_t sample) {
            return decode[component * 2] + double(sample) / top * (decode[component * 2 + 1] - decode[component * 2]);
        };
        const std::size_t steps = std::size_t(1) << bits;
        std::vector<std::uint32_t> single;                    // one component: the colour of each sample
        std::vector<std::array<std::uint8_t, 256>> shares;    // RGB and CMYK: the byte of each
        if (count == 1) {
            for (std::size_t i = 0; i < steps; ++i) {
                single.push_back(packed(colors_.colorOf(space, {value(0, i)})));
            }
        } else if (space.kind == ColorSpace::Rgb || space.kind == ColorSpace::Cmyk) {
            shares.resize(count);
            for (std::size_t c = 0; c < count; ++c) {
                for (std::size_t i = 0; i < steps; ++i) {
                    shares[c][i] = byteOf(value(c, i));
                }
            }
        }
        std::unordered_map<std::string, std::uint32_t> known;   // the rest: each colour once
        std::vector<double> components(count);
        std::vector<std::uint8_t> row(std::size_t(samples.width) * count);
        const std::size_t stride = rowBytes(samples.width, samples.components, samples.bits);
        for (int y = 0; y < samples.height; ++y) {
            unpack(samples.data, std::size_t(y), stride, samples.bits, row);
            std::uint32_t* out = rowOf(to, y);
            for (std::size_t x = 0; x < std::size_t(samples.width); ++x) {
                const std::uint8_t* in = row.data() + x * count;
                if (!single.empty()) {
                    out[x] = single[in[0]];
                } else if (space.kind == ColorSpace::Rgb) {
                    out[x] = packed(shares[0][in[0]], shares[1][in[1]], shares[2][in[2]]);
                } else if (space.kind == ColorSpace::Cmyk) {
                    const std::uint32_t light = 255u - shares[3][in[3]];
                    const auto part = [&](std::size_t c) { return ((255u - shares[c][in[c]]) * light + 127u) / 255u; };
                    out[x] = packed(part(0), part(1), part(2));
                } else {
                    const auto [entry, fresh] = known.try_emplace(std::string(reinterpret_cast<const char*>(in), count), 0u);
                    if (fresh) {
                        for (std::size_t c = 0; c < count; ++c) {
                            components[c] = value(c, in[c]);
                        }
                        entry->second = packed(colors_.colorOf(space, components));
                    }
                    out[x] = entry->second;
                    if (known.size() > kMaxColors) {
                        known.clear();
                    }
                }
                bool shown = ranges.empty();
                for (std::size_t c = 0; c < count && !shown; ++c) {
                    shown = int(in[c]) < ranges[c * 2] || int(in[c]) > ranges[c * 2 + 1];
                }
                if (!shown) {
                    out[x] = 0;
                }
            }
        }
        return image;
    }

    PictureHandle ImageReader::read(const Object& image, std::string data, const std::string& rest, const Object& resources, const newui::Color& ink,
                                    const std::string& name) {
        const auto asPicture = [&name](const BLImage& pixels) {
            std::string png = encodePng(pixels);
            return png.empty() ? nullptr : pictures::add(std::move(png), name + ".png", pixels.width(), pixels.height());
        };
        if (file_.get(image, "ImageMask").n != 0.0) {
            Samples samples;
            BLImageData to;
            if (!samplesOf(image, std::move(data), rest, 1, samples) || samples.bits != 1) {
                return nullptr;
            }
            const bool paintsOne = decodeOf(image, ColorSpace(), 1)[0] >= 0.5;
            BLImage pixels(samples.width, samples.height, BL_FORMAT_PRGB32);
            if (pixels.make_mutable(&to) != BL_SUCCESS) {
                return nullptr;
            }
            std::vector<std::uint8_t> row(std::size_t(samples.width));
            const std::uint32_t color = packed(ink);
            for (int y = 0; y < samples.height; ++y) {
                unpack(samples.data, std::size_t(y), rowBytes(samples.width, 1, 1), 1, row);
                std::transform(row.begin(), row.end(), rowOf(to, y), [&](std::uint8_t bit) { return (bit != 0) == paintsOne ? color : 0u; });
            }
            return asPicture(pixels);
        }

        const std::optional<JpegHeader> jpeg = isJpeg(rest) ? jpegHeader(data) : std::nullopt;
        const Object* written = image.find("ColorSpace");
        if ((isJpeg(rest) && !jpeg) || (written == nullptr && !jpeg)) {
            return nullptr;
        }
        ColorSpace space = written != nullptr ? colors_.spaceOf(*written, resources) : ColorSpace();
        if (jpeg && (written == nullptr || space.components != jpeg->components)) {
            space = ColorSpace();
            space.components = jpeg->components;
            space.kind = jpeg->components == 4 ? ColorSpace::Cmyk : (jpeg->components == 3 ? ColorSpace::Rgb : ColorSpace::Gray);
        }

        const Object* soft = image.find("SMask");
        const Object* hard = image.find("Mask");
        const std::vector<Object>& hidden = soft == nullptr && hard != nullptr ? file_.resolve(*hard).a : nothing_.a;
        Mask mask;
        if (soft != nullptr) {
            mask = maskOf(*soft, true);
        } else if (hard != nullptr && hidden.empty()) {
            mask = maskOf(*hard, false);
        }
        const bool masked = std::any_of(mask.alpha.begin(), mask.alpha.end(), [](std::uint8_t alpha) { return alpha != 255; });

        if (jpeg && !masked && hidden.empty() && (space.kind == ColorSpace::Gray || space.kind == ColorSpace::Rgb || space.kind == ColorSpace::Cmyk)) {
            const std::vector<double> decode = decodeOf(image, space, 8);
            const double first = space.kind == ColorSpace::Cmyk ? 1.0 : 0.0;
            bool asItIs = true;
            for (std::size_t i = 0; i < decode.size(); ++i) {
                asItIs = asItIs && decode[i] == (i % 2 == 0 ? first : 1.0 - first);
            }
            if (asItIs) {
                return pictures::add(withoutExif(data), name + ".jpg", jpeg->width, jpeg->height);
            }
        }

        Samples samples;
        if (!samplesOf(image, std::move(data), rest, space.components, samples) || samples.components != space.components) {
            return nullptr;
        }
        BLImage pixels = colored(samples, space, decodeOf(image, space, samples.bits), hidden);
        if (pixels.is_empty()) {
            return nullptr;
        }
        if (!masked) {
            return asPicture(pixels);
        }

        const int width = (std::max)(pixels.width(), mask.width), height = (std::max)(pixels.height(), mask.height);
        if (double(width) * height > kMaxPixels) {
            return nullptr;
        }
        if (width != pixels.width() || height != pixels.height()) {   // the finer of the two sets the size
            BLImage larger(width, height, BL_FORMAT_PRGB32);
            BLContext ctx(larger);
            ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
            ctx.blit_image(BLRect(0.0, 0.0, width, height), pixels);
            ctx.end();
            pixels = larger;
        } else if (pixels.convert(BL_FORMAT_PRGB32) != BL_SUCCESS) {
            return nullptr;
        }
        BLImageData to;
        if (pixels.make_mutable(&to) != BL_SUCCESS) {
            return nullptr;
        }
        std::vector<double> matte;   // the colour the picture was blended with beforehand
        for (const Object& each : soft != nullptr ? file_.get(file_.resolve(*soft), "Matte").a : hidden) {
            matte.push_back(numberOf(&file_.resolve(each), 0.0));
        }
        const std::uint32_t ground = matte.empty() ? 0u : packed(colors_.colorOf(space, matte));
        for (int y = 0; y < height; ++y) {
            const std::size_t from = std::size_t(std::int64_t(y) * mask.height / height) * std::size_t(mask.width);
            std::uint32_t* row = rowOf(to, y);
            for (int x = 0; x < width; ++x) {
                const std::uint32_t alpha = mask.alpha[from + std::size_t(std::int64_t(x) * mask.width / width)];
                std::uint32_t color = row[x];
                if (!matte.empty() && alpha > 0) {
                    const auto part = [&](int shift) {
                        const int m = int((ground >> shift) & 255u), c = int((color >> shift) & 255u);
                        return std::uint32_t(std::clamp(m + (c - m) * 255 / int(alpha), 0, 255)) << shift;
                    };
                    color = part(16) | part(8) | part(0);
                }
                row[x] = timesAlpha(color, alpha);
            }
        }
        return asPicture(pixels);
    }

    std::map<int, PictureHandle> readImages(const File& file, const std::map<int, ImageSource>& images, TaskProgress& progress, float from, float to) {
        std::vector<std::pair<int, ImageSource>> order(images.begin(), images.end());
        std::vector<PictureHandle> made(order.size());
        std::atomic<std::size_t> next{0};
        std::atomic<bool> failed{false};
        const auto work = [&](bool reports) {
            ImageReader reader(file);   // each thread its own: it keeps what it has read
            for (std::size_t i = next++; i < order.size() && !progress.cancelled() && !failed; i = next++) {
                if (reports) {
                    progress.set(from + (to - from) * float(i) / float(order.size()));
                }
                try {
                    Object reference;
                    reference.type = Object::Ref;
                    reference.n = order[i].first;
                    std::string data, rest;
                    if (file.streamOf(reference, data, rest)) {
                        made[i] = reader.read(*order[i].second.image, std::move(data), rest, *order[i].second.resources, newui::Color(),
                                              "image" + std::to_string(order[i].first));
                    }
                } catch (const std::exception&) {   // out of memory
                    failed = true;
                }
            }
        };
        const std::size_t wanted = (std::min)({std::size_t((std::max)(1u, std::thread::hardware_concurrency())), std::size_t(kMaxThreads), order.size()});
        std::vector<std::thread> threads;
        for (std::size_t i = 1; i < wanted; ++i) {
            try {
                threads.emplace_back(work, false);
            } catch (const std::system_error&) {   // no more threads: the ones there are do it
                break;
            }
        }
        work(true);
        for (std::thread& thread : threads) {
            thread.join();
        }
        progress.check();
        if (failed) {
            throw std::bad_alloc();
        }
        std::map<int, PictureHandle> out;
        for (std::size_t i = 0; i < order.size(); ++i) {
            out[order[i].first] = std::move(made[i]);
        }
        return out;
    }

}
