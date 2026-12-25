#pragma once

// Timed C++ runs of a plan and the expression-evaluation microbenchmark.
#include "sr/benchmark/plan.hpp"
#include "sr/search.hpp"

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sr::benchmark {

// Shard K/N runs the plan rows with index % N == K, so that N pinned processes share a plan.
struct Shard {
    std::size_t index = 0, count = 1;
};
Shard parse_shard(std::string_view text);  // "K/N"

// NAME=VALUE override of a search setting for ablation studies (population, populations, migration, parsimony, simplify,
// optimize, crossover, tournament, win_probability, optimizer, optimizer_evaluations, vector_math).
void apply_setting(SearchOptions& options, const std::string& setting);

struct RunSelection {
    std::optional<std::string> only;  // a single run name, e.g. spring_clean_s0
    Shard shard;
    std::vector<std::string> settings;  // apply_setting overrides
};

// Each run writes OUTPUT/RUN/summary.csv (same columns as baseline/run_pysr.py), predictions.csv
// and hall_of_fame.csv. A failing run keeps a summary with status "failed" and the message.
// Progress (one line per run) goes to `log`.
void run_cpp(const std::vector<PlanRow>& plan, const std::filesystem::path& data, const std::filesystem::path& output,
             const RunSelection& selection, std::ostream& log);

// Time Evaluator::predict on the three true main-suite formulas; one CSV row per formula.
void run_microbenchmark(const std::filesystem::path& data, const std::filesystem::path& output, double seconds,
                        std::ostream& log);

} // namespace sr::benchmark
