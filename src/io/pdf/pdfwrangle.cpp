#include "curvy/io/pdf/pdfwrangle.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <stdexcept>

namespace curvy::pdf {

    namespace {

        constexpr std::size_t kMostNodes = 4000, kMostTable = 256, kMostRamps = 48;
        constexpr double kDegrees = 3.14159265358979323846 / 180.0;
        const char* const kTrue = "true";

        std::string numberText(double value) {
            char buffer[64];
            return std::string(buffer, std::to_chars(buffer, buffer + sizeof(buffer), float(value)).ptr);
        }

        std::vector<double> numbersOf(const File& file, const Object& array) {
            std::vector<double> out;
            for (const Object& item : array.a) {
                out.push_back(numberOf(&file.resolve(item), 0.0));
            }
            return out;
        }
        double at(const std::vector<double>& values, std::size_t index, double fallback) {
            return index < values.size() ? values[index] : fallback;
        }

        std::runtime_error unsayable(const char* why) { return std::runtime_error(why); }

        const std::map<std::string, std::pair<const char*, int>>& infix() {
            static const std::map<std::string, std::pair<const char*, int>> all = {{"||", {" || ", 2}}, {"&&", {" && ", 3}}, {"<", {" < ", 4}}, {">", {" > ", 4}}, {"<=", {" <= ", 4}},
                                                                                   {">=", {" >= ", 4}}, {"==", {" == ", 4}}, {"!=", {" != ", 4}}, {"+", {" + ", 5}}, {"-", {" - ", 5}},
                                                                                   {"*", {" * ", 6}}, {"/", {" / ", 6}}, {"%", {" % ", 6}}};
            return all;
        }

        std::optional<double> worked(const std::string& what, const std::vector<double>& v) {
            const double a = v.empty() ? 0.0 : v[0], b = v.size() > 1 ? v[1] : 0.0;
            if (what == "+") { return a + b; }
            if (what == "-") { return a - b; }
            if (what == "*") { return a * b; }
            if (what == "/") { return b != 0.0 ? a / b : 0.0; }
            if (what == "%") { return b != 0.0 ? std::fmod(a, b) : 0.0; }
            if (what == "neg") { return -a; }
            if (what == "abs") { return std::fabs(a); }
            if (what == "floor") { return std::floor(a); }
            if (what == "ceil") { return std::ceil(a); }
            if (what == "sqrt") { return std::sqrt((std::max)(a, 0.0)); }
            if (what == "sin") { return std::sin(a); }
            if (what == "cos") { return std::cos(a); }
            if (what == "log") { return std::log((std::max)(a, 1e-300)); }
            if (what == "atan2") { return std::atan2(a, b); }
            if (what == "max") { return (std::max)(a, b); }
            if (what == "min") { return (std::min)(a, b); }
            if (what == "pow") { return std::isfinite(std::pow(a, b)) ? std::pow(a, b) : 0.0; }
            if (what == "clamp") { return std::clamp(a, b, (std::max)(b, v[2])); }
            return std::nullopt;
        }

        std::optional<bool> compared(const std::string& what, double a, double b) {
            if (what == "<") { return a < b; }
            if (what == ">") { return a > b; }
            if (what == "<=") { return a <= b; }
            if (what == ">=") { return a >= b; }
            if (what == "==") { return a == b; }
            if (what == "!=") { return a != b; }
            return std::nullopt;
        }

    }

    WrangleBuilder::Value WrangleBuilder::number(double value) {
        const std::string key = "number " + numberText(value);
        const auto [found, fresh] = known_.try_emplace(key, Value(nodes_.size()));
        if (fresh) {
            nodes_.push_back({"number", {}, value});
        }
        return found->second;
    }

    bool WrangleBuilder::isTruth(Value v) const {
        const Node& node = nodes_[std::size_t(v)];
        const auto operation = infix().find(node.what);
        return node.what == kTrue || node.what == "!" || (operation != infix().end() && operation->second.second <= 4) || (node.what == "?" && isTruth(node.of[1]) && isTruth(node.of[2]));
    }

