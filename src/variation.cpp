#include "sr/variation.hpp"
#include "search_detail.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace sr {
using namespace detail;
namespace {

bool is_operator(const Expression& node) {
    return node.kind() == Expression::Kind::unary || node.kind() == Expression::Kind::binary;
}

// Preorder view of a tree; position i corresponds to Expression::subtree(i).
struct NodeInfo {
    const Expression* node;
    std::size_t depth;  // root = 1
};

void collect_nodes(const Expression& node, std::size_t depth, std::vector<NodeInfo>& output) {
    output.push_back({&node, depth});
    for (const auto& child : node.children()) collect_nodes(child, depth + 1, output);
}

std::vector<NodeInfo> nodes_of(const Expression& expression) {
    std::vector<NodeInfo> output;
    collect_nodes(expression, 1, output);
    return output;
}

template<class Predicate>
std::vector<std::size_t> positions(const std::vector<NodeInfo>& nodes, Predicate predicate) {
    std::vector<std::size_t> output;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (predicate(*nodes[i].node)) output.push_back(i);
    }
    return output;
}

std::optional<std::string> symbol_violation(const Expression& node, const std::vector<std::string>& unary,
                                            const std::vector<std::string>& binary,
                                            const std::vector<std::string>& variables) {
    switch (node.kind()) {
    case Expression::Kind::constant:
        break;
    case Expression::Kind::variable:
        if (!contains(variables, node.name())) return "variable " + node.name() + " is not allowed";
        break;
    case Expression::Kind::unary:
        if (!contains(unary, node.name())) return "unary operator " + node.name() + " is not allowed";
        break;
    case Expression::Kind::binary:
        if (!contains(binary, node.name())) return "binary operator " + node.name() + " is not allowed";
        break;
    }
    for (const auto& child : node.children()) {
        if (auto message = symbol_violation(child, unary, binary, variables)) return message;
    }
    return std::nullopt;
}

constexpr std::array mutations{
    Variation::Mutation::perturb_constant, Variation::Mutation::change_operator,
    Variation::Mutation::replace_leaf,     Variation::Mutation::replace_subtree,
    Variation::Mutation::insert_node,      Variation::Mutation::delete_node,
};

double weight_of(const MutationWeights& weights, Variation::Mutation mutation) {
    switch (mutation) {
    case Variation::Mutation::perturb_constant: return weights.perturb_constant;
    case Variation::Mutation::change_operator: return weights.change_operator;
    case Variation::Mutation::replace_leaf: return weights.replace_leaf;
    case Variation::Mutation::replace_subtree: return weights.replace_subtree;
    case Variation::Mutation::insert_node: return weights.insert_node;
    case Variation::Mutation::delete_node: return weights.delete_node;
    }
    return 0;
}

} // namespace

// ---------------------------------------------------------------- variation

Variation::Variation(const SearchOptions& options, std::vector<std::string> variables)
    : unary_(options.unary_operators), binary_(options.binary_operators), variables_(std::move(variables)),
      constraints_(options.constraints), weights_(options.mutation_weights), max_attempts_(options.max_attempts),
      new_subtree_size_(options.initial_max_size), constant_scale_(options.constant_scale) {
    constraints_.validate();
    require(!variables_.empty(), "Search needs at least one variable");
    require(max_attempts_ >= 1 && new_subtree_size_ >= 1, "max_attempts and initial_max_size must be positive");
    require(std::isfinite(constant_scale_) && constant_scale_ > 0, "constant_scale must be positive");
}

std::optional<std::size_t> Variation::argument_limit(const std::string& op, std::size_t argument) const {
    const auto found = constraints_.arguments.find(op);
    if (found == constraints_.arguments.end()) return std::nullopt;
    return argument == 0 ? found->second.first : found->second.second;
}

Expression Variation::random_leaf(Random& random) const {
    if (chance(random, 0.5)) return Expression::variable(pick(random, variables_));
    return Expression::constant(std::normal_distribution<double>(0, constant_scale_)(random));
}

Expression Variation::random_exponent(Random& random) const {
    const auto& limit = *constraints_.exponent;
    if (limit.integer_only) {
        const auto bound = static_cast<long long>(std::floor(limit.max_abs_value));
        return Expression::constant(static_cast<double>(std::uniform_int_distribution<long long>(-bound, bound)(random)));
    }
    if (limit.max_abs_value == 0) return Expression::constant(0);
    return Expression::constant(std::uniform_real_distribution<double>(-limit.max_abs_value, limit.max_abs_value)(random));
}

