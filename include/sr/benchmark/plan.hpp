#pragma once

// The frozen run list of a C++/PySR comparison (plan.csv). Both systems read the same plan.
#include "sr/problems.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sr::benchmark {

struct PlanRow {
    std::string problem, variant;
    std::uint64_t seed = 0;
    double budget = 0;  // seconds of search
    std::size_t max_size = 0, max_depth = 0;
    std::vector<std::string> binary, unary;
    double target_loss = 0;  // for the time-to-target measurement

    std::string run() const { return problem + "_" + variant + "_s" + std::to_string(seed); }
};

// One row per law, noise level and seed. The target loss is 1e-10 * Var(y) without noise and
// 1.5 * sigma^2 with noise, sigma recomputed from the clean training data as sr_generate does.
void write_plan(const std::filesystem::path& data, const std::filesystem::path& path, double budget,
                const std::vector<std::size_t>& seeds, Suite suite);
std::vector<PlanRow> read_plan(const std::filesystem::path& path);

} // namespace sr::benchmark