    WrangleBuilder::Value WrangleBuilder::valueOf(Value v) {
        if (isTruth(v)) {
            throw unsayable("a truth used as a number");
        }
        return v;
    }
    WrangleBuilder::Value WrangleBuilder::truthOf(Value v) {
        if (!isTruth(v)) {
            throw unsayable("a number used as a truth");
        }
        return v;
    }

    WrangleBuilder::Value WrangleBuilder::make(const std::string& what, std::vector<Value> of) {
        const auto constant = [this](Value v) { return isNumber(v); };
        if (!of.empty() && std::all_of(of.begin(), of.end(), constant)) {
            std::vector<double> values;
            for (const Value v : of) {
                values.push_back(at(v));
            }
            if (const std::optional<double> value = worked(what, values)) {
                return number(*value);
            }
            if (values.size() == 2) {
                if (const std::optional<bool> is = compared(what, values[0], values[1])) {
                    return *is ? make(kTrue, {}) : make("!", {make(kTrue, {})});
                }
            }
        }
        const auto is = [&](std::size_t i, double value) { return isNumber(of[i]) && at(of[i]) == value; };
        const auto always = [this](Value v) { return nodes_[std::size_t(v)].what == kTrue; };
        const auto never = [&](Value v) { return nodes_[std::size_t(v)].what == "!" && always(nodes_[std::size_t(v)].of[0]); };
        if (what == "+" || what == "*") {
            if (isNumber(of[0])) {
                std::swap(of[0], of[1]);
            }
            const Node& first = nodes_[std::size_t(of[0])];
            if (isNumber(of[1]) && first.what == what && isNumber(first.of[1])) {
                const double joined = what == "+" ? at(first.of[1]) + at(of[1]) : at(first.of[1]) * at(of[1]);
                const Value inner = first.of[0];
                return make(what, {inner, number(joined)});
            }
            if (is(1, what == "+" ? 0.0 : 1.0)) {
                return of[0];
            }
            if (what == "*" && is(1, 0.0)) {
                return of[1];
            }
            if (what == "+" && isNumber(of[1]) && at(of[1]) < 0.0) {
                return make("-", {of[0], number(-at(of[1]))});
            }
        } else if (what == "-" && is(1, 0.0)) {
            return of[0];
        } else if (what == "-" && isNumber(of[1]) && at(of[1]) < 0.0) {
            return make("+", {of[0], number(-at(of[1]))});
        } else if (what == "/" && isNumber(of[1]) && at(of[1]) != 0.0) {
            return make("*", {of[0], number(1.0 / at(of[1]))});
        } else if (what == "?") {
            if (always(of[0]) || of[1] == of[2]) {
                return of[1];
            }
            if (never(of[0])) {
                return of[2];
            }
        } else if (what == "!" && nodes_[std::size_t(of[0])].what == "!") {
            return nodes_[std::size_t(of[0])].of[0];
        } else if (what == "&&" || what == "||") {
            for (std::size_t i = 0; i < 2; ++i) {
                if (always(of[i])) {
                    return what == "&&" ? of[1 - i] : of[i];
                }
                if (never(of[i])) {
                    return what == "&&" ? of[i] : of[1 - i];
                }
            }
        } else if (what == "pow") {
            if (is(1, 1.0)) {
                return of[0];
            }
            if (is(1, 0.5)) {
                return make("sqrt", {of[0]});
            }
            for (const double power : {2.0, 3.0, 4.0}) {   // also of what is below 0
                if (is(1, power)) {
                    Value product = of[0];
                    for (int i = 1; i < int(power); ++i) {
                        product = make("*", {product, of[0]});
                    }
                    return product;
                }
            }
        } else if (what == "clamp" && nodes_[std::size_t(of[0])].what == "clamp" && nodes_[std::size_t(of[0])].of[1] == of[1] && nodes_[std::size_t(of[0])].of[2] == of[2]) {
            return of[0];
        }
        std::string key = what;
        for (const Value v : of) {
            key += " " + std::to_string(v);
        }
        const auto [found, fresh] = known_.try_emplace(key, Value(nodes_.size()));
        if (fresh) {
            if (nodes_.size() >= kMostNodes) {
                throw unsayable("too long");
            }
            nodes_.push_back({what, std::move(of), 0.0});
        }
        return found->second;
    }

