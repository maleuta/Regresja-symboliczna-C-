#pragma once

// Algebraic simplification of expression trees.
#include "sr/expression.hpp"

namespace sr {

// ---------------------------------------------------------------- simplification

// Folds every subtree without variables into one constant (when its value is finite) and applies
// x - x = 0, x / x = 1, x * 1 = x, 1 * x = x, x * 0 = 0, x + 0 = x, 0 + x = x, x - 0 = x, x / 1 = x
// bottom-up. The result never has more nodes than the input.
Expression simplify(const Expression& expression, const FunctionRegistry& functions);

} // namespace sr
