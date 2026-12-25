#include "sr/simplify.hpp"
#include <optional>
#include <stdexcept>

namespace sr {

// ---------------------------------------------------------------- simplification

Expression simplify(const Expression& expression, const FunctionRegistry& functions) {
    if (expression.kind() == Expression::Kind::constant || expression.kind() == Expression::Kind::variable) {
        return expression;
    }
    const auto is_constant = [](const Expression& node, double value) {
        return node.kind() == Expression::Kind::constant && node.value() == value;
    };
    const auto fold = [&](const Expression& node) -> std::optional<Expression> {
        try {
            return Expression::constant(evaluate(node, functions, {}, {}));
        } catch (const std::domain_error&) {
            return std::nullopt;  // undefined constant subexpression: keep it, the loss will be +inf
        }
    };
    if (expression.kind() == Expression::Kind::unary) {
        auto node = Expression::unary(expression.name(), simplify(expression.children()[0], functions));
        if (node.children()[0].kind() == Expression::Kind::constant) {
            if (auto folded = fold(node)) return *folded;
        }
        return node;
    }
    auto left = simplify(expression.children()[0], functions);
    auto right = simplify(expression.children()[1], functions);
    if (left.kind() == Expression::Kind::constant && right.kind() == Expression::Kind::constant) {
        auto node = Expression::binary(expression.name(), left, right);
        if (auto folded = fold(node)) return *folded;
        return node;
    }
    // Identities hold only for the built-in arithmetic; custom binary functions are left alone.
    const auto builtin = find_operator(expression.name());
    switch (builtin.value_or(Operator::power)) {
    case Operator::subtract:
        if (left == right) return Expression::constant(0);
        if (is_constant(right, 0)) return left;
        break;
    case Operator::divide:
        if (left == right) return Expression::constant(1);
        if (is_constant(right, 1)) return left;
        break;
    case Operator::multiply:
        if (is_constant(left, 1)) return right;
        if (is_constant(right, 1)) return left;
        if (is_constant(left, 0) || is_constant(right, 0)) return Expression::constant(0);
        break;
    case Operator::add:
        if (is_constant(left, 0)) return right;
        if (is_constant(right, 0)) return left;
        break;
    default:
        break;
    }
    return Expression::binary(expression.name(), std::move(left), std::move(right));
}

} // namespace sr
