#pragma once

// A fixed outer structure with one learned subtree.
#include "sr/expression.hpp"
#include <optional>
#include <string>
#include <vector>

namespace sr {

// ---------------------------------------------------------------- expression template

// Fixed outer structure with one learned subtree f, like PySR's TemplateExpressionSpec with a
// single subexpression (e.g. outer = t * f). Every `placeholder` variable in `outer` stands for
// the same learned subtree. The search never changes the outer structure or its constants.
struct ExpressionTemplate {
    Expression outer;
    std::string placeholder = "f";

    // `outer` with every placeholder replaced by `learned`.
    Expression apply(const Expression& learned) const;
    // The learned subtree if `expression` is `outer` with the same subtree at every placeholder.
    std::optional<Expression> match(const Expression& expression) const;
    // Throws invalid_argument unless the placeholder is a new name that occurs in `outer` and every
    // other variable and function of `outer` is a dataset feature or a registered function.
    void validate(const FunctionRegistry& functions, const std::vector<std::string>& features) const;
    // Variables of `outer` other than the placeholder.
    std::vector<std::string> outer_variables() const;
};

} // namespace sr
