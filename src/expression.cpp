#include "sr/expression.hpp"

#include <algorithm>
#ifdef SR_HAVE_LIBMVEC
#include <immintrin.h>
#endif
#include <cstdint>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace sr {
namespace {

double finite(double value) {
    if (!std::isfinite(value)) throw std::domain_error("Expression or loss produced a nonfinite value");
    return value;
}

void require_name(const std::string& name) {
    if (name.empty()) throw std::invalid_argument("Function or variable name cannot be empty");
}

template<class Map, class Function>
void add(Map& map, std::string name, Function function) {
    require_name(name);
    if (!function) throw std::invalid_argument("Cannot register an empty function");
    if (!map.emplace(std::move(name), std::move(function)).second) {
        throw std::invalid_argument("Function name is already registered");
    }
}

template<class Map>
const auto& lookup(const Map& map, const std::string& name) {
    const auto entry = map.find(name);
    if (entry == map.end()) throw std::invalid_argument("Unknown function: " + name);
    return entry->second;
}

double evaluate_tree(const Expression& expression, const FunctionRegistry& functions,
                     std::span<const std::string> names, std::span<const double> values) {
    switch (expression.kind()) {
    case Expression::Kind::constant:
        return expression.value();
    case Expression::Kind::variable: {
        const auto found = std::find(names.begin(), names.end(), expression.name());
        if (found == names.end()) throw std::invalid_argument("Unknown variable: " + expression.name());
        return values[static_cast<std::size_t>(found - names.begin())];
    }
    case Expression::Kind::unary:
        return finite(functions.unary(expression.name())(
            evaluate_tree(expression.children()[0], functions, names, values)));
    case Expression::Kind::binary: {
        const double left = evaluate_tree(expression.children()[0], functions, names, values);
        const double right = evaluate_tree(expression.children()[1], functions, names, values);
        return finite(functions.binary(expression.name())(left, right));
    }
    }
    throw std::logic_error("Unknown expression kind");
}

void collect_constants(const Expression& expression, std::vector<double>& output) {
    if (expression.kind() == Expression::Kind::constant) output.push_back(expression.value());
    for (const auto& child : expression.children()) collect_constants(child, output);
}

void require_index(const Expression& expression, std::size_t index) {
    if (index >= expression.size()) throw std::out_of_range("Expression node index out of range");
}

void append_tree(std::ostream& output, const Expression& expression, const std::string& prefix,
                 bool root, bool last) {
    if (!root) output << prefix << (last ? "`-- " : "|-- ");
    switch (expression.kind()) {
    case Expression::Kind::constant:
        output << "constant: " << expression.to_string();
        break;
    case Expression::Kind::variable:
        output << "variable: " << expression.name();
        break;
    case Expression::Kind::unary:
        output << "unary: " << expression.name();
        break;
    case Expression::Kind::binary:
        output << "binary: " << expression.name();
        break;
    }
    output << '\n';
    const auto child_prefix = root ? std::string{} : prefix + (last ? "    " : "|   ");
    const auto& children = expression.children();
    for (std::size_t i = 0; i < children.size(); ++i) {
        append_tree(output, children[i], child_prefix, false, i + 1 == children.size());
    }
}

} // namespace

// Built-in names cannot be registered twice, so a built-in name always means this function; the
// column-wise Evaluator relies on that and runs the same arithmetic as plain loops.
FunctionRegistry::FunctionRegistry() {
    add_binary(name(Operator::add), [](double a, double b) { return a + b; });
    add_binary(name(Operator::subtract), [](double a, double b) { return a - b; });
    add_binary(name(Operator::multiply), [](double a, double b) { return a * b; });
    add_binary(name(Operator::divide), [](double a, double b) {
        if (b == 0) throw std::domain_error("Division by zero");
        return a / b;
    });
    // Power is defined only where the real result exists; see README for the exact domain.
    add_binary(name(Operator::power), [](double base, double exponent) {
        if (base == 0 && exponent < 0) throw std::domain_error("Zero raised to a negative power");
        if (base < 0 && std::trunc(exponent) != exponent) {
            throw std::domain_error("Negative base raised to a non-integer power");
        }
        return std::pow(base, exponent);
    });
    add_unary(name(Operator::sin), [](double x) { return std::sin(x); });
    add_unary(name(Operator::cos), [](double x) { return std::cos(x); });
    add_unary(name(Operator::square), [](double x) { return x * x; });
    // exp overflow, sqrt of a negative number and log of a nonpositive one give nonfinite
    // results, which evaluation reports as domain_error (like PySR's NaN -> infinite loss).
    add_unary(name(Operator::exp), [](double x) { return std::exp(x); });
    add_unary(name(Operator::sqrt), [](double x) { return std::sqrt(x); });
    add_unary(name(Operator::log), [](double x) { return std::log(x); });
    add_loss(name(Loss::mse), [](double prediction, double target) {
        const double difference = prediction - target;
        return difference * difference;
    });
    add_loss(name(Loss::mae), [](double prediction, double target) { return std::abs(prediction - target); });
}

