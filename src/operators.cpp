#include "sr/operators.hpp"

#include <array>
#include <stdexcept>

namespace sr {
namespace {

constexpr std::array<OperatorInfo, 11> table{{
    {Operator::add, "+", Arity::binary},
    {Operator::subtract, "-", Arity::binary},
    {Operator::multiply, "*", Arity::binary},
    {Operator::divide, "/", Arity::binary},
    {Operator::power, "pow", Arity::binary},
    {Operator::sin, "sin", Arity::unary},
    {Operator::cos, "cos", Arity::unary},
    {Operator::square, "square", Arity::unary},
    {Operator::exp, "exp", Arity::unary},
    {Operator::sqrt, "sqrt", Arity::unary},
    {Operator::log, "log", Arity::unary},
}};

const OperatorInfo& info(Operator op) {
    for (const auto& entry : table) {
        if (entry.op == op) return entry;
    }
    throw std::logic_error("Unknown operator");
}

} // namespace

std::span<const OperatorInfo> builtin_operators() { return table; }

std::string name(Operator op) { return std::string(info(op).name); }

std::string name(Loss loss) {
    switch (loss) {
    case Loss::mse: return "mse";
    case Loss::mae: return "mae";
    }
    throw std::logic_error("Unknown loss");
}

Arity arity(Operator op) { return info(op).arity; }

std::optional<Operator> find_operator(std::string_view name) {
    for (const auto& entry : table) {
        if (entry.name == name) return entry.op;
    }
    return std::nullopt;
}

std::vector<std::string> names(std::initializer_list<Operator> operators) {
    std::vector<std::string> output;
    for (const auto op : operators) output.push_back(name(op));
    return output;
}

} // namespace sr
