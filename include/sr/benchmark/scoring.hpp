#pragma once

// Scoring of both systems from their exported test predictions, by the same code.
#include "sr/benchmark/plan.hpp"

#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace sr::benchmark {

inline const std::vector<std::string> systems{"cpp", "pysr"};

// A law counts as recovered when the NMSE of the test predictions against the noiseless targets is
// <= recovery_threshold + recovery_noise_share * (noise variance / target variance). The second
// term allows the estimation error of fitted constants under noise; without noise the bound is 1e-5.
inline constexpr double recovery_threshold = 1e-5;
inline constexpr double recovery_noise_share = 0.1;

struct Score {
    std::string system, run, problem, variant, status, equation, stop_reason;
    std::uint64_t seed = 0;
    std::size_t complexity = 0;
    double train = NAN, validation = NAN, test = NAN, truth_nmse = NAN, seconds = NAN, time_to_target = NAN;
    bool recovered = false;
};

// Reads RESULTS/SYSTEM/RUN/summary.csv and predictions.csv; status "missing" when absent.
Score score(const std::string& system, const PlanRow& row, const std::filesystem::path& data,
            const std::filesystem::path& results);
std::vector<Score> score_all(const std::vector<PlanRow>& plan, const std::filesystem::path& data,
                             const std::filesystem::path& results);

double median(std::vector<double> values);  // NaN for no values
double variance(const std::vector<double>& values);

// Runs of one system, optionally restricted to a law and/or a noise variant (empty = all).
struct Group {
    std::size_t runs = 0, ok = 0, recovered = 0, reached = 0;
    std::vector<double> test, complexity, time_to_target;  // time to target only of recovered runs
};
Group summarize(const std::vector<Score>& scores, const std::string& system, const std::string& problem,
                const std::string& variant);

// Paired runs (same law, noise and seed). A system wins when it alone recovered the law; when both
// did, the one that reached the target loss at least 10% sooner (or alone) wins; when neither did,
// the one with at most half the NMSE against the truth wins. Otherwise a tie.
struct Tally {
    std::size_t pairs = 0, cpp = 0, pysr = 0, ties = 0, cpp_quality = 0, pysr_quality = 0;
};
struct HeadToHead {
    std::vector<std::string> keys;  // noise variants in plan order, then "all"
    std::map<std::string, Tally> tallies;
};
HeadToHead head_to_head(const std::vector<Score>& scores);
double sign_test(std::size_t wins, std::size_t losses);  // two-sided p over the decided pairs

} // namespace sr::benchmark
