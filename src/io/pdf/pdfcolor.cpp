#include "curvy/io/pdf/pdfcolor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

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
        const std::vector<double> range = numbersOf(file_, file_.get(f, "Range"));
        const auto clipped = [&range](double value, std::size_t output) {
            return 2 * output + 1 < range.size() ? std::clamp(value, (std::min)(range[2 * output], range[2 * output + 1]), (std::max)(range[2 * output], range[2 * output + 1])) : value;
        };
        if (type == 0) {
            const bool found = evaluateSampled(function, f, inputs, out);
            for (std::size_t i = 0; i < out.size(); ++i) {
                out[i] = clipped(out[i], i);
            }
            return found;
        }
        if (type == 4) {
            return evaluateProgram(function, f, inputs, out);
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
                out.push_back(clipped(a + k * (at(c1, i, 1.0) - a), i));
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
            if (!evaluate(functions.a[piece], {mapped}, out, depth + 1)) {
                return false;
            }
            for (std::size_t i = 0; i < out.size(); ++i) {
                out[i] = clipped(out[i], i);
            }
            return true;
        }
        return false;
    }

    // One input or two are interpolated between their samples; of more, the nearest sample is taken.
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
        double index = 0.0, stride = 1.0;
        double fractions[2] = {0.0, 0.0}, strides[2] = {0.0, 0.0};
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            const double last = (std::max)(0.0, size[i] - 1.0);
            const double d0 = at(domain, 2 * i, 0.0), d1 = at(domain, 2 * i + 1, 1.0);
            const double e0 = at(encode, 2 * i, 0.0), e1 = at(encode, 2 * i + 1, last);
            const double x = std::clamp(inputs[i], (std::min)(d0, d1), (std::max)(d0, d1));
            const double e = std::clamp(d1 == d0 ? e0 : e0 + (x - d0) / (d1 - d0) * (e1 - e0), 0.0, last);
            if (inputs.size() <= 2) {
                fractions[i] = std::floor(e) < last ? e - std::floor(e) : 0.0;
                strides[i] = stride;
            }
            index += (inputs.size() <= 2 ? std::floor(e) : std::round(e)) * stride;
            stride *= (std::max)(1.0, size[i]);
        }
        if (data.empty() || !std::isfinite(index)) {
            return false;
        }
        for (std::size_t k = 0; k < outputs; ++k) {
            const auto along = [&](double from) {
                const double value = sample(from, k);
                return fractions[0] > 0.0 ? value + fractions[0] * (sample(from + strides[0], k) - value) : value;
            };
            double value = along(index);
            if (fractions[1] > 0.0) {
                value += fractions[1] * (along(index + strides[1]) - value);
            }
            const double low = at(decode, 2 * k, range[2 * k]), high = at(decode, 2 * k + 1, range[2 * k + 1]);
            out.push_back(low + value * (high - low));
        }
        return true;
    }

    namespace {

        using Calc = ColorReader::Calc;

        const std::map<std::string, Calc>& calcNames() {
            static const std::map<std::string, Calc> names = {
                {"abs", Calc::Abs}, {"add", Calc::Add}, {"and", Calc::And}, {"atan", Calc::Atan}, {"bitshift", Calc::Bitshift}, {"ceiling", Calc::Ceiling}, {"copy", Calc::Copy},
                {"cos", Calc::Cos}, {"cvi", Calc::Cvi}, {"cvr", Calc::Cvr}, {"div", Calc::Div}, {"dup", Calc::Dup}, {"eq", Calc::Eq}, {"exch", Calc::Exch}, {"exp", Calc::Exp},
                {"false", Calc::False}, {"floor", Calc::Floor}, {"ge", Calc::Ge}, {"gt", Calc::Gt}, {"idiv", Calc::Idiv}, {"if", Calc::If}, {"ifelse", Calc::Ifelse},
                {"index", Calc::Index}, {"le", Calc::Le}, {"ln", Calc::Ln}, {"log", Calc::Log}, {"lt", Calc::Lt}, {"mod", Calc::Mod}, {"mul", Calc::Mul}, {"ne", Calc::Ne},
                {"neg", Calc::Neg}, {"not", Calc::Not}, {"or", Calc::Or}, {"pop", Calc::Pop}, {"roll", Calc::Roll}, {"round", Calc::Round}, {"sin", Calc::Sin},
                {"sqrt", Calc::Sqrt}, {"sub", Calc::Sub}, {"true", Calc::True}, {"truncate", Calc::Truncate}, {"xor", Calc::Xor}};
            return names;
        }

        constexpr std::size_t kMaxStack = 100;
        constexpr double kDegrees = 3.14159265358979323846 / 180.0;

    }

    // From after a "{" to past its "}".
    bool ColorReader::parseProgram(const std::string& text, std::size_t& at, Program& out, int depth) {
        if (depth > 32) {
            return false;
        }
        while (at < text.size()) {
            const char c = text[at];
            if (isSpace(c)) {
                ++at;
            } else if (c == '%') {
                while (at < text.size() && text[at] != '\n' && text[at] != '\r') {
                    ++at;
                }
            } else if (c == '}') {
                ++at;
                return true;
            } else if (c == '{') {
                Step step;
                step.kind = Step::Block;
                if (!parseProgram(text, ++at, step.block, depth + 1)) {
                    return false;
                }
                out.push_back(std::move(step));
            } else {
                const std::size_t from = at;
                while (at < text.size() && !isSpace(text[at]) && text[at] != '{' && text[at] != '}' && text[at] != '%') {
                    ++at;
                }
                const std::string word = text.substr(from, at - from);
                Step step;
                if (const auto known = calcNames().find(word); known != calcNames().end()) {
                    step.kind = Step::Operator;
                    step.operation = int(known->second);
                } else {
                    char* end = nullptr;
                    step.value = std::strtod(word.c_str(), &end);
                    if (end != word.c_str() + word.size() || !std::isfinite(step.value)) {
                        return false;
                    }
                }
                out.push_back(std::move(step));
            }
        }
        return false;
    }

    // True and false are 1 and 0 on the stack.
    bool ColorReader::runProgram(const Program& program, std::vector<double>& stack) {
        const auto pop = [&stack]() {
            const double value = stack.back();
            stack.pop_back();
            return value;
        };
        for (std::size_t i = 0; i < program.size(); ++i) {
            const Step& step = program[i];
            if (stack.size() > kMaxStack) {
                return false;
            }
            if (step.kind == Step::Number) {
                stack.push_back(step.value);
                continue;
            }
            if (step.kind == Step::Block) {
                continue;   // the if or ifelse after it runs it
            }
            const Calc calc = Calc(step.operation);
            if (calc == Calc::True || calc == Calc::False) {
                stack.push_back(calc == Calc::True ? 1.0 : 0.0);
                continue;
            }
            if (stack.empty()) {
                return false;
            }
            if (calc == Calc::If || calc == Calc::Ifelse) {
                const std::size_t blocks = calc == Calc::If ? 1 : 2;
                if (i < blocks || program[i - 1].kind != Step::Block || program[i - blocks].kind != Step::Block) {
                    return false;
                }
                const bool yes = pop() != 0.0;
                if ((yes || calc == Calc::Ifelse) && !runProgram(program[yes ? i - blocks : i - 1].block, stack)) {
                    return false;
                }
                continue;
            }
            const double b = pop();
            bool alone = true;
            switch (calc) {
                case Calc::Abs: stack.push_back(std::fabs(b)); break;
                case Calc::Ceiling: stack.push_back(std::ceil(b)); break;
                case Calc::Cos: stack.push_back(std::cos(b * kDegrees)); break;
                case Calc::Cvi:
                case Calc::Truncate: stack.push_back(std::trunc(b)); break;
                case Calc::Cvr: stack.push_back(b); break;
                case Calc::Dup: stack.insert(stack.end(), {b, b}); break;
                case Calc::Floor: stack.push_back(std::floor(b)); break;
                case Calc::Ln: stack.push_back(std::log((std::max)(b, 1e-300))); break;
                case Calc::Log: stack.push_back(std::log10((std::max)(b, 1e-300))); break;
                case Calc::Neg: stack.push_back(-b); break;
                case Calc::Not: stack.push_back(b == 0.0 ? 1.0 : 0.0); break;
                case Calc::Pop: break;
                case Calc::Round: stack.push_back(std::floor(b + 0.5)); break;
                case Calc::Sin: stack.push_back(std::sin(b * kDegrees)); break;
                case Calc::Sqrt: stack.push_back(std::sqrt((std::max)(b, 0.0))); break;
                case Calc::Copy: {
                    const std::size_t count = b >= 0.0 && b <= double(stack.size()) ? std::size_t(b) : kMaxStack + 1;
                    if (count > kMaxStack) {
                        return false;
                    }
                    const std::vector<double> copied(stack.end() - std::ptrdiff_t(count), stack.end());
                    stack.insert(stack.end(), copied.begin(), copied.end());
                    break;
                }
                case Calc::Index:
                    if (!(b >= 0.0) || !(b < double(stack.size()))) {
                        return false;
                    }
                    stack.push_back(double(stack[stack.size() - 1 - std::size_t(b)]));
                    break;
                default: alone = false; break;
            }
            if (alone) {
                continue;
            }
            if (stack.empty()) {
                return false;
            }
            const double a = pop();
            const auto whole = [](double value) { return std::int64_t(std::clamp(value, -2147483648.0, 2147483647.0)); };
            switch (calc) {
                case Calc::Add: stack.push_back(a + b); break;
                case Calc::Sub: stack.push_back(a - b); break;
                case Calc::Mul: stack.push_back(a * b); break;
                case Calc::Div: stack.push_back(b != 0.0 ? a / b : 0.0); break;
                case Calc::Idiv: stack.push_back(whole(b) != 0 ? double(whole(a) / whole(b)) : 0.0); break;
                case Calc::Mod: stack.push_back(whole(b) != 0 ? double(whole(a) % whole(b)) : 0.0); break;
                case Calc::Exp: {
                    const double power = std::pow(a, b);
                    stack.push_back(std::isfinite(power) ? power : 0.0);
                    break;
                }
                case Calc::Atan: {
                    const double angle = std::atan2(a, b) / kDegrees;
                    stack.push_back(angle < 0.0 ? angle + 360.0 : angle);
                    break;
                }
                case Calc::Exch: stack.insert(stack.end(), {b, a}); break;
                case Calc::Eq: stack.push_back(a == b ? 1.0 : 0.0); break;
                case Calc::Ne: stack.push_back(a != b ? 1.0 : 0.0); break;
                case Calc::Gt: stack.push_back(a > b ? 1.0 : 0.0); break;
                case Calc::Ge: stack.push_back(a >= b ? 1.0 : 0.0); break;
                case Calc::Lt: stack.push_back(a < b ? 1.0 : 0.0); break;
                case Calc::Le: stack.push_back(a <= b ? 1.0 : 0.0); break;
                case Calc::And: stack.push_back(double(whole(a) & whole(b))); break;
                case Calc::Or: stack.push_back(double(whole(a) | whole(b))); break;
                case Calc::Xor: stack.push_back(double(whole(a) ^ whole(b))); break;
                case Calc::Bitshift: {
                    const double moved = std::floor(std::ldexp(double(whole(a)), int(std::clamp(b, -32.0, 32.0))));
                    stack.push_back(double(whole(moved)));
                    break;
                }
                case Calc::Roll: {
                    const double count = a, by = b;
                    if (!(count >= 0.0) || !(count <= double(stack.size()))) {
                        return false;
                    }
                    if (const std::int64_t n = std::int64_t(count); n > 0) {
                        const std::int64_t turn = ((whole(by) % n) + n) % n;
                        std::rotate(stack.end() - n, stack.end() - turn, stack.end());
                    }
                    break;
                }
                default: return false;
            }
        }
        return true;
    }

    const ColorReader::Program* ColorReader::programOf(const Object& function) {
        if (function.type != Object::Ref) {
            return nullptr;
        }
        const auto [found, fresh] = programs_.try_emplace(int(function.n));
        if (fresh) {
            std::string text, rest;
            std::size_t at = 0;
            if (file_.streamOf(function, text, rest) && rest.empty() && (at = text.find('{')) != std::string::npos && !parseProgram(text, ++at, found->second, 0)) {
                found->second.clear();
            }
        }
        return found->second.empty() ? nullptr : &found->second;
    }

    bool ColorReader::evaluateProgram(const Object& function, const Object& dict, const std::vector<double>& inputs, std::vector<double>& out) {
        const Program* const program = programOf(function);
        const std::vector<double> domain = numbersOf(file_, file_.get(dict, "Domain")), range = numbersOf(file_, file_.get(dict, "Range"));
        std::vector<double> stack;
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            const double low = at(domain, 2 * i, 0.0), high = at(domain, 2 * i + 1, 1.0);
            stack.push_back(std::clamp(inputs[i], (std::min)(low, high), (std::max)(low, high)));
        }
        const std::size_t outputs = range.size() / 2;
        if (program == nullptr || outputs == 0 || !runProgram(*program, stack) || stack.size() < outputs) {
            return false;
        }
        for (std::size_t i = 0; i < outputs; ++i) {
            const double value = stack[stack.size() - outputs + i], low = range[2 * i], high = range[2 * i + 1];
            out.push_back(std::isfinite(value) ? std::clamp(value, (std::min)(low, high), (std::max)(low, high)) : low);
        }
        return true;
    }

}
