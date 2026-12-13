#pragma once

#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sr {

// Built-in operators and losses. Expression trees refer to functions by name (so that custom
// functions can be registered); these enums give the built-in names one definition instead of
// string literals spread over the code.
enum class Operator { add, subtract, multiply, divide, power, sin, cos, square, exp, sqrt, log };
enum class Arity { unary = 1, binary = 2 };
enum class Loss { mse, mae };

struct OperatorInfo {
    Operator op;
    std::string_view name;  // name in FunctionRegistry and in expression trees
    Arity arity;
};

std::span<const OperatorInfo> builtin_operators();
std::string name(Operator op);
std::string name(Loss loss);
Arity arity(Operator op);
// The built-in operator with this name, or nullopt for a custom (or unknown) name.
std::optional<Operator> find_operator(std::string_view name);
// Names of several operators, e.g. for SearchOptions::binary_operators.
std::vector<std::string> names(std::initializer_list<Operator> operators);

} // namespace sr
