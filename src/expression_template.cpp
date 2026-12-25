#include "sr/expression_template.hpp"
#include "search_detail.hpp"

#include <optional>
#include <stdexcept>

namespace sr {
using namespace detail;
namespace {

// Checks the fixed part of a template and counts its placeholders.
void validate_outer(const Expression& node, const std::string& placeholder, const FunctionRegistry& functions,
                    const std::vector<std::string>& features, std::size_t& placeholders) {
    switch (node.kind()) {
    case Expression::Kind::constant:
        break;
    case Expression::Kind::variable:
        if (node.name() == placeholder) {
            ++placeholders;
        } else {
            require(contains(features, node.name()), "Template variable is not a dataset feature: " + node.name());
        }
        break;
    case Expression::Kind::unary:
        try { functions.unary(node.name()); }
        catch (const std::invalid_argument&) { throw std::invalid_argument("Template unary operator is not registered: " + node.name()); }
        break;
    case Expression::Kind::binary:
        try { functions.binary(node.name()); }
        catch (const std::invalid_argument&) { throw std::invalid_argument("Template binary operator is not registered: " + node.name()); }
        break;
    }
    for (const auto& child : node.children()) validate_outer(child, placeholder, functions, features, placeholders);
}

void collect_variables(const Expression& node, const std::string& placeholder, std::vector<std::string>& output) {
    if (node.kind() == Expression::Kind::variable && node.name() != placeholder && !contains(output, node.name())) {
        output.push_back(node.name());
    }
    for (const auto& child : node.children()) collect_variables(child, placeholder, output);
}

Expression substitute(const Expression& node, const std::string& placeholder, const Expression& learned) {
    switch (node.kind()) {
    case Expression::Kind::constant:
        return node;
    case Expression::Kind::variable:
        return node.name() == placeholder ? learned : node;
    case Expression::Kind::unary:
        return Expression::unary(node.name(), substitute(node.children()[0], placeholder, learned));
    case Expression::Kind::binary:
        return Expression::binary(node.name(), substitute(node.children()[0], placeholder, learned),
                                  substitute(node.children()[1], placeholder, learned));
    }
    throw std::logic_error("Unknown expression kind");
}

bool match_node(const Expression& pattern, const Expression& node, const std::string& placeholder,
                std::optional<Expression>& learned) {
    if (pattern.kind() == Expression::Kind::variable && pattern.name() == placeholder) {
        if (!learned) {
            learned = node;
            return true;
        }
        return *learned == node;
    }
    if (pattern.kind() != node.kind() || pattern.name() != node.name() ||
        pattern.children().size() != node.children().size()) {
        return false;
    }
    if (pattern.kind() == Expression::Kind::constant && !(pattern.value() == node.value())) return false;
    for (std::size_t i = 0; i < pattern.children().size(); ++i) {
        if (!match_node(pattern.children()[i], node.children()[i], placeholder, learned)) return false;
    }
    return true;
}

} // namespace

Expression ExpressionTemplate::apply(const Expression& learned) const { return substitute(outer, placeholder, learned); }

std::optional<Expression> ExpressionTemplate::match(const Expression& expression) const {
    std::optional<Expression> learned;
    if (!match_node(outer, expression, placeholder, learned)) return std::nullopt;
    return learned;
}

void ExpressionTemplate::validate(const FunctionRegistry& functions, const std::vector<std::string>& features) const {
    require(!placeholder.empty(), "Template placeholder name cannot be empty");
    require(!contains(features, placeholder), "Template placeholder must not be a dataset feature: " + placeholder);
    std::size_t placeholders = 0;
    validate_outer(outer, placeholder, functions, features, placeholders);
    require(placeholders > 0, "Template does not contain its placeholder: " + placeholder);
}

std::vector<std::string> ExpressionTemplate::outer_variables() const {
    std::vector<std::string> output;
    collect_variables(outer, placeholder, output);
    return output;
}

} // namespace sr
