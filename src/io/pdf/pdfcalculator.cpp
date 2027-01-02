#include "curvy/io/pdf/pdfcalculator.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>

namespace curvy::pdf {

    namespace {

        using jitnodes::ExprNode;
        using jitnodes::Op;

        constexpr std::size_t kMostText = 100000;
        constexpr int kMostStack = 90;   // PDF has room for 100

        // PDF numbers have no exponent.
        std::string numberText(float value) {
            if (!std::isfinite(value)) {
                value = std::isnan(value) ? 0.0f : value > 0.0f ? 1e30f : -1e30f;
            }
            char buffer[200];
            return std::string(buffer, std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed).ptr);
        }

        bool truth(const std::vector<ExprNode>& nodes, int index) {
            const ExprNode& node = nodes[std::size_t(index)];
            switch (node.op) {
                case Op::lt: case Op::gt: case Op::le: case Op::ge: case Op::eq: case Op::logicalAnd: case Op::logicalOr: case Op::logicalNot:
                    return true;
                case Op::select:
                    return truth(nodes, node.b) && truth(nodes, node.c);
                default:
                    return false;
            }
        }

        // The lines of a program, each statement with what comes before it: for finding the one that is to blame.
        std::vector<std::pair<std::size_t, std::string>> prefixesOf(const std::string& program) {
            std::vector<std::pair<std::size_t, std::string>> out;
            bool quoted = false, comment = false;
            std::size_t start = 0;
            for (std::size_t i = 0; i < program.size(); ++i) {
                const char c = program[i];
                if (comment) {
                    comment = c != '\n';
                } else if (c == '"') {
                    quoted = !quoted;
                } else if (!quoted && c == '#') {
                    comment = true;
                } else if (!quoted && c == ';') {
                    while (start < i && (std::isspace(static_cast<unsigned char>(program[start])) != 0)) {
                        ++start;
                    }
                    out.emplace_back(std::size_t(std::count(program.begin(), program.begin() + std::ptrdiff_t(start), '\n')) + 1, program.substr(0, i + 1));
                    start = i + 1;
                }
            }
            return out;
        }

    }

    // Values used more than once are worked out first and stay on the stack below the rest, where `index` reads them.
    class Calculator::Writer {
    public:
        Writer(const FunctionPaint& function, const Gradient& paint) : function_(function), paint_(paint), nodes_(function.spec().graph.nodes()), params_(function.paramsOf(paint)) {}

        // `outputs` are nodes, or constants where the program leaves what it started with.
        std::string write(const std::vector<std::pair<int, float>>& outputs) {
            text_ = "{ ";
            depth_ = 2;
            slots_.assign(nodes_.size(), -1);
            uses_.assign(nodes_.size(), 0);
            for (const auto& [node, constant] : outputs) {
                if (node >= 0) {
                    count(node);
                }
            }
            for (std::size_t i = 0; i < nodes_.size(); ++i) {
                const Op op = nodes_[i].op;
                if (uses_[i] > 1 && op != Op::constant && op != Op::param && op != Op::load) {
                    work(int(i));
                    slots_[i] = depth_ - 1;
                }
            }
            const int below = depth_;
            for (const auto& [node, constant] : outputs) {
                if (node < 0) {
                    push(numberText(constant));
                } else if (truth(nodes_, node)) {
                    give(node, true);
                    text_ += "{ 1 } { 0 } ifelse ";
                } else {
                    give(node, false);
                }
            }
            text_ += std::to_string(below + int(outputs.size())) + " " + std::to_string(outputs.size()) + " roll ";
            for (int i = 0; i < below; ++i) {
                text_ += "pop ";
            }
            return text_ + "}";
        }

        // The value of a node no place changes.
        std::optional<float> constantOf(int index) const {
            const ExprNode& node = nodes_[std::size_t(index)];
            if (node.op == Op::constant) {
                return node.value;
            }
            if (node.op == Op::param) {
                return params_[std::size_t(node.index)];
            }
            if (const std::string* name = node.op == Op::load ? &function_.spec().channels[std::size_t(node.index)] : nullptr; name != nullptr && *name != "x" && *name != "y") {
                return FunctionPaint::inputOf(paint_, *name);
            }
            return std::nullopt;
        }

    private:
        void count(int index) {
            if (uses_[std::size_t(index)]++ > 0) {
                return;
            }
            const ExprNode& node = nodes_[std::size_t(index)];
            for (const int next : {node.a, node.b, node.c}) {
                if (next >= 0) {
                    count(next);
                }
            }
        }

        void push(const std::string& what) {
            text_ += what + " ";
            if (++depth_ > kMostStack || text_.size() > kMostText) {
                throw std::runtime_error("makes it too long for a PDF function");
            }
        }

        void give(int index, bool asTruth) {
            const bool is = truth(nodes_, index);
            if (is && !asTruth) {
                throw std::runtime_error("uses a comparison as a number");
            }
            if (const int slot = slots_[std::size_t(index)]; slot >= 0) {
                const int away = depth_ - 1 - slot;
                push(away == 0 ? std::string("dup") : std::to_string(away) + " index");
            } else {
                work(index);
            }
            if (!is && asTruth) {
                text_ += "0 ne ";
            }
        }

        // What is undefined in PDF gets the value, or nearly, that the compiled program gives.
        void work(int index) {
            const ExprNode& node = nodes_[std::size_t(index)];
            if (const std::optional<float> constant = constantOf(index)) {
                push(numberText(*constant));
                return;
            }
            const auto one = [&](const char* text) {
                give(node.a, false);
                text_ += std::string(text) + " ";
            };
            const auto two = [&](const char* text, bool truths = false) {
                give(node.a, truths);
                give(node.b, truths);
                text_ += std::string(text) + " ";
                --depth_;
            };
            switch (node.op) {
                case Op::load: {
                    const int away = depth_ - 1 - (function_.spec().channels[std::size_t(node.index)] == "x" ? 0 : 1);
                    push(away == 0 ? std::string("dup") : std::to_string(away) + " index");
                    break;
                }
                case Op::add: two("add"); break;
                case Op::sub: two("sub"); break;
                case Op::mul: two("mul"); break;
                case Op::div: {
                    const std::optional<float> by = constantOf(node.b);
                    two(by && *by != 0.0f ? "div" : "dup 0 eq { pop 1000000000 mul } { div } ifelse");
                    break;
                }
                case Op::min: two("2 copy lt { pop } { exch pop } ifelse"); break;
                case Op::max: two("2 copy gt { pop } { exch pop } ifelse"); break;
                case Op::neg: one("neg"); break;
                case Op::abs: one("abs"); break;
                case Op::sqrt: one("dup 0 lt { pop 0 } { sqrt } ifelse"); break;
                case Op::lt: two("lt"); break;
                case Op::gt: two("gt"); break;
                case Op::le: two("le"); break;
                case Op::ge: two("ge"); break;
                case Op::eq: two("eq"); break;
                case Op::logicalAnd: two("and", true); break;
                case Op::logicalOr: two("or", true); break;
                case Op::logicalNot:
                    give(node.a, true);
                    text_ += "not ";
                    break;
                case Op::select: {
                    const bool truths = truth(nodes_, index);
                    give(node.a, true);
                    --depth_;
                    text_ += "{ ";
                    give(node.b, truths);
                    --depth_;
                    text_ += "} { ";
                    give(node.c, truths);
                    text_ += "} ifelse ";
                    break;
                }
                case Op::sin: one("57.29577951 mul sin"); break;
                case Op::cos: one("57.29577951 mul cos"); break;
                case Op::exp: one("dup 88 gt { pop 88 } if 2.718281828 exch exp"); break;
                case Op::log: one("dup 0 le { pop -1000000000 } { ln } ifelse"); break;
                case Op::pow: two("1 index 0 le { pop 0 lt { 1000000000 } { 0 } ifelse } { exp } ifelse"); break;
                case Op::floor: one("floor"); break;
                case Op::ceil: one("ceiling"); break;
                case Op::atan: one("1 atan dup 180 gt { 360 sub } if 0.01745329252 mul"); break;
                case Op::gather:
                    give(node.a, false);
                    table(std::size_t(node.index), 0, jitnodes::WrangleParam::rampSamples);
                    break;
                default: throw std::runtime_error("uses what PDF has not");
            }
        }

        // A ramp's table: the number on the stack is halved down to the entry it asks for, runs of the same entry taken together.
        void table(std::size_t base, int from, int to) {
            const auto first = params_.begin() + std::ptrdiff_t(base) + from, last = params_.begin() + std::ptrdiff_t(base) + to;
            if (std::all_of(first, last, [value = *first](float one) { return one == value; })) {
                text_ += "pop " + numberText(*first) + " ";
                return;
            }
            if (text_.size() > kMostText) {
                throw std::runtime_error("makes it too long for a PDF function");
            }
            const int middle = (from + to) / 2;
            text_ += "dup " + std::to_string(middle) + " lt { ";
            table(base, from, middle);
            text_ += "} { ";
            table(base, middle, to);
            text_ += "} ifelse ";
        }

        const FunctionPaint& function_;
        const Gradient& paint_;
        const std::vector<ExprNode>& nodes_;
        std::vector<float> params_;
        std::vector<int> slots_, uses_;
        std::string text_;
        int depth_ = 0;
    };

    Calculator::Calculator(const Gradient& paint, float intensity) {
        std::string program = paint.function;
        if (intensity != 0.0f) {   // as ArtworkPainter::brightened
            const std::string times = numberText(std::exp2(intensity));
            for (const std::string channel : {"Cd.x", "Cd.y", "Cd.z"}) {
                const std::string c = "max(" + channel + ", 0)";
                program += "\n_l = (" + c + " <= 0.04045 ? " + c + " / 12.92 : pow((" + c + " + 0.055) / 1.055, 2.4)) * " + times + ";\n" + channel +
                           " = _l <= 0.0031308 ? _l * 12.92 : 1.055 * pow(_l, 0.4166666667) - 0.055;";
            }
        }
        const std::shared_ptr<const FunctionPaint> function = FunctionPaint::of(program);
        if (function->problem()) {
            problem_ = "line " + std::to_string(function->problem()->line) + ": " + function->problem()->message;
            return;
        }
        std::vector<std::pair<int, float>> outputs;
        for (const char* name : {"Cd.x", "Cd.y", "Cd.z", "alpha"}) {
            outputs.emplace_back(-1, FunctionPaint::inputOf(paint, name));
            for (const auto& [channel, node] : function->spec().stores) {
                if (function->spec().channels[std::size_t(channel)] == name) {
                    outputs.back().first = node;
                }
            }
        }
        Writer writer(*function, paint);
        try {
            colors_ = writer.write({outputs[0], outputs[1], outputs[2]});
            alphas_ = writer.write({outputs[3]});
        } catch (const std::runtime_error& error) {
            problem_ = error.what();
            return;
        }
        const std::optional<float> constant = outputs[3].first < 0 ? outputs[3].second : writer.constantOf(outputs[3].first);
        if (constant) {
            alpha_ = std::isfinite(*constant) ? std::clamp(double(*constant), 0.0, 1.0) : 0.0;
        }
    }

    std::string Calculator::noteOf(const std::string& program) {
        Gradient paint;
        paint.kind = Gradient::Kind::Function;
        paint.function = program;
        if (const std::optional<SyntaxProblem>& problem = FunctionPaint::of(program)->problem()) {
            return "Paints with the plain colour: line " + std::to_string(problem->line) + ": " + problem->message;
        }
        const Calculator whole(paint, 0.0f);
        if (whole.problem().empty()) {
            return "";
        }
        std::string from = "the program ";
        for (const auto& [number, prefix] : prefixesOf(program)) {
            const FunctionPaint part(prefix);
            if (part.problem()) {
                continue;
            }
            std::vector<std::pair<int, float>> set;
            for (const auto& [channel, node] : part.spec().stores) {
                set.emplace_back(node, 0.0f);
            }
            set.resize((std::min)(set.size(), std::size_t(20)));
            try {
                Writer(part, paint).write(set);
            } catch (const std::runtime_error&) {
                from = "line " + std::to_string(number) + " ";
                break;
            }
        }
        return "Exports to PDF as a picture: " + from + whole.problem();
    }

}
