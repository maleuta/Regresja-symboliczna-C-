#pragma once

// Single-population symbolic regression search. Including this header gives the whole search API:
// options (options.hpp), variation (variation.hpp), constant optimization (optimize.hpp),
// simplification (simplify.hpp) and expression templates (expression_template.hpp).
#include "sr/expression_template.hpp"
#include "sr/optimize.hpp"
#include "sr/options.hpp"
#include "sr/simplify.hpp"
#include "sr/variation.hpp"

#include <iosfwd>
#include <string>
#include <vector>

namespace sr {

// ---------------------------------------------------------------- search result

enum class StopReason { iterations, time_limit, target_loss };
std::string to_string(StopReason reason);

struct SearchStatistics {
    std::size_t iterations = 0;          // completed iterations
    std::size_t offspring = 0;           // created offspring
    std::size_t loss_evaluations = 0;    // train-loss computations, including constant optimization
    std::size_t failed_evaluations = 0;  // evaluations with undefined arithmetic (loss = +inf)
    std::size_t inadmissible_proposals = 0;
    std::size_t rejected_offspring = 0;  // no admissible proposal: parent copy kept
    double seconds = 0;
    StopReason stop_reason = StopReason::iterations;
};

struct SearchResult {
    std::vector<Candidate> hall_of_fame;  // Pareto front, ascending complexity, decreasing train loss
    Candidate best;                       // selected model, see SearchOptions::selection_tolerance
    std::vector<Candidate> population;    // final population
    SearchStatistics statistics;
};

// Single-population regularized evolution. Deterministic for a fixed seed and standard library
// unless a time limit stops it. Throws std::invalid_argument for invalid options or data.
SearchResult fit(const Dataset& train, const SearchOptions& options, const FunctionRegistry& functions);
SearchResult fit(const Dataset& train, const Dataset& validation, const SearchOptions& options,
                 const FunctionRegistry& functions);

// CSV columns: complexity,train_loss,validation_loss,selected,expression (expression quoted).
void write_hall_of_fame_csv(std::ostream& output, const SearchResult& result);

} // namespace sr