    std::array<WrangleBuilder::Value, 2> WrangleBuilder::moved(const BLMatrix2D& m) {
        const auto line = [this](double a, double b, double plus) {
            return make("+", {make("+", {make("*", {x(), number(a)}), make("*", {y(), number(b)})}), number(plus)});
        };
        return {line(m.m00, m.m10, m.m20), line(m.m01, m.m11, m.m21)};
    }

    WrangleBuilder::Value WrangleBuilder::inside(Value v, double low, double high) {
        return make("clamp", {valueOf(v), number((std::min)(low, high)), number((std::max)(low, high))});
    }

    std::vector<WrangleBuilder::Value> WrangleBuilder::call(const Object& function, const std::vector<Value>& inputs, int depth) {
        const Object& f = file_.resolve(function);
        if (depth > 8 || inputs.empty()) {
            throw unsayable("functions in functions");
        }
        std::vector<Value> out;
        if (f.type == Object::Arr) {
            for (const Object& each : f.a) {
                out.push_back(call(each, inputs, depth + 1).at(0));
            }
            return out;
        }
        const int type = int(numberOf(&file_.get(f, "FunctionType"), -1.0));
        const std::vector<double> domain = numbersOf(file_, file_.get(f, "Domain")), range = numbersOf(file_, file_.get(f, "Range"));
        std::vector<Value> in;
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            in.push_back(inside(inputs[i], pdf::at(domain, 2 * i, 0.0), pdf::at(domain, 2 * i + 1, 1.0)));
        }
        if (type == 0) {
            out = sampled(function, f, in);
        } else if (type == 2) {
            const std::vector<double> c0 = numbersOf(file_, file_.get(f, "C0")), c1 = numbersOf(file_, file_.get(f, "C1"));
            const Value base = pdf::at(domain, 0, 0.0) < 0.0 ? make("max", {in[0], number(0.0)}) : in[0];
            const Value power = make("pow", {base, number(numberOf(&file_.get(f, "N"), 1.0))});
            for (std::size_t i = 0; i < (std::max)({c0.size(), c1.size(), std::size_t(1)}); ++i) {
                const double from = pdf::at(c0, i, 0.0);
                out.push_back(make("+", {make("*", {power, number(pdf::at(c1, i, 1.0) - from)}), number(from)}));
            }
        } else if (type == 3) {
            const std::vector<Object>& functions = file_.get(f, "Functions").a;
            const std::vector<double> bounds = numbersOf(file_, file_.get(f, "Bounds")), encode = numbersOf(file_, file_.get(f, "Encode"));
            if (functions.empty() || bounds.size() + 1 < functions.size()) {
                throw unsayable("no functions to stitch");
            }
            for (std::size_t k = functions.size(); k-- > 0;) {
                const double low = k == 0 ? pdf::at(domain, 0, 0.0) : bounds[k - 1], high = k + 1 < functions.size() ? bounds[k] : pdf::at(domain, 1, 1.0);
                const double e0 = pdf::at(encode, 2 * k, 0.0), e1 = pdf::at(encode, 2 * k + 1, 1.0), rise = high - low <= 1e-12 ? 0.0 : (e1 - e0) / (high - low);
                const std::vector<Value> piece = call(functions[k], {make("+", {make("*", {in[0], number(rise)}), number(e0 - low * rise)})}, depth + 1);
                if (out.empty()) {
                    out = piece;
                    continue;
                }
                for (std::size_t i = 0; i < (std::min)(out.size(), piece.size()); ++i) {
                    out[i] = make("?", {make("<", {in[0], number(high)}), piece[i], out[i]});
                }
            }
        } else if (type == 4) {
            const ColorReader::Program* program = colors_.programOf(function);
            if (program == nullptr || range.size() < 2) {
                throw unsayable("no program");
            }
            run(*program, in);
            if (in.size() < range.size() / 2) {
                throw unsayable("too few results");
            }
            out.assign(in.end() - std::ptrdiff_t(range.size() / 2), in.end());
        } else {
            throw unsayable("no function");
        }
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = 2 * i + 1 < range.size() ? inside(out[i], range[2 * i], range[2 * i + 1]) : valueOf(out[i]);
        }
        return out;
    }

    // A ramp is looked up in a table of 256 places: one that says all of them has exactly these values at 0, 1, 2 ...
    WrangleBuilder::Value WrangleBuilder::rampOf(const std::vector<double>& values) {
        std::string text;
        for (std::size_t i = 0; i < kMostTable; ++i) {
            const auto same = [&](std::size_t k) { return values[(std::min)(k, values.size() - 1)]; };
            const bool straight = i > 0 && i + 1 < kMostTable && same(i - 1) == same(i) && same(i + 1) == same(i);
            if (!straight) {
                text += (text.empty() ? "" : ", ") + std::to_string(i) + " " + numberText(same(i));
            }
        }
        const auto found = std::find(ramps_.begin(), ramps_.end(), text);
        if (found == ramps_.end() && ramps_.size() >= kMostRamps) {
            throw unsayable("too many samples");
        }
        const Value index = Value(found - ramps_.begin());
        if (found == ramps_.end()) {
            ramps_.push_back(text);
        }
        return index;
    }

    // Of one input a ramp, of two a table, its rows one after the other in ramps; three or more are not for a paint.
    std::vector<WrangleBuilder::Value> WrangleBuilder::sampled(const Object& function, const Object& dict, const std::vector<Value>& inputs) {
        const std::vector<double> domain = numbersOf(file_, file_.get(dict, "Domain")), size = numbersOf(file_, file_.get(dict, "Size"));
        const std::vector<double> encode = numbersOf(file_, file_.get(dict, "Encode"));
        if (inputs.size() > 2 || size.size() < inputs.size()) {
            throw unsayable("samples of many inputs");
        }
        std::size_t counts[2] = {1, 1};
        std::vector<Value> places;
        const auto inputAt = [&](std::size_t i, std::size_t k) {
            const double low = pdf::at(domain, 2 * i, 0.0), high = pdf::at(domain, 2 * i + 1, 1.0);
            return counts[i] < 2 ? low : low + (high - low) * double(k) / double(counts[i] - 1);
        };
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            const double last = size[i] - 1.0, e0 = pdf::at(encode, 2 * i, 0.0), e1 = pdf::at(encode, 2 * i + 1, last);
            const bool whole = (e0 == 0.0 && e1 == last) || (e0 == last && e1 == 0.0);
            if (!(size[i] >= 1.0) || (!whole && inputs.size() > 1)) {
                throw unsayable("samples in parts");
            }
            counts[i] = whole && size[i] <= double(kMostTable) ? std::size_t(size[i]) : kMostTable;
            const double low = pdf::at(domain, 2 * i, 0.0), high = pdf::at(domain, 2 * i + 1, 1.0), by = high - low > 1e-12 ? double(counts[i] - 1) / (high - low) : 0.0;
            places.push_back(make("*", {make("-", {inputs[i], number(low)}), number(by)}));
        }
        const std::size_t rows = (std::min)(kMostTable / counts[0], counts[1]);   // in one ramp
        if (inputs.size() == 2 && size[0] * size[1] > double(kMostTable * kMostRamps)) {
            throw unsayable("too many samples");
        }
        std::vector<std::vector<double>> looked;   // by place, the outputs
        for (std::size_t j = 0; j < counts[1]; ++j) {
            for (std::size_t i = 0; i < counts[0]; ++i) {
                std::vector<double> in = {inputAt(0, i)};
                if (inputs.size() == 2) {
                    in.push_back(inputAt(1, j));
                }
                looked.emplace_back();
                if (!colors_.evaluateSampled(function, dict, in, looked.back()) || looked.back().empty()) {
                    throw unsayable("no samples");
                }
            }
        }
        std::vector<Value> out;
        for (std::size_t k = 0; k < looked.front().size(); ++k) {
            std::vector<Value> ramps;
            for (std::size_t first = 0; first < counts[1]; first += rows) {
                std::vector<double> values;
                for (std::size_t i = first * counts[0]; i < (std::min)((first + rows) * counts[0], looked.size()); ++i) {
                    values.push_back(looked[i][k]);
                }
                ramps.push_back(rampOf(values));
            }
            const auto read = [&](Value row) {
                Value value = make("ramp " + std::to_string(ramps.back()), {make("+", {make("*", {make("-", {row, number(double((ramps.size() - 1) * rows))}), number(double(counts[0]))}), places[0]})});
                for (std::size_t r = ramps.size() - 1; r-- > 0;) {
                    const Value own = make("+", {make("*", {make("-", {row, number(double(r * rows))}), number(double(counts[0]))}), places[0]});
                    value = make("?", {make("<", {row, number(double((r + 1) * rows))}), make("ramp " + std::to_string(ramps[r]), {own}), value});
                }
                return value;
            };
            if (counts[1] == 1) {
                out.push_back(make("ramp " + std::to_string(ramps.front()), {places[0]}));
                continue;
            }
            const Value row = make("min", {make("floor", {places[1]}), number(double(counts[1] - 2))});
            const Value above = read(row), below = read(make("+", {row, number(1.0)}));
            out.push_back(make("lerp", {above, below, make("-", {places[1], row})}));
        }
        return out;
    }

    void WrangleBuilder::run(const ColorReader::Program& program, std::vector<Value>& stack) {
        using Calc = ColorReader::Calc;
        using Step = ColorReader::Step;
        const auto pop = [&stack]() {
            if (stack.empty()) {
                throw unsayable("an empty stack");
            }
            const Value v = stack.back();
            stack.pop_back();
            return v;
        };
        const auto whole = [&]() {
            const Value v = pop();
            if (!isNumber(v) || std::fabs(at(v)) > 1000.0) {
                throw unsayable("a count that is not written");
            }
            return std::int64_t(at(v));
        };
        const auto cut = [&](Value v) { return make("?", {make("<", {v, number(0.0)}), make("ceil", {v}), make("floor", {v})}); };
        static const std::map<Calc, const char*> two = {{Calc::Add, "+"}, {Calc::Sub, "-"}, {Calc::Mul, "*"}, {Calc::Div, "/"}, {Calc::Exp, "pow"}, {Calc::Eq, "=="},
                                                        {Calc::Ne, "!="}, {Calc::Gt, ">"}, {Calc::Ge, ">="}, {Calc::Lt, "<"}, {Calc::Le, "<="}};
        static const std::map<Calc, const char*> one = {{Calc::Abs, "abs"}, {Calc::Ceiling, "ceil"}, {Calc::Floor, "floor"}, {Calc::Sqrt, "sqrt"}, {Calc::Ln, "log"}, {Calc::Neg, "neg"}};
        for (std::size_t i = 0; i < program.size(); ++i) {
            const Step& step = program[i];
            if (step.kind == Step::Block) {
                continue;
            }
            if (step.kind == Step::Number) {
                stack.push_back(number(step.value));
                continue;
            }
            const Calc calc = Calc(step.operation);
            if (const auto found = two.find(calc); found != two.end()) {
                const Value b = valueOf(pop()), a = valueOf(pop());
                stack.push_back(make(found->second, {a, b}));
                continue;
            }
            if (const auto found = one.find(calc); found != one.end()) {
                stack.push_back(make(found->second, {valueOf(pop())}));
                continue;
            }
            switch (calc) {
                case Calc::True: stack.push_back(make(kTrue, {})); break;
                case Calc::False: stack.push_back(make("!", {make(kTrue, {})})); break;
                case Calc::If:
                case Calc::Ifelse: {
                    const std::size_t blocks = calc == Calc::If ? 1 : 2;
                    if (i < blocks || program[i - 1].kind != Step::Block || program[i - blocks].kind != Step::Block) {
                        throw unsayable("an if without its block");
                    }
                    const Value yes = truthOf(pop());
                    std::vector<Value> then = stack, otherwise = stack;
                    run(program[i - blocks].block, then);
                    if (blocks == 2) {
                        run(program[i - 1].block, otherwise);
                    }
                    if (then.size() != otherwise.size()) {
                        throw unsayable("an if that leaves more or less");
                    }
                    for (std::size_t k = 0; k < then.size(); ++k) {
                        if (then[k] != otherwise[k] && isTruth(then[k]) != isTruth(otherwise[k])) {
                            throw unsayable("an if that leaves a truth or a number");
                        }
                        then[k] = make("?", {yes, then[k], otherwise[k]});
                    }
                    stack = std::move(then);
                    break;
                }
                case Calc::Cos: stack.push_back(make("cos", {make("*", {valueOf(pop()), number(kDegrees)})})); break;
                case Calc::Sin: stack.push_back(make("sin", {make("*", {valueOf(pop()), number(kDegrees)})})); break;
                case Calc::Log: stack.push_back(make("*", {make("log", {valueOf(pop())}), number(0.43429448190325182765)})); break;
                case Calc::Cvi:
                case Calc::Truncate: stack.push_back(cut(valueOf(pop()))); break;
                case Calc::Cvr: break;
                case Calc::Round: stack.push_back(make("floor", {make("+", {valueOf(pop()), number(0.5)})})); break;
                case Calc::Idiv: {
                    const Value b = valueOf(pop()), a = valueOf(pop());
                    stack.push_back(cut(make("/", {a, b})));
                    break;
                }
                case Calc::Mod: {
                    const Value b = cut(valueOf(pop())), a = cut(valueOf(pop()));
                    stack.push_back(make("%", {a, b}));
                    break;
                }
                case Calc::Atan: {
                    const Value b = valueOf(pop()), a = valueOf(pop());
                    const Value angle = make("*", {make("atan2", {a, b}), number(1.0 / kDegrees)});
                    stack.push_back(make("?", {make("<", {angle, number(0.0)}), make("+", {angle, number(360.0)}), angle}));
                    break;
                }
                case Calc::Not: stack.push_back(make("!", {truthOf(pop())})); break;
                case Calc::And:
                case Calc::Or:
                case Calc::Xor: {
                    const Value b = truthOf(pop()), a = truthOf(pop());
                    stack.push_back(calc == Calc::And  ? make("&&", {a, b})
                                    : calc == Calc::Or ? make("||", {a, b})
                                                       : make("||", {make("&&", {a, make("!", {b})}), make("&&", {make("!", {a}), b})}));
                    break;
                }
                case Calc::Pop: pop(); break;
                case Calc::Dup: {
                    const Value v = pop();
                    stack.insert(stack.end(), {v, v});
                    break;
                }
                case Calc::Exch: {
                    const Value b = pop(), a = pop();
                    stack.insert(stack.end(), {b, a});
                    break;
                }
                case Calc::Copy: {
                    const std::int64_t count = whole();
                    if (count < 0 || std::size_t(count) > stack.size()) {
                        throw unsayable("a copy of too many");
                    }
                    const std::vector<Value> copied(stack.end() - std::ptrdiff_t(count), stack.end());
                    stack.insert(stack.end(), copied.begin(), copied.end());
                    break;
                }
                case Calc::Index: {
                    const std::int64_t away = whole();
                    if (away < 0 || std::size_t(away) >= stack.size()) {
                        throw unsayable("an index past the stack");
                    }
                    stack.push_back(Value(stack[stack.size() - 1 - std::size_t(away)]));
                    break;
                }
                case Calc::Roll: {
                    const std::int64_t by = whole(), count = whole();
                    if (count < 0 || std::size_t(count) > stack.size()) {
                        throw unsayable("a roll of too many");
                    }
                    if (count > 0) {
                        std::rotate(stack.end() - count, stack.end() - ((by % count) + count) % count, stack.end());
                    }
                    break;
                }
                default: throw unsayable("an operator on bits");
            }
        }
    }

    WrangleBuilder::Color WrangleBuilder::colorOf(const ColorSpace& space, const std::vector<Value>& components) {
        const auto part = [&](std::size_t i) { return inside(i < components.size() ? components[i] : number(0.0), 0.0, 1.0); };
        switch (space.kind) {
            case ColorSpace::Gray: return {part(0), part(0), part(0)};
            case ColorSpace::Rgb: return {part(0), part(1), part(2)};
            case ColorSpace::Cmyk: {   // as newui::Color::fromCMYK
                const Value light = make("-", {number(1.0), part(3)});
                const auto channel = [&](std::size_t i) { return make("*", {make("-", {number(1.0), part(i)}), light}); };
                return {channel(0), channel(1), channel(2)};
            }
            case ColorSpace::Tint:
                if (space.tint != nullptr && space.base != nullptr && space.base->kind != ColorSpace::Tint) {
                    return colorOf(*space.base, call(*space.tint, components));
                }
                break;
            default: break;
        }
        throw unsayable("a colour space without a formula here");
    }

    WrangleBuilder::Printed WrangleBuilder::print(Value v, const std::map<Value, std::string>& names) const {
        if (const auto named = names.find(v); named != names.end()) {
            return {named->second, 9};
        }
        const Node& node = nodes_[std::size_t(v)];
        const auto part = [&](std::size_t i, int least) {
            const Printed printed = print(node.of[i], names);
            return printed.strength < least ? "(" + printed.text + ")" : printed.text;
        };
        if (node.what == "number") {
            return {numberText(node.value), node.value < 0.0 ? 7 : 9};
        }
        if (node.what == kTrue) {
            return {"(1 == 1)", 9};
        }
        if (const auto found = infix().find(node.what); found != infix().end()) {
            const int strength = found->second.second;
            return {part(0, strength == 4 ? 5 : strength) + found->second.first + part(1, strength + 1), strength};
        }
        if (node.what == "?") {
            return {part(0, 2) + " ? " + part(1, 2) + " : " + part(2, 1), 1};
        }
        if (node.what == "neg" || node.what == "!") {
            return {(node.what == "neg" ? "-" : "!") + part(0, 8), 7};
        }
        if (node.of.empty()) {
            return {node.what, 9};
        }
        std::string text = node.what.compare(0, 5, "ramp ") == 0 ? "table" + node.what.substr(5) : node.what;
        for (std::size_t i = 0; i < node.of.size(); ++i) {
            text += (i == 0 ? "(" : ", ") + part(i, 0);
        }
        return {text + ")", 9};
    }

    std::string WrangleBuilder::program(const Color& color, Value alpha) const {
        std::vector<int> uses(nodes_.size(), 0);
        const std::function<void(Value)> count = [&](Value v) {
            if (uses[std::size_t(v)]++ == 0) {
                for (const Value next : nodes_[std::size_t(v)].of) {
                    count(next);
                }
            }
        };
        for (const Value v : {color[0], color[1], color[2], alpha}) {
            count(v);
        }
        std::string text;
        for (std::size_t i = 0; i < ramps_.size(); ++i) {
            text += "| table" + std::to_string(i) + " = ramp(\"" + ramps_[i] + "\") |\n";
        }
        std::map<Value, std::string> names;
        for (std::size_t i = 0; i < nodes_.size(); ++i) {   // what one uses comes before it
            if (uses[i] > 1 && !nodes_[i].of.empty()) {
                const std::string name = "_" + std::to_string(names.size() + 1);
                text += "_v" + name.substr(1) + " = " + print(Value(i), names).text + ";\n";
                names.emplace(Value(i), "_v" + name.substr(1));
            }
        }
        const char* const channels[] = {"Cd.x", "Cd.y", "Cd.z"};
        for (std::size_t i = 0; i < 3; ++i) {
            text += std::string(channels[i]) + " = " + print(color[i], names).text + ";\n";
        }
        if (!(isNumber(alpha) && at(alpha) == 1.0)) {
            text += "alpha = " + print(alpha, names).text + ";\n";
        }
        return text;
    }

}
