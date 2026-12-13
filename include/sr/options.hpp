#pragma once

// Search configuration, candidates and the observer interface.
#include "sr/constraints.hpp"
#include "sr/dataset.hpp"
#include "sr/expression.hpp"
#include "sr/expression_template.hpp"
#include "sr/optimize.hpp"
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace sr {

using Random = std::mt19937_64;

// ---------------------------------------------------------------- candidates and observation

struct Candidate {
    Expression expression;
    double train_loss;
    std::optional<double> validation_loss;
    std::size_t complexity() const { return expression.size(); }
};

// One tournament: the drawn contestants (population indices, best first by the tournament score:
// train loss with adaptive parsimony) and the position of the winner among them.
struct TournamentDraw {
    std::vector<std::size_t> contestants;
    std::size_t winner = 0;
};

// One evolution cycle, reported before the child replaces the oldest member.
// References are valid only during the callback.
struct OffspringEvent {
    std::size_t iteration;           // 0-based iteration containing this cycle
    std::size_t cycle;               // 0-based offspring counter over the whole run
    std::string operation;           // mutation name, "crossover" or "parent_copy"
    const Candidate& parent;
    const Candidate* second_parent;  // crossover only
    const Candidate& proposal;       // admissible variation (or parent copy) before constant optimization
    const Candidate& child;          // after the optional constant optimization
    std::size_t inadmissible;        // proposals rejected by the constraints for this child
    bool optimized;                  // constants of the child were optimized
    std::size_t replaced;            // population index of the replaced (oldest) member
    const std::vector<Candidate>& population;     // before the replacement
    const TournamentDraw& tournament;             // selected parent
    const TournamentDraw* second_tournament;      // selected second parent, crossover only
    bool hall_of_fame_updated;                    // child became the best of its complexity
    std::size_t island = 0;                       // island of the parent; population and indices refer to it
};

// State after initialization (iterations == 0) and after each completed iteration,
// plus a final snapshot when a stopping rule ends an iteration early.
struct IterationSnapshot {
    std::size_t iterations;   // completed iterations
    std::size_t offspring;    // offspring created so far
    double seconds;
    const std::vector<Candidate>& population;  // all islands, one after another
    std::vector<Candidate> front;         // current Pareto front (train loss)
    std::vector<Candidate> hall_of_fame;  // best member of every complexity seen, ascending complexity
};

// Optional hooks for tracing and visualization. They consume no random numbers, so a run
// with observers gives the same result as a run without them.
struct SearchObserver {
    std::function<void(const OffspringEvent&)> on_offspring;
    std::function<void(const IterationSnapshot&)> on_iteration;
};

// ---------------------------------------------------------------- search configuration

// Relative frequencies of mutation kinds; kinds that cannot be applied to a tree are skipped.
struct MutationWeights {
    double perturb_constant = 2;
    double change_operator = 2;
    double replace_leaf = 2;
    double replace_subtree = 1;
    double insert_node = 3;
    double delete_node = 2;
};

struct SearchOptions {
    // Operator and loss names refer to FunctionRegistry entries: custom functions registered
    // there are used by the search without changing its code.
    std::vector<std::string> unary_operators;
    std::vector<std::string> binary_operators = names({Operator::add, Operator::subtract, Operator::multiply,
                                                       Operator::divide});
    std::vector<std::string> variables;  // allowed variables; empty: all dataset features
    std::string loss = name(Loss::mse);
    Constraints constraints;
    // With a template only the learned subtree evolves: operators, `variables` and `constraints`
    // apply to it, while the outer part may use any dataset feature and registered function.
    // Results hold complete expressions (outer with the subtree); observers see learned subtrees.
    std::optional<ExpressionTemplate> expression_template;

    std::size_t population_size = 32;  // members of each island
    // Island model, as in PySR: `populations` islands evolve in turn and share one hall of fame.
    // After each of its iterations an island replaces migration_fraction of its members by copies
    // of random Pareto-front entries, so a structure found on one island reaches the others.
    // populations = 1 is the plain single-population search (no migration).
    std::size_t populations = 4;
    double migration_fraction = 0.05;
    std::size_t iterations = 40;  // one iteration creates population_size offspring on every island
    std::uint64_t seed = 0;
    std::optional<double> time_limit_seconds;  // wall-clock budget of the evolution
    std::optional<double> target_loss;         // stop once the best train loss is <= target

    std::size_t tournament_size = 8;
    double tournament_win_probability = 0.7;  // the k-th best wins with p(1-p)^k
    double crossover_probability = 0.2;
    MutationWeights mutation_weights;
    std::size_t max_attempts = 10;      // proposals per offspring before keeping the parent
    std::size_t initial_max_size = 7;   // also caps the size of a newly grown subtree
    double constant_scale = 1;          // new constants are drawn from N(0, constant_scale^2)
    double optimize_probability = 0.15; // chance to optimize constants of an offspring
    // Adaptive parsimony, as in PySR: tournaments rank members by
    // train_loss * exp(parsimony_scaling * share of the member's complexity in the population),
    // so over-represented sizes lose and the population does not drift to max_size. 0 = plain loss.
    double parsimony_scaling = 10;
    // Simplify every offspring (see sr::simplify) before it is evaluated.
    bool simplify = true;
    ConstantOptimizationOptions optimization;
    // Model selection: the least complex Pareto entry whose selection loss is
    // <= max(min_loss * (1 + selection_tolerance), 1e-12 * loss of the simplest entry).
    // The second term treats round-off-level losses as equal. Validation loss is used when available.
    double selection_tolerance = 0.05;
    SearchObserver observer;
};

// Throws std::invalid_argument describing the first inconsistent option.
void validate(const SearchOptions& options, const FunctionRegistry& functions, const Dataset& train);

} // namespace sr
