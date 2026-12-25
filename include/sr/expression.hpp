#pragma once

#include "sr/dataset.hpp"
#include "sr/operators.hpp"

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace sr {

using UnaryFunction = std::function<double(double)>;
using BinaryFunction = std::function<double(double, double)>;
using LossFunction = std::function<double(double prediction, double target)>;

// Name -> function maps. The constructor registers the built-in operators (sr::Operator) and
// losses (sr::Loss) under their names; a name can be registered only once.
class FunctionRegistry {
public:
    FunctionRegistry();
    void add_unary(std::string name, UnaryFunction function);
    void add_binary(std::string name, BinaryFunction function);
    void add_loss(std::string name, LossFunction function);
    const UnaryFunction& unary(const std::string& name) const;
    const BinaryFunction& binary(const std::string& name) const;
    const LossFunction& loss(const std::string& name) const;
    const LossFunction& loss(Loss loss) const { return this->loss(name(loss)); }

private:
    std::unordered_map<std::string, UnaryFunction> unary_;
    std::unordered_map<std::string, BinaryFunction> binary_;
    std::unordered_map<std::string, LossFunction> losses_;
};

// Value semantics: copying a tree creates independent children. Factories enforce arity.
class Expression {
public:
    enum class Kind { constant, variable, unary, binary };
    static Expression constant(double value);
    static Expression variable(std::string name);
    static Expression unary(std::string name, Expression child);
    static Expression binary(std::string name, Expression left, Expression right);
    // Built-in operators by enum; throws invalid_argument when the arity does not match.
    static Expression unary(Operator op, Expression child);
    static Expression binary(Operator op, Expression left, Expression right);

    Kind kind() const { return kind_; }
    double value() const { return value_; }
    const std::string& name() const { return name_; }
    const std::vector<Expression>& children() const { return children_; }
    std::size_t size() const;
    std::size_t depth() const;

    // Node addressing in preorder (root = 0, then the left subtree, then the right one).
    // Trees are immutable values: editing returns a new tree and leaves *this unchanged.
    const Expression& subtree(std::size_t index) const;
    Expression replaced(std::size_t index, Expression replacement) const;
    // Constants in preorder; with_constants expects exactly constants().size() finite values.
    std::vector<double> constants() const;
    Expression with_constants(std::span<const double> values) const;

    std::string to_string() const;
    // Multiline ASCII tree for terminal output and debugging; does not evaluate functions.
    std::string to_tree() const;

    // Structural equality: same kinds, names and children, constants compared by exact value.
    friend bool operator==(const Expression& a, const Expression& b);

private:
    Expression(Kind kind, double value, std::string name, std::vector<Expression> children);
    Kind kind_;
    double value_;
    std::string name_;
    std::vector<Expression> children_;
};

// Column-wise evaluation of many trees on one dataset: the hot path of the search. The data are
// transposed once; every node is computed for the whole column at a time, built-in operators as
// plain loops (custom ones through their std::function), and subtrees without variables once as
// scalars. Values and errors equal those of evaluate()/predict(): any nonfinite intermediate
// value throws domain_error. Not thread-safe; the returned span is valid until the next call.
class Evaluator {
public:
    Evaluator(const FunctionRegistry& functions, const Dataset& dataset);
    ~Evaluator();
    Evaluator(const Evaluator&) = delete;
    Evaluator& operator=(const Evaluator&) = delete;
    // predict = compile + run. compile() resolves names once; run() evaluates the compiled
    // expression with its own constants or with replacements in the order of
    // Expression::constants() (leaves keep their left-to-right order in the compiled program),
    // which is how constant optimization tries many values without copying the tree.
    std::span<const double> predict(const Expression& expression);
    void compile(const Expression& expression);
    std::span<const double> run();
    std::span<const double> run(std::span<const double> constants);
    std::size_t constant_count() const { return constant_count_; }
    std::size_t rows() const { return rows_; }

    struct Value;  // a computed column or a scalar
    struct Node;   // a compiled instruction

private:
    const FunctionRegistry* functions_;
    std::vector<std::string> names_;
    std::vector<std::vector<double>> columns_;
    std::size_t rows_;
    std::vector<Node> program_;
    std::size_t constant_count_ = 0;
    std::vector<std::vector<double>> buffers_;  // reused column buffers
    std::vector<std::size_t> free_;             // indices of unused buffers
    std::vector<Value> stack_;
    std::vector<double> result_;
};

// Evaluator computes sin, cos, exp and log with glibc libmvec (four doubles per AVX2 call, at
// most 4 ulp from the exact value) when it is available and the CPU has AVX2; otherwise, and
// after use_vector_math(false), with the scalar libm functions, exactly like evaluate().
bool vector_math_available();
void use_vector_math(bool enabled);
bool vector_math_enabled();

// Parses the prefix notation written by Expression::to_string, e.g. "+(*(2.5, x), 0.75)".
// A name followed by "(" is an operator with one or two arguments; a token starting with a
// digit, '.', or a sign followed by a digit or '.' is a constant; any other name is a variable.
// parse_expression(e.to_string()) reproduces e exactly. Throws std::invalid_argument.
Expression parse_expression(std::string_view text);

// Invalid inputs/operators throw invalid_argument; nonfinite arithmetic throws domain_error.
double evaluate(const Expression& expression, const FunctionRegistry& functions,
                std::span<const std::string> variable_names, std::span<const double> values);
std::vector<double> predict(const Expression& expression, const FunctionRegistry& functions,
                            const Dataset& dataset);
double mean_loss(std::span<const double> predictions, std::span<const double> targets,
                 const LossFunction& loss);

} // namespace sr
