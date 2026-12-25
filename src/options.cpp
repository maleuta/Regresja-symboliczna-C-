#include "sr/options.hpp"
#include "search_detail.hpp"
#include <array>
#include <cmath>
#include <stdexcept>

namespace sr {
using namespace detail;

// ---------------------------------------------------------------- options

void validate(const SearchOptions& options, const FunctionRegistry& functions, const Dataset& train) {
    train.validate();
    require(options.population_size >= 2, "population_size must be at least 2");
    require(options.populations >= 1, "populations must be at least 1");
    require(is_probability(options.migration_fraction), "migration_fraction must be in [0, 1]");
    require(options.iterations >= 1, "iterations must be at least 1");
    require(options.tournament_size >= 1 && options.tournament_size <= options.population_size,
            "tournament_size must be in [1, population_size]");
    require(is_probability(options.tournament_win_probability) && options.tournament_win_probability > 0,
            "tournament_win_probability must be in (0, 1]");
    require(is_probability(options.crossover_probability), "crossover_probability must be in [0, 1]");
    require(is_probability(options.optimize_probability), "optimize_probability must be in [0, 1]");
    require(std::isfinite(options.parsimony_scaling) && options.parsimony_scaling >= 0,
            "parsimony_scaling must be finite and nonnegative");
    require(options.max_attempts >= 1, "max_attempts must be at least 1");
    require(options.initial_max_size >= 1, "initial_max_size must be at least 1");
    require(std::isfinite(options.constant_scale) && options.constant_scale > 0, "constant_scale must be positive");
    require(std::isfinite(options.selection_tolerance) && options.selection_tolerance >= 0,
            "selection_tolerance must be finite and nonnegative");
    if (options.time_limit_seconds) {
        require(std::isfinite(*options.time_limit_seconds) && *options.time_limit_seconds >= 0,
                "time_limit_seconds must be finite and nonnegative");
    }
    if (options.target_loss) {
        require(std::isfinite(*options.target_loss) && *options.target_loss >= 0,
                "target_loss must be finite and nonnegative");
    }
    double weight_sum = 0;
    const auto& w = options.mutation_weights;
    for (const double weight : {w.perturb_constant, w.change_operator, w.replace_leaf, w.replace_subtree,
                                w.insert_node, w.delete_node}) {
        require(std::isfinite(weight) && weight >= 0, "Mutation weights must be finite and nonnegative");
        weight_sum += weight;
    }
    require(weight_sum > 0, "At least one mutation weight must be positive");
    const auto& optimization = options.optimization;
    require(optimization.max_evaluations >= 1 && std::isfinite(optimization.initial_step) &&
                optimization.initial_step > 0 && std::isfinite(optimization.min_step) && optimization.min_step > 0,
            "Constant optimization options must be positive");

    require_unique(options.unary_operators, "unary operator");
    require_unique(options.binary_operators, "binary operator");
    for (const auto& name : options.unary_operators) {
        try { functions.unary(name); }
        catch (const std::invalid_argument&) { throw std::invalid_argument("Unary operator is not registered: " + name); }
    }
    for (const auto& name : options.binary_operators) {
        try { functions.binary(name); }
        catch (const std::invalid_argument&) { throw std::invalid_argument("Binary operator is not registered: " + name); }
    }
    try { functions.loss(options.loss); }
    catch (const std::invalid_argument&) { throw std::invalid_argument("Loss is not registered: " + options.loss); }

    options.constraints.validate();
    for (const auto& [name, limit] : options.constraints.arguments) {
        if (contains(options.unary_operators, name)) {
            require(!limit.second, "Unary operator " + name + " has no second argument");
        } else {
            require(contains(options.binary_operators, name), "Argument limit for an operator outside the search set: " + name);
        }
    }
    if (const auto& exponent = options.constraints.exponent) {
        require(contains(options.binary_operators, exponent->operator_name),
                "Exponent limit for a binary operator outside the search set: " + exponent->operator_name);
    }

    require_unique(options.variables, "variable");
    for (const auto& name : options.variables) {
        require(contains(train.feature_names, name), "Variable is not a dataset feature: " + name);
    }
    if (const auto& shape = options.expression_template) shape->validate(functions, train.feature_names);
}

} // namespace sr
