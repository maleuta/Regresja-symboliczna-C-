#include "sr/benchmark/scoring.hpp"

#include "sr/text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace sr::benchmark {

namespace fs = std::filesystem;

double median(std::vector<double> values) {
    if (values.empty()) return std::numeric_limits<double>::quiet_NaN();
    std::sort(values.begin(), values.end());
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

double variance(const std::vector<double>& values) {
    double mean = 0;
    for (const double value : values) mean += value;
    mean /= static_cast<double>(values.size());
    double sum = 0;
    for (const double value : values) sum += (value - mean) * (value - mean);
    return sum / static_cast<double>(values.size());
}

Score score(const std::string& system, const PlanRow& row, const fs::path& data, const fs::path& results) {
    using text::parse_double;
    Score result{system, row.run(), row.problem, row.variant, "missing", "", "", row.seed};
    const auto directory = results / system / row.run();
    if (!fs::exists(directory / "summary.csv")) return result;
    const auto summary = text::read_table(directory / "summary.csv").at(0);
    result.status = summary.at("status");
    result.equation = summary.at("equation");
    if (result.status != "ok") return result;
    result.complexity = text::parse_size(summary.at("complexity"));
    result.train = parse_double(summary.at("train_mse"));
    result.validation = parse_double(summary.at("validation_mse"));
    result.seconds = parse_double(summary.at("search_s"));
    result.stop_reason = summary.at("stop_reason");
    if (!summary.at("time_to_target_s").empty()) result.time_to_target = parse_double(summary.at("time_to_target_s"));

    // The noiseless test file has the same inputs as the noisy one: predictions are also
    // compared with the true law.
    const auto test = read_csv(dataset_file(data, row.problem, row.variant, "test"));
    const auto truth = read_csv(dataset_file(data, row.problem, "clean", "test"));
    const auto predictions = read_csv(directory / "predictions.csv", "prediction");
    if (predictions.targets.size() != test.targets.size()) throw std::runtime_error("Prediction count differs: " + row.run());
    double test_sum = 0, truth_sum = 0, noise_sum = 0;
    for (std::size_t i = 0; i < test.targets.size(); ++i) {
        noise_sum += (test.targets[i] - truth.targets[i]) * (test.targets[i] - truth.targets[i]);
        if (std::abs(predictions.inputs[i][0] - test.targets[i]) > 1e-9 * (1 + std::abs(test.targets[i]))) {
            throw std::runtime_error("Prediction rows are not in test order: " + row.run());
        }
        const double prediction = predictions.targets[i];
        test_sum += (prediction - test.targets[i]) * (prediction - test.targets[i]);
        truth_sum += (prediction - truth.targets[i]) * (prediction - truth.targets[i]);
    }
    const auto rows = static_cast<double>(test.targets.size());
    result.test = test_sum / rows;
    result.truth_nmse = truth_sum / rows / variance(truth.targets);
    if (!std::isfinite(result.test)) {
        result.status = "invalid_test";
        return result;
    }
    const double noise_share = noise_sum / rows / variance(truth.targets);
    result.recovered = result.truth_nmse <= recovery_threshold + recovery_noise_share * noise_share;
    return result;
}

std::vector<Score> score_all(const std::vector<PlanRow>& plan, const fs::path& data, const fs::path& results) {
    std::vector<Score> scores;
    for (const auto& system : systems) {
        for (const auto& row : plan) scores.push_back(score(system, row, data, results));
    }
    return scores;
}

Group summarize(const std::vector<Score>& scores, const std::string& system, const std::string& problem,
                const std::string& variant) {
    Group group;
    for (const auto& s : scores) {
        if (s.system != system || (!problem.empty() && s.problem != problem) || (!variant.empty() && s.variant != variant)) continue;
        ++group.runs;
        if (s.status != "ok") continue;
        ++group.ok;
        group.recovered += s.recovered;
        group.test.push_back(s.test);
        group.complexity.push_back(static_cast<double>(s.complexity));
        if (std::isfinite(s.time_to_target)) {
            ++group.reached;
            // With strong noise an approximate formula can also reach the target loss, so the
            // time to target is summarized only over runs whose final formula recovered the law.
            if (s.recovered) group.time_to_target.push_back(s.time_to_target);
        }
    }
    return group;
}

namespace {

// +1 when C++ wins the pair, -1 when PySR wins, 0 for a tie; `quality` marks a win by recovery.
int winner(const Score& cpp, const Score& pysr, bool& quality) {
    quality = false;
    const bool cpp_ok = cpp.status == "ok" && cpp.recovered, pysr_ok = pysr.status == "ok" && pysr.recovered;
    if (cpp_ok != pysr_ok) {
        quality = true;
        return cpp_ok ? 1 : -1;
    }
    if (cpp_ok) {
        const bool a = std::isfinite(cpp.time_to_target), b = std::isfinite(pysr.time_to_target);
        if (a && b) {
            if (cpp.time_to_target * 1.1 < pysr.time_to_target) return 1;
            if (pysr.time_to_target * 1.1 < cpp.time_to_target) return -1;
            return 0;
        }
        return a == b ? 0 : (a ? 1 : -1);
    }
    if (cpp.status == "ok" && pysr.status == "ok") {
        if (cpp.truth_nmse * 2 < pysr.truth_nmse) return 1;
        if (pysr.truth_nmse * 2 < cpp.truth_nmse) return -1;
        return 0;
    }
    if (cpp.status == "ok" || pysr.status == "ok") {
        quality = true;
        return cpp.status == "ok" ? 1 : -1;
    }
    return 0;
}

} // namespace

HeadToHead head_to_head(const std::vector<Score>& scores) {
    HeadToHead result;
    for (const auto& s : scores) {
        if (s.system != "cpp") continue;
        const auto other = std::find_if(scores.begin(), scores.end(), [&](const Score& o) {
            return o.system == "pysr" && o.run == s.run;
        });
        if (other == scores.end()) continue;
        if (std::find(result.keys.begin(), result.keys.end(), s.variant) == result.keys.end()) result.keys.push_back(s.variant);
        bool quality = false;
        const int won = winner(s, *other, quality);
        for (const auto& key : {s.variant, std::string("all")}) {
            auto& t = result.tallies[key];
            ++t.pairs;
            if (won > 0) ++t.cpp;
            if (won < 0) ++t.pysr;
            if (won == 0) ++t.ties;
            if (quality && won > 0) ++t.cpp_quality;
            if (quality && won < 0) ++t.pysr_quality;
        }
    }
    result.keys.push_back("all");
    return result;
}

double sign_test(std::size_t wins, std::size_t losses) {
    const std::size_t n = wins + losses, k = std::min(wins, losses);
    if (n == 0) return 1.0;
    double tail = 0;
    for (std::size_t i = 0; i <= k; ++i) {
        tail += std::exp(std::lgamma(static_cast<double>(n) + 1) - std::lgamma(static_cast<double>(i) + 1) -
                         std::lgamma(static_cast<double>(n - i) + 1) - static_cast<double>(n) * std::log(2.0));
    }
    return std::min(1.0, 2 * tail);
}

} // namespace sr::benchmark