Expression Variation::grow_argument(Random& random, const std::string& op, std::size_t argument,
                                    std::size_t size_budget, std::size_t depth_budget) const {
    if (const auto limit = argument_limit(op, argument)) size_budget = std::min(size_budget, *limit);
    if (argument == 1 && constraints_.exponent && op == constraints_.exponent->operator_name) {
        if (constraints_.exponent->constant_only) return random_exponent(random);
        Expression tree = grow(random, size_budget, depth_budget);
        return tree.kind() == Expression::Kind::constant ? random_exponent(random) : tree;
    }
    return grow(random, size_budget, depth_budget);
}

// "Grow" initialization with a size budget: operators are used while the budget allows, so the
// caller controls the distribution of sizes. Argument limits shrink the budget of each child.
Expression Variation::grow(Random& random, std::size_t size_budget, std::size_t depth_budget) const {
    size_budget = std::min(size_budget, constraints_.max_size);
    const bool can_unary = !unary_.empty() && size_budget >= 2 && depth_budget >= 2;
    const bool can_binary = !binary_.empty() && size_budget >= 3 && depth_budget >= 2;
    if (!can_unary && !can_binary) return random_leaf(random);

    const std::size_t unary_count = can_unary ? unary_.size() : 0;
    const std::size_t choice = uniform_index(random, unary_count + (can_binary ? binary_.size() : 0));
    if (choice < unary_count) {
        const auto& op = unary_[choice];
        return Expression::unary(op, grow_argument(random, op, 0, size_budget - 1, depth_budget - 1));
    }
    const auto& op = binary_[choice - unary_count];
    const std::size_t children_budget = size_budget - 1;
    const std::size_t left_budget = uniform_size(random, 1, children_budget - 1);
    auto left = grow_argument(random, op, 0, left_budget, depth_budget - 1);
    auto right = grow_argument(random, op, 1, children_budget - left.size(), depth_budget - 1);
    return Expression::binary(op, std::move(left), std::move(right));
}

Expression Variation::random_tree(Random& random, std::size_t size_budget) const {
    return grow(random, std::max<std::size_t>(size_budget, 1), constraints_.max_depth);
}

bool Variation::applicable(const Expression& expression, Mutation mutation) const {
    const auto nodes = nodes_of(expression);
    switch (mutation) {
    case Mutation::perturb_constant:
        return !positions(nodes, [](const Expression& node) { return node.kind() == Expression::Kind::constant; }).empty();
    case Mutation::change_operator:
        return !positions(nodes, [&](const Expression& node) {
                    return (node.kind() == Expression::Kind::unary && unary_.size() >= 2) ||
                           (node.kind() == Expression::Kind::binary && binary_.size() >= 2);
                }).empty();
    case Mutation::replace_leaf:
    case Mutation::replace_subtree:
        return true;
    case Mutation::insert_node:
        return !unary_.empty() || !binary_.empty();
    case Mutation::delete_node:
        return !positions(nodes, is_operator).empty();
    }
    return false;
}