void FunctionRegistry::add_unary(std::string name, UnaryFunction function) {
    add(unary_, std::move(name), std::move(function));
}
void FunctionRegistry::add_binary(std::string name, BinaryFunction function) {
    add(binary_, std::move(name), std::move(function));
}
void FunctionRegistry::add_loss(std::string name, LossFunction function) {
    add(losses_, std::move(name), std::move(function));
}
const UnaryFunction& FunctionRegistry::unary(const std::string& name) const { return lookup(unary_, name); }
const BinaryFunction& FunctionRegistry::binary(const std::string& name) const { return lookup(binary_, name); }
const LossFunction& FunctionRegistry::loss(const std::string& name) const { return lookup(losses_, name); }

Expression::Expression(Kind kind, double value, std::string name, std::vector<Expression> children)
    : kind_(kind), value_(value), name_(std::move(name)), children_(std::move(children)) {}

Expression Expression::constant(double value) { return {Kind::constant, finite(value), {}, {}}; }
Expression Expression::variable(std::string name) {
    require_name(name);
    return {Kind::variable, 0, std::move(name), {}};
}
Expression Expression::unary(std::string name, Expression child) {
    require_name(name);
    return {Kind::unary, 0, std::move(name), {std::move(child)}};
}
Expression Expression::binary(std::string name, Expression left, Expression right) {
    require_name(name);
    return {Kind::binary, 0, std::move(name), {std::move(left), std::move(right)}};
}

Expression Expression::unary(Operator op, Expression child) {
    if (arity(op) != Arity::unary) throw std::invalid_argument(sr::name(op) + " is not a unary operator");
    return unary(sr::name(op), std::move(child));
}
Expression Expression::binary(Operator op, Expression left, Expression right) {
    if (arity(op) != Arity::binary) throw std::invalid_argument(sr::name(op) + " is not a binary operator");
    return binary(sr::name(op), std::move(left), std::move(right));
}

std::size_t Expression::size() const {
    std::size_t count = 1;
    for (const auto& child : children_) count += child.size();
    return count;
}
std::size_t Expression::depth() const {
    std::size_t child_depth = 0;
    for (const auto& child : children_) child_depth = std::max(child_depth, child.depth());
    return 1 + child_depth;
}
const Expression& Expression::subtree(std::size_t index) const {
    require_index(*this, index);
    const Expression* node = this;
    while (index != 0) {
        --index;  // step from the current node into its first child
        for (const auto& child : node->children_) {
            const std::size_t child_size = child.size();
            if (index < child_size) {
                node = &child;
                break;
            }
            index -= child_size;
        }
    }
    return *node;
}

Expression Expression::replaced(std::size_t index, Expression replacement) const {
    require_index(*this, index);
    if (index == 0) return replacement;
    Expression copy = *this;
    std::size_t offset = 1;
    for (auto& child : copy.children_) {
        const std::size_t child_size = child.size();
        if (index < offset + child_size) {
            child = child.replaced(index - offset, std::move(replacement));
            return copy;
        }
        offset += child_size;
    }
    throw std::logic_error("Preorder index was not found");
}

std::vector<double> Expression::constants() const {
    std::vector<double> output;
    collect_constants(*this, output);
    return output;
}

Expression Expression::with_constants(std::span<const double> values) const {
    std::size_t next = 0;
    auto rebuild = [&](const auto& self, const Expression& node) -> Expression {
        if (node.kind_ == Kind::constant) {
            if (next == values.size()) throw std::invalid_argument("Too few constants for expression");
            return constant(values[next++]);
        }
        Expression copy = node;
        for (auto& child : copy.children_) child = self(self, child);
        return copy;
    };
    Expression result = rebuild(rebuild, *this);
    if (next != values.size()) throw std::invalid_argument("Too many constants for expression");
    return result;
}

