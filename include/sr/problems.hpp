#pragma once

// Synthetic physical laws used as benchmark problems: definitions, sampling and noise.

#include "sr/dataset.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

// A benchmark suite: its laws and noise levels. Dataset files are named LAW_VARIANT_SPLIT.csv with
// SPLIT in {train, validation, test}; the "clean" variant is noiseless and shares its inputs with
// the noisy ones.
enum class Suite { main, extended };
Suite parse_suite(std::string_view name);  // "main" or "extended"
std::vector<PhysicalProblem> problems(Suite suite);

struct NoiseLevel {
    std::string variant;  // clean, noisy (1%), noisy10 (10%, extended suite only)
    double level;         // sigma = level * std(clean training targets)
};
std::vector<NoiseLevel> noise_levels(Suite suite);

std::filesystem::path dataset_file(const std::filesystem::path& directory, const std::string& problem,
                                   const std::string& variant, const std::string& split);
// Writes every dataset of the suite and manifest.csv (seeds and sigma per file, see data/SPEC.md).
// Returns the number of CSV files written.
std::size_t write_datasets(const std::filesystem::path& directory, std::uint64_t seed, Suite suite);

Dataset generate_data(const PhysicalProblem& problem, std::size_t rows, std::uint64_t seed);
double target_standard_deviation(const Dataset& dataset);
Dataset with_noise(const Dataset& clean, double sigma, std::uint64_t seed);

} // namespace sr
