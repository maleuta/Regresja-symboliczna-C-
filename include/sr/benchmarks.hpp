#pragma once

#include "sr/dataset.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <utility>

namespace sr {

struct PhysicalProblem {
    std::string name;
    std::vector<std::string> feature_names;
    std::vector<std::pair<double, double>> ranges;
    std::function<double(std::span<const double>)> target;
    // Search settings of the benchmark for this law (binary operators are always + - * /).
    std::vector<std::string> unary_operators{};
    std::size_t max_size = 20;
    std::size_t max_depth = 8;
    std::string formula{};  // the law in plain text, for reports
};

// The three laws of the planned 36-run comparison.
std::vector<PhysicalProblem> physical_problems();
// Nine further laws of increasing difficulty (several variables, sqrt/exp/sin, longer
// formulas) for the extended comparison. Search limits: size 25, depth 10.
std::vector<PhysicalProblem> extended_problems();
Dataset generate_data(const PhysicalProblem& problem, std::size_t rows, std::uint64_t seed);
double target_standard_deviation(const Dataset& dataset);
Dataset with_noise(const Dataset& clean, double sigma, std::uint64_t seed);

} // namespace sr