std::string Expression::to_string() const {
    if (kind_ == Kind::constant) {
        std::ostringstream output;
        output.imbue(std::locale::classic());
        output << std::setprecision(17) << value_;
        return output.str();
    }
    if (kind_ == Kind::variable) return name_;
    if (kind_ == Kind::unary) return name_ + "(" + children_[0].to_string() + ")";
    return name_ + "(" + children_[0].to_string() + ", " + children_[1].to_string() + ")";
}

bool operator==(const Expression& a, const Expression& b) {
    if (a.kind_ != b.kind_ || a.name_ != b.name_ || a.children_.size() != b.children_.size()) return false;
    if (a.kind_ == Expression::Kind::constant && !(a.value_ == b.value_)) return false;
    for (std::size_t i = 0; i < a.children_.size(); ++i) {
        if (a.children_[i] != b.children_[i]) return false;
    }
    return true;
}

std::string Expression::to_tree() const {
    std::ostringstream output;
    append_tree(output, *this, {}, true, true);
    return output.str();
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    Expression parse() {
        Expression result = expression();
        skip_space();
        if (position_ != text_.size()) fail("unexpected text after the expression");
        return result;
    }

private:
    static bool delimiter(char c) {
        return c == '(' || c == ')' || c == ',' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }

    [[noreturn]] void fail(const std::string& message) const {
        throw std::invalid_argument("Cannot parse expression at position " + std::to_string(position_) + ": " +
                                    message);
    }
    void skip_space() {
        while (position_ < text_.size() && delimiter(text_[position_]) && text_[position_] != '(' &&
               text_[position_] != ')' && text_[position_] != ',') {
            ++position_;
        }
    }
    bool next_is(char c) {
        skip_space();
        return position_ < text_.size() && text_[position_] == c;
    }
    void expect(char c) {
        if (!next_is(c)) fail(std::string("expected '") + c + "'");
        ++position_;
    }

    Expression expression() {
        skip_space();
        const std::size_t start = position_;
        while (position_ < text_.size() && !delimiter(text_[position_])) ++position_;
        const std::string token(text_.substr(start, position_ - start));
        if (token.empty()) fail("expected a constant, variable or operator");
        if (next_is('(')) {
            ++position_;
            std::vector<Expression> arguments{expression()};
            while (next_is(',')) {
                ++position_;
                arguments.push_back(expression());
            }
            expect(')');
            if (arguments.size() == 1) return Expression::unary(token, std::move(arguments[0]));
            if (arguments.size() == 2) {
                return Expression::binary(token, std::move(arguments[0]), std::move(arguments[1]));
            }
            fail("operator " + token + " must have one or two arguments");
        }
        const bool signed_number = (token[0] == '-' || token[0] == '+') && token.size() > 1 &&
                                   (digit(token[1]) || token[1] == '.');
        if (digit(token[0]) || token[0] == '.' || signed_number) {
            std::istringstream input(token);
            input.imbue(std::locale::classic());
            double value = 0;
            if (!(input >> value) || !input.eof() || !std::isfinite(value)) fail("invalid number " + token);
            return Expression::constant(value);
        }
        return Expression::variable(token);
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

} // namespace

Expression parse_expression(std::string_view text) { return Parser(text).parse(); }

double evaluate(const Expression& expression, const FunctionRegistry& functions,
                std::span<const std::string> names, std::span<const double> values) {
    if (names.size() != values.size()) throw std::invalid_argument("Variable/value count mismatch");
    std::set<std::string> unique;
    for (std::size_t i = 0; i < names.size(); ++i) {
        require_name(names[i]);
        if (!unique.insert(names[i]).second) throw std::invalid_argument("Duplicate variable: " + names[i]);
        finite(values[i]);
    }
    return evaluate_tree(expression, functions, names, values);
}

std::vector<double> predict(const Expression& expression, const FunctionRegistry& functions,
                            const Dataset& dataset) {
    Evaluator evaluator(functions, dataset);  // validates the dataset once for all rows
    const auto values = evaluator.predict(expression);
    return {values.begin(), values.end()};
}

double mean_loss(std::span<const double> predictions, std::span<const double> targets,
                 const LossFunction& loss) {
    if (predictions.empty() || predictions.size() != targets.size() || !loss) {
        throw std::invalid_argument("Loss requires nonempty equal-sized arrays and a callable");
    }
    double sum = 0;
    for (std::size_t i = 0; i < predictions.size(); ++i) {
        const double cost = finite(loss(finite(predictions[i]), finite(targets[i])));
        if (cost < 0) throw std::domain_error("Loss must be nonnegative");
        sum += cost;
    }
    return finite(sum / static_cast<double>(predictions.size()));
}


// ---------------------------------------------------------------- column-wise evaluator

namespace {

// Evaluator instruction: a built-in operator, a leaf, or a custom function called through std::function.
enum class Op {
    constant, variable, add, subtract, multiply, divide, power, sine, cosine, square, exponential, root,
    logarithm, custom_unary, custom_binary
};

Op instruction_for(const std::string& name, Arity arity) {
    // A custom unary function may reuse a built-in binary name (and vice versa): then it is custom.
    const auto builtin = find_operator(name);
    if (!builtin || sr::arity(*builtin) != arity) return arity == Arity::unary ? Op::custom_unary : Op::custom_binary;
    switch (*builtin) {
    case Operator::add: return Op::add;
    case Operator::subtract: return Op::subtract;
    case Operator::multiply: return Op::multiply;
    case Operator::divide: return Op::divide;
    case Operator::power: return Op::power;
    case Operator::sin: return Op::sine;
    case Operator::cos: return Op::cosine;
    case Operator::square: return Op::square;
    case Operator::exp: return Op::exponential;
    case Operator::sqrt: return Op::root;
    case Operator::log: return Op::logarithm;
    }
    throw std::logic_error("Unknown operator");
}

// Built-in names cannot be registered twice, so a built-in name always means the built-in
// function; its semantics here equal the registry lambda followed by the finite() check
// (e.g. x/0 is +-inf or NaN, both rejected, exactly like the explicit division check).
double apply_unary(Op op, double x) {
    switch (op) {
    case Op::sine: return std::sin(x);
    case Op::cosine: return std::cos(x);
    case Op::square: return x * x;
    case Op::exponential: return std::exp(x);
    case Op::root: return std::sqrt(x);
    case Op::logarithm: return std::log(x);
    default: throw std::logic_error("Not a built-in unary operator");
    }
}

double apply_binary(Op op, double a, double b) {
    switch (op) {
    case Op::add: return a + b;
    case Op::subtract: return a - b;
    case Op::multiply: return a * b;
    case Op::divide: return a / b;
    case Op::power: return std::pow(a, b);
    default: throw std::logic_error("Not a built-in binary operator");
    }
}

// 1 for inf and NaN: |x| <= DBL_MAX is false exactly for them. As an int flag it is computed in
// the same loop as the values (no second pass over the column), and GCC vectorizes that loop.
inline int nonfinite(double x) { return !(std::abs(x) <= std::numeric_limits<double>::max()); }

#ifdef SR_HAVE_LIBMVEC
// glibc libmvec, AVX2 variants: four doubles per call, at most 4 ulp from the exact result
// (scalar libm: below 1 ulp). Chosen at run time, so the program still runs without AVX2.
extern "C" {
__m256d _ZGVdN4v_cos(__m256d);
__m256d _ZGVdN4v_sin(__m256d);
__m256d _ZGVdN4v_exp(__m256d);
__m256d _ZGVdN4v_log(__m256d);
}

// Fills out and returns whether a result is inf or NaN, checked while the values are in registers.
template <__m256d (*vector)(__m256d), double (*scalar)(double)>
__attribute__((target("avx2"))) bool map_avx2(const double* in, double* out, std::size_t n) {
    const __m256d sign = _mm256_set1_pd(-0.0), largest = _mm256_set1_pd(std::numeric_limits<double>::max());
    __m256d finite_lanes = _mm256_castsi256_pd(_mm256_set1_epi64x(-1));
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        const __m256d y = vector(_mm256_loadu_pd(in + i));
        _mm256_storeu_pd(out + i, y);
        finite_lanes = _mm256_and_pd(finite_lanes, _mm256_cmp_pd(_mm256_andnot_pd(sign, y), largest, _CMP_LE_OQ));
    }
    bool bad = _mm256_movemask_pd(finite_lanes) != 0xF;
    for (; i < n; ++i) {
        out[i] = scalar(in[i]);
        bad |= nonfinite(out[i]);
    }
    return bad;
}

#endif

bool vector_math = vector_math_available();

double scalar_sin(double x) { return std::sin(x); }
double scalar_cos(double x) { return std::cos(x); }
double scalar_exp(double x) { return std::exp(x); }
double scalar_log(double x) { return std::log(x); }

// One loop per built-in unary operator: the operator is chosen once per column, not per row.
// Returns whether a result is inf or NaN.
bool map_unary(Op op, const double* in, double* out, std::size_t n) {
#ifdef SR_HAVE_LIBMVEC
    if (vector_math) {
        switch (op) {
        case Op::sine: return map_avx2<_ZGVdN4v_sin, scalar_sin>(in, out, n);
        case Op::cosine: return map_avx2<_ZGVdN4v_cos, scalar_cos>(in, out, n);
        case Op::exponential: return map_avx2<_ZGVdN4v_exp, scalar_exp>(in, out, n);
        case Op::logarithm: return map_avx2<_ZGVdN4v_log, scalar_log>(in, out, n);
        default: break;
        }
    }
#endif
    const auto map = [&](auto&& function) {
        int bad = 0;
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = function(in[i]);
            bad |= nonfinite(out[i]);
        }
        return bad != 0;
    };
    switch (op) {
    case Op::sine: return map([](double x) { return std::sin(x); });
    case Op::cosine: return map([](double x) { return std::cos(x); });
    case Op::exponential: return map([](double x) { return std::exp(x); });
    case Op::logarithm: return map([](double x) { return std::log(x); });
    case Op::root: return map([](double x) { return std::sqrt(x); });
    case Op::square: return map([](double x) { return x * x; });
    default: throw std::logic_error("Not a built-in unary operator");
    }
}