Expression Variation::mutate_once(const Expression& expression, Mutation mutation, Random& random) const {
    const auto nodes = nodes_of(expression);
    auto choose = [&](auto predicate) {
        const auto candidates = positions(nodes, predicate);
        if (candidates.empty()) throw std::logic_error("Mutation is not applicable to this tree");
        return pick(random, candidates);
    };

    switch (mutation) {
    case Mutation::perturb_constant: {
        const auto index = choose([](const Expression& node) { return node.kind() == Expression::Kind::constant; });
        const double value = nodes[index].node->value();
        const double scale = 0.5 * std::max(1.0, std::abs(value));
        const double moved = value + std::normal_distribution<double>(0, scale)(random);
        return expression.replaced(index, Expression::constant(std::isfinite(moved) ? moved : value));
    }
    case Mutation::change_operator: {
        const auto index = choose([&](const Expression& node) {
            return (node.kind() == Expression::Kind::unary && unary_.size() >= 2) ||
                   (node.kind() == Expression::Kind::binary && binary_.size() >= 2);
        });
        const Expression& node = *nodes[index].node;
        const auto& names = node.kind() == Expression::Kind::unary ? unary_ : binary_;
        std::vector<std::string> alternatives;
        for (const auto& name : names) if (name != node.name()) alternatives.push_back(name);
        const auto& name = pick(random, alternatives);
        const auto& children = node.children();
        return expression.replaced(index, node.kind() == Expression::Kind::unary
                                              ? Expression::unary(name, children[0])
                                              : Expression::binary(name, children[0], children[1]));
    }
    case Mutation::replace_leaf: {
        const auto index = choose([](const Expression& node) { return node.children().empty(); });
        return expression.replaced(index, random_leaf(random));
    }
    case Mutation::replace_subtree: {
        const auto index = uniform_index(random, nodes.size());
        const std::size_t outside = expression.size() - nodes[index].node->size();
        const std::size_t available = constraints_.max_size > outside ? constraints_.max_size - outside : 1;
        const std::size_t depth = nodes[index].depth;
        const std::size_t depth_budget = constraints_.max_depth >= depth ? constraints_.max_depth - depth + 1 : 1;
        const std::size_t size = uniform_size(random, 1, std::min(available, new_subtree_size_));
        return expression.replaced(index, grow(random, size, depth_budget));
    }
    case Mutation::insert_node: {
        const auto index = uniform_index(random, nodes.size());
        const Expression& node = *nodes[index].node;
        const std::size_t choice = uniform_index(random, unary_.size() + binary_.size());
        if (choice < unary_.size()) return expression.replaced(index, Expression::unary(unary_[choice], node));
        const auto& op = binary_[choice - unary_.size()];
        if (constraints_.exponent && op == constraints_.exponent->operator_name) {
            return expression.replaced(index, Expression::binary(op, node, random_exponent(random)));
        }
        return expression.replaced(index, chance(random, 0.5) ? Expression::binary(op, node, random_leaf(random))
                                                              : Expression::binary(op, random_leaf(random), node));
    }
    case Mutation::delete_node: {
        const auto index = choose(is_operator);
        const auto& children = nodes[index].node->children();
        return expression.replaced(index, children[uniform_index(random, children.size())]);
    }
    }
    throw std::logic_error("Unknown mutation");
}

std::pair<Expression, Expression> Variation::crossover_once(const Expression& first, const Expression& second,
                                                            Random& random) const {
    const auto i = uniform_index(random, first.size());
    const auto j = uniform_index(random, second.size());
    return {first.replaced(i, second.subtree(j)), second.replaced(j, first.subtree(i))};
}

Variation::Offspring Variation::mutate(const Expression& parent, Random& random) const {
    std::vector<double> weights;
    for (const auto mutation : mutations) weights.push_back(applicable(parent, mutation) ? weight_of(weights_, mutation) : 0);
    Offspring result;
    if (std::accumulate(weights.begin(), weights.end(), 0.0) <= 0) return result;
    std::discrete_distribution<std::size_t> distribution(weights.begin(), weights.end());
    for (std::size_t attempt = 0; attempt < max_attempts_; ++attempt) {
        const auto mutation = mutations[distribution(random)];
        Expression child = mutate_once(parent, mutation, random);
        if (admissible(child)) {
            result.expression = std::move(child);
            result.operation = to_string(mutation);
            return result;
        }
        ++result.inadmissible;
    }
    return result;
}

Variation::Offspring Variation::crossover(const Expression& first, const Expression& second, Random& random) const {
    Offspring result;
    for (std::size_t attempt = 0; attempt < max_attempts_; ++attempt) {
        auto [left, right] = crossover_once(first, second, random);
        for (auto* child : {&left, &right}) {
            if (admissible(*child)) {
                result.expression = std::move(*child);
                result.operation = "crossover";
                return result;
            }
            ++result.inadmissible;
        }
    }
    return result;
}

std::optional<std::string> Variation::violation(const Expression& expression) const {
    if (auto message = symbol_violation(expression, unary_, binary_, variables_)) return message;
    return sr::violation(expression, constraints_);
}

std::string to_string(Variation::Mutation mutation) {
    switch (mutation) {
    case Variation::Mutation::perturb_constant: return "perturb_constant";
    case Variation::Mutation::change_operator: return "change_operator";
    case Variation::Mutation::replace_leaf: return "replace_leaf";
    case Variation::Mutation::replace_subtree: return "replace_subtree";
    case Variation::Mutation::insert_node: return "insert_node";
    case Variation::Mutation::delete_node: return "delete_node";
    }
    return "unknown";
}

} // namespace sr
