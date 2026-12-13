#pragma once

// Random trees, mutations and crossover that respect the configured limits.
#include "sr/options.hpp"
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sr {

// ---------------------------------------------------------------- variation operators

// Grows and edits trees using only the configured operators and variables. Raw edits may
// violate constraints; mutate/crossover retry and return only admissible trees.
class Variation {
public:
    enum class Mutation { perturb_constant, change_operator, replace_leaf, replace_subtree, insert_node, delete_node };

    struct Offspring {
        std::optional<Expression> expression;  // empty when every attempt was inadmissible
        std::size_t inadmissible = 0;          // rejected proposals
        std::string operation;                 // mutation name or "crossover"; empty when none
    };

    Variation(const SearchOptions& options, std::vector<std::string> variables);

    // Admissible by construction; size <= min(max_size, size_budget).
    Expression random_tree(Random& random, std::size_t size_budget) const;
    bool applicable(const Expression& expression, Mutation mutation) const;
    Expression mutate_once(const Expression& expression, Mutation mutation, Random& random) const;
    std::pair<Expression, Expression> crossover_once(const Expression& first, const Expression& second,
                                                     Random& random) const;

    Offspring mutate(const Expression& parent, Random& random) const;
    Offspring crossover(const Expression& first, const Expression& second, Random& random) const;

    // Constraints plus allowed operators (with arity) and variables.
    std::optional<std::string> violation(const Expression& expression) const;
    bool admissible(const Expression& expression) const { return !violation(expression); }

private:
    Expression grow(Random& random, std::size_t size_budget, std::size_t depth_budget) const;
    Expression grow_argument(Random& random, const std::string& op, std::size_t argument,
                             std::size_t size_budget, std::size_t depth_budget) const;
    Expression random_leaf(Random& random) const;
    Expression random_exponent(Random& random) const;
    std::optional<std::size_t> argument_limit(const std::string& op, std::size_t argument) const;

    std::vector<std::string> unary_;
    std::vector<std::string> binary_;
    std::vector<std::string> variables_;
    Constraints constraints_;
    MutationWeights weights_;
    std::size_t max_attempts_;
    std::size_t new_subtree_size_;
    double constant_scale_;
};

std::string to_string(Variation::Mutation mutation);

} // namespace sr