void throw_nonfinite() { throw std::domain_error("Expression or loss produced a nonfinite value"); }

} // namespace

bool vector_math_available() {
#ifdef SR_HAVE_LIBMVEC
    static const bool supported = __builtin_cpu_supports("avx2");
    return supported;
#else
    return false;
#endif
}

void use_vector_math(bool enabled) { vector_math = enabled && vector_math_available(); }

bool vector_math_enabled() { return vector_math; }

struct Evaluator::Node {
    Op op;
    double value = 0;
    std::size_t variable = 0;
    const UnaryFunction* unary = nullptr;
    const BinaryFunction* binary = nullptr;
};

struct Evaluator::Value {
    const double* data = nullptr;  // nullptr: scalar
    double scalar = 0;
    std::size_t buffer = SIZE_MAX;  // owned buffer, SIZE_MAX for scalars and input columns
};

Evaluator::Evaluator(const FunctionRegistry& functions, const Dataset& dataset)
    : functions_(&functions), names_(dataset.feature_names), rows_(dataset.inputs.size()) {
    dataset.validate();
    columns_.assign(names_.size(), std::vector<double>(rows_));
    for (std::size_t r = 0; r < rows_; ++r) {
        for (std::size_t c = 0; c < names_.size(); ++c) columns_[c][r] = dataset.inputs[r][c];
    }
}

