#include "curvy/io/pdf/pdfcolor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace curvy::pdf {

    namespace {

        float unit(double value) {
            return float(std::clamp(value, 0.0, 1.0));
        }

        double at(const std::vector<double>& values, std::size_t index, double fallback) {
            return index < values.size() ? values[index] : fallback;
        }

        ColorSpace deviceSpace(int components) {
            ColorSpace space;
            space.kind = components == 4 ? ColorSpace::Cmyk : (components == 3 ? ColorSpace::Rgb : ColorSpace::Gray);
            space.components = components == 4 ? 4 : (components == 3 ? 3 : 1);
            return space;
        }

        std::vector<double> numbersOf(const File& file, const Object& array) {
            std::vector<double> out;
            for (const Object& item : array.a) {
                out.push_back(numberOf(&file.resolve(item), 0.0));
            }
            return out;
        }

    }

    ColorSpace ColorReader::spaceOf(const Object& written, const Object& resources, int depth) const {
        const Object& object = file_.resolve(written);
        if (depth > 6) {
            return ColorSpace();
        }
        if (object.type == Object::Name) {
            if (object.s == "DeviceGray" || object.s == "G" || object.s == "CalGray") {
                return deviceSpace(1);
            }
            if (object.s == "DeviceRGB" || object.s == "RGB" || object.s == "CalRGB") {
                return deviceSpace(3);
            }
            if (object.s == "DeviceCMYK" || object.s == "CMYK") {
                return deviceSpace(4);
            }
            if (object.s == "Pattern") {
                ColorSpace space;
                space.kind = ColorSpace::Pattern;
                space.components = 0;
                return space;
            }
            const Object& named = file_.get(file_.get(resources, "ColorSpace"), object.s);
            return named.type != Object::Null ? spaceOf(named, resources, depth + 1) : ColorSpace();
        }
        if (object.a.empty()) {
            return ColorSpace();
        }
        const std::string& family = file_.resolve(object.a[0]).s;
        if (family == "ICCBased" && object.a.size() > 1) {
            return deviceSpace(int(numberOf(&file_.get(file_.resolve(object.a[1]), "N"), 3.0)));
        }
        if (family == "Lab") {
            ColorSpace space;
            space.kind = ColorSpace::Lab;
            space.components = 3;
            const std::vector<double> range = object.a.size() > 1 ? numbersOf(file_, file_.get(file_.resolve(object.a[1]), "Range")) : std::vector<double>();
            for (std::size_t i = 0; i < 2 && range.size() >= 4; ++i) {
                space.low[i] = range[2 * i];
                space.high[i] = range[2 * i + 1];
            }
            return space;
        }
        if ((family == "Separation" || family == "DeviceN") && object.a.size() > 3) {
            ColorSpace space;
            space.kind = ColorSpace::Tint;
            space.components = family == "DeviceN" ? int(file_.resolve(object.a[1]).a.size()) : 1;
            space.base = std::make_shared<ColorSpace>(spaceOf(object.a[2], resources, depth + 1));
            space.tint = &object.a[3];
            return space;
        }
        if (family == "Indexed" || family == "I") {
            ColorSpace space;
            space.kind = ColorSpace::Indexed;
            if (object.a.size() > 3) {
                std::string rest;
                space.base = std::make_shared<ColorSpace>(spaceOf(object.a[1], resources, depth + 1));
                if (!file_.streamOf(object.a[3], space.table, rest) || !rest.empty()) {
                    space.table = file_.resolve(object.a[3]).s;
                }
            }
            return space;
        }
        return spaceOf(object.a[0], resources, depth + 1);
    }

    newui::Color ColorReader::colorOf(const ColorSpace& space, const std::vector<double>& v) {
        switch (space.kind) {
            case ColorSpace::Rgb:
                return newui::Color(unit(at(v, 0, 0.0)), unit(at(v, 1, 0.0)), unit(at(v, 2, 0.0)), 1.0f);
            case ColorSpace::Cmyk:
                return newui::Color::fromCMYK(unit(at(v, 0, 0.0)), unit(at(v, 1, 0.0)), unit(at(v, 2, 0.0)), unit(at(v, 3, 0.0)));
            case ColorSpace::Lab: {
                const newui::Color color = newui::Color::fromLab(float(at(v, 0, 0.0)), float(at(v, 1, 0.0)), float(at(v, 2, 0.0)));
                return newui::Color(unit(color.r), unit(color.g), unit(color.b), 1.0f);
            }
            case ColorSpace::Tint: {
                std::vector<double> inks;
                if (space.tint != nullptr && space.base != nullptr && space.base->kind != ColorSpace::Tint && evaluate(*space.tint, v, inks, 0)) {
                    return colorOf(*space.base, inks);
                }
                double ink = 0.0;   // a function curvy cannot evaluate: as much gray as there is ink
                for (const double value : v) {
                    ink = (std::max)(ink, value);
                }
                return newui::Color(unit(1.0 - ink), unit(1.0 - ink), unit(1.0 - ink), 1.0f);
            }
            case ColorSpace::Indexed: {
                if (space.base == nullptr || space.base->kind == ColorSpace::Indexed || space.base->components < 1) {
                    return newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
                }
                const std::size_t count = std::size_t(space.base->components);
                const std::size_t first = std::size_t(std::clamp(at(v, 0, 0.0), 0.0, 65535.0)) * count;
                std::vector<double> components;
                for (std::size_t i = 0; i < count; ++i) {
                    const double share = first + i < space.table.size() ? double(std::uint8_t(space.table[first + i])) / 255.0 : 0.0;
                    components.push_back(space.base->lowest(i) + share * (space.base->highest(i) - space.base->lowest(i)));
                }
                return colorOf(*space.base, components);
            }
            default:
                return newui::Color(unit(at(v, 0, 0.0)), unit(at(v, 0, 0.0)), unit(at(v, 0, 0.0)), 1.0f);
        }
    }

    bool ColorReader::evaluate(const Object& function, const std::vector<double>& inputs, std::vector<double>& out, int depth) {
        const Object& f = file_.resolve(function);
        if (depth > 8 || inputs.empty()) {
            return false;
        }
        if (f.type == Object::Arr) {
            for (const Object& each : f.a) {
                std::vector<double> one;
                if (!evaluate(each, inputs, one, depth + 1) || one.empty()) {
                    return false;
                }
                out.push_back(one[0]);
            }
            return !out.empty();
        }
        const int type = int(numberOf(&file_.get(f, "FunctionType"), -1.0));
        if (type == 0) {
            return evaluateSampled(function, f, inputs, out);
        }
        const std::vector<double> domain = numbersOf(file_, file_.get(f, "Domain"));
        const double d0 = at(domain, 0, 0.0), d1 = at(domain, 1, 1.0);
        const double x = std::clamp(inputs[0], (std::min)(d0, d1), (std::max)(d0, d1));
        if (type == 2) {
            const std::vector<double> c0 = numbersOf(file_, file_.get(f, "C0"));
            const std::vector<double> c1 = numbersOf(file_, file_.get(f, "C1"));
            const double exponent = numberOf(&file_.get(f, "N"), 1.0);
            const double k = exponent == 1.0 ? x : std::pow((std::max)(0.0, x), exponent);
            const std::size_t count = (std::max)({c0.size(), c1.size(), std::size_t(1)});
            for (std::size_t i = 0; i < count; ++i) {
                const double a = at(c0, i, 0.0);
                out.push_back(a + k * (at(c1, i, 1.0) - a));
            }
            return true;
        }
        if (type == 3) {
            const Object& functions = file_.get(f, "Functions");
            if (functions.a.empty()) {
                return false;
            }
            const std::vector<double> bounds = numbersOf(file_, file_.get(f, "Bounds"));
            const std::vector<double> encode = numbersOf(file_, file_.get(f, "Encode"));
            std::size_t piece = 0;
            while (piece < bounds.size() && piece + 1 < functions.a.size() && x >= bounds[piece]) {
                ++piece;
            }
            const double low = piece == 0 ? d0 : bounds[piece - 1];
            const double high = at(bounds, piece, d1);
            const double e0 = at(encode, 2 * piece, 0.0), e1 = at(encode, 2 * piece + 1, 1.0);
            const double mapped = high - low <= 1e-12 ? e0 : e0 + (x - low) / (high - low) * (e1 - e0);
            return evaluate(functions.a[piece], {mapped}, out, depth + 1);
        }
        return false;
    }

    // One input is interpolated between its samples; of several, the nearest sample is taken.
    bool ColorReader::evaluateSampled(const Object& function, const Object& dict, const std::vector<double>& inputs, std::vector<double>& out) {
        const std::vector<double> domain = numbersOf(file_, file_.get(dict, "Domain"));
        const std::vector<double> range = numbersOf(file_, file_.get(dict, "Range"));
        const std::vector<double> size = numbersOf(file_, file_.get(dict, "Size"));
        const std::vector<double> encode = numbersOf(file_, file_.get(dict, "Encode"));
        const std::vector<double> decode = numbersOf(file_, file_.get(dict, "Decode"));
        const int bits = int(numberOf(&file_.get(dict, "BitsPerSample"), 8.0));
        const std::size_t outputs = range.size() / 2;
        if (function.type != Object::Ref || outputs == 0 || size.size() < inputs.size() || bits < 1 || bits > 32) {
            return false;
        }
        const int number = int(function.n);
        auto found = samples_.find(number);
        if (found == samples_.end()) {
            std::string data, rest;
            if (!file_.streamOf(function, data, rest) || !rest.empty()) {
                data.clear();
            }
            found = samples_.emplace(number, std::move(data)).first;
        }
        const std::string& data = found->second;
        const double top = std::ldexp(1.0, bits) - 1.0;
        const auto sample = [&](double index, std::size_t output) {
            const double first = (index * double(outputs) + double(output)) * bits;
            if (first + bits > double(data.size()) * 8.0) {
                return 0.0;
            }
            std::uint64_t value = 0;
            const std::size_t start = std::size_t(first);
            for (std::size_t bit = start; bit < start + std::size_t(bits); ++bit) {
                value = (value << 1) | ((std::uint8_t(data[bit / 8]) >> (7 - bit % 8)) & 1u);
            }
            return double(value) / top;
        };
        double index = 0.0, stride = 1.0, fraction = 0.0;
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            const double last = (std::max)(0.0, size[i] - 1.0);
            const double d0 = at(domain, 2 * i, 0.0), d1 = at(domain, 2 * i + 1, 1.0);
            const double e0 = at(encode, 2 * i, 0.0), e1 = at(encode, 2 * i + 1, last);
            const double x = std::clamp(inputs[i], (std::min)(d0, d1), (std::max)(d0, d1));
            const double e = std::clamp(d1 == d0 ? e0 : e0 + (x - d0) / (d1 - d0) * (e1 - e0), 0.0, last);
            if (inputs.size() == 1) {
                index = std::floor(e);
                fraction = index < last ? e - index : 0.0;
            } else {
                index += std::round(e) * stride;
                stride *= (std::max)(1.0, size[i]);
            }
        }
        if (data.empty() || !std::isfinite(index)) {
            return false;
        }
        for (std::size_t k = 0; k < outputs; ++k) {
            double value = sample(index, k);
            if (fraction > 0.0) {
                value += fraction * (sample(index + 1.0, k) - value);
            }
            const double low = at(decode, 2 * k, range[2 * k]), high = at(decode, 2 * k + 1, range[2 * k + 1]);
            out.push_back(low + value * (high - low));
        }
        return true;
    }

    std::optional<newui::Color> ColorReader::averageOf(const Object& shading, const Object& resources) {
        const int type = int(numberOf(&file_.get(shading, "ShadingType"), 0.0));
        const Object* function = shading.find("Function");
        const Object* written = shading.find("ColorSpace");
        if ((type != 2 && type != 3) || function == nullptr || written == nullptr) {
            return std::nullopt;
        }
        const ColorSpace space = spaceOf(*written, resources);
        const std::vector<double> domain = numbersOf(file_, file_.get(shading, "Domain"));
        const double t0 = at(domain, 0, 0.0), t1 = at(domain, 1, 1.0);
        constexpr int steps = 32;
        double r = 0.0, g = 0.0, b = 0.0;
        for (int i = 0; i < steps; ++i) {
            std::vector<double> components;
            if (!evaluate(*function, {t0 + (t1 - t0) * (i + 0.5) / steps}, components, 0)) {
                return std::nullopt;
            }
            const newui::Color color = colorOf(space, components);
            r += color.r;
            g += color.g;
            b += color.b;
        }
        return newui::Color(float(r / steps), float(g / steps), float(b / steps), 1.0f);
    }

}