Evaluator::~Evaluator() = default;

std::span<const double> Evaluator::predict(const Expression& expression) {
    compile(expression);
    return run();
}

void Evaluator::compile(const Expression& expression) {
    // Compile to postfix with resolved names, so that unknown names fail before any arithmetic.
    program_.clear();
    constant_count_ = 0;
    const auto compile_node = [&](auto&& self, const Expression& node) -> void {
        for (const auto& child : node.children()) self(self, child);
        Node instruction{Op::constant};
        switch (node.kind()) {
        case Expression::Kind::constant:
            instruction.value = node.value();
            ++constant_count_;
            break;
        case Expression::Kind::variable: {
            const auto found = std::find(names_.begin(), names_.end(), node.name());
            if (found == names_.end()) throw std::invalid_argument("Unknown variable: " + node.name());
            instruction.op = Op::variable;
            instruction.variable = static_cast<std::size_t>(found - names_.begin());
            break;
        }
        case Expression::Kind::unary:
            instruction.unary = &functions_->unary(node.name());
            instruction.op = instruction_for(node.name(), Arity::unary);
            break;
        case Expression::Kind::binary:
            instruction.binary = &functions_->binary(node.name());
            instruction.op = instruction_for(node.name(), Arity::binary);
            break;
        }
        program_.push_back(instruction);
    };
    compile_node(compile_node, expression);
}

std::span<const double> Evaluator::run() { return run({}); }

std::span<const double> Evaluator::run(std::span<const double> constants) {
    const bool replace = !constants.empty();
    if (replace && constants.size() != constant_count_) {
        throw std::invalid_argument("Evaluator::run expects one value per constant");
    }
    std::size_t next_constant = 0;

    // All buffers are free at the start, also after an evaluation that threw midway.
    free_.resize(buffers_.size());
    std::iota(free_.begin(), free_.end(), std::size_t{0});
    const auto acquire = [&]() {
        if (free_.empty()) {
            buffers_.emplace_back(rows_);
            return buffers_.size() - 1;
        }
        const auto index = free_.back();
        free_.pop_back();
        return index;
    };
    const auto release = [&](const Value& value) {
        if (value.buffer != SIZE_MAX) free_.push_back(value.buffer);
    };
    auto& stack = stack_;
    stack.clear();
    for (const auto& node : program_) {
        switch (node.op) {
        case Op::constant:
            stack.push_back({nullptr, replace ? constants[next_constant++] : node.value});
            continue;
        case Op::variable:
            stack.push_back({columns_[node.variable].data()});
            continue;
        default:
            break;
        }
        const bool unary = node.unary != nullptr;
        if (unary) {
            const Value argument = stack.back();
            stack.pop_back();
            const auto call = [&](double x) {
                return node.op == Op::custom_unary ? (*node.unary)(x) : apply_unary(node.op, x);
            };
            if (!argument.data) {
                stack.push_back({nullptr, finite(call(argument.scalar))});
                continue;
            }
            const auto target = argument.buffer != SIZE_MAX ? argument.buffer : acquire();
            auto& out = buffers_[target];
            const double* in = argument.data;
            bool bad = false;
            if (node.op == Op::custom_unary) {
                for (std::size_t i = 0; i < rows_; ++i) {
                    out[i] = (*node.unary)(in[i]);
                    bad |= nonfinite(out[i]) != 0;
                }
            } else {
                bad = map_unary(node.op, in, out.data(), rows_);
            }
            if (bad) throw_nonfinite();
            stack.push_back({out.data(), 0, target});
            continue;
        }
        const Value right = stack.back();
        stack.pop_back();
        const Value left = stack.back();
        stack.pop_back();
        const auto call = [&](double a, double b) {
            return node.op == Op::custom_binary ? (*node.binary)(a, b) : apply_binary(node.op, a, b);
        };
        if (!left.data && !right.data) {
            stack.push_back({nullptr, finite(call(left.scalar, right.scalar))});
            continue;
        }
        // Reuse a buffer owned by an operand; the other one (if owned) is released afterwards.
        std::size_t target = left.buffer != SIZE_MAX ? left.buffer : right.buffer != SIZE_MAX ? right.buffer : acquire();
        auto& out = buffers_[target];
        // Computes the column and, in the same pass, whether any value is inf or NaN.
        const auto loop = [&](auto&& operation) {
            double* result = out.data();
            int bad = 0;
            if (left.data && right.data) {
                for (std::size_t i = 0; i < rows_; ++i) {
                    result[i] = operation(left.data[i], right.data[i]);
                    bad |= nonfinite(result[i]);
                }
            } else if (left.data) {
                const double b = right.scalar;
                for (std::size_t i = 0; i < rows_; ++i) {
                    result[i] = operation(left.data[i], b);
                    bad |= nonfinite(result[i]);
                }
            } else {
                const double a = left.scalar;
                for (std::size_t i = 0; i < rows_; ++i) {
                    result[i] = operation(a, right.data[i]);
                    bad |= nonfinite(result[i]);
                }
            }
            return bad != 0;
        };
        bool bad = false;
        switch (node.op) {
        case Op::add: bad = loop([](double a, double b) { return a + b; }); break;
        case Op::subtract: bad = loop([](double a, double b) { return a - b; }); break;
        case Op::multiply: bad = loop([](double a, double b) { return a * b; }); break;
        case Op::divide: bad = loop([](double a, double b) { return a / b; }); break;
        case Op::power: bad = loop([](double a, double b) { return std::pow(a, b); }); break;
        default: bad = loop([&](double a, double b) { return (*node.binary)(a, b); }); break;
        }
        if (left.buffer != SIZE_MAX && left.buffer != target) release(left);
        if (right.buffer != SIZE_MAX && right.buffer != target) release(right);
        if (bad) throw_nonfinite();
        stack.push_back({out.data(), 0, target});
    }
    const Value top = stack.back();
    if (top.data) return {top.data, rows_};  // a buffer or an input column, unchanged until the next call
    result_.assign(rows_, top.scalar);
    return result_;
}

} // namespace sr
