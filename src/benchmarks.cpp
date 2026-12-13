#include "sr/benchmarks.hpp"

#include <cmath>
#include <random>
#include <stdexcept>

namespace sr {

std::vector<PhysicalProblem> physical_problems() {
    return {
        {"spring", {"x"}, {{-2, 2}},
            [](std::span<const double> x) { return 2.5 * x[0] + 0.75; }, {}, 20, 8, "2.5*x + 0.75"},
        {"projectile", {"t", "v0"}, {{0, 2}, {12, 20}},
            [](std::span<const double> x) { return x[1] * x[0] - 4.905 * x[0] * x[0]; }, {}, 20, 8,
            "v0*t - 4.905*t^2"},
        {"oscillator", {"t"}, {{0, 4}},
            [](std::span<const double> x) { return 1.5 * std::cos(2 * x[0] + 0.3); }, {"cos"}, 20, 8,
            "1.5*cos(2*t + 0.3)"}
    };
}

std::vector<PhysicalProblem> extended_problems() {
    using X = std::span<const double>;
    return {
        // Easy: rational laws of two or three variables.
        {"ideal_gas", {"n", "T", "V"}, {{1, 5}, {250, 400}, {1, 10}},
            [](X x) { return 8.314 * x[0] * x[1] / x[2]; }, {}, 25, 10, "p = 8.314*n*T/V"},
        {"lens", {"d1", "d2"}, {{1, 10}, {1, 10}},
            [](X x) { return x[0] * x[1] / (x[0] + x[1]); }, {}, 25, 10, "f = d1*d2/(d1 + d2)"},
        {"energy", {"m", "v", "h"}, {{1, 5}, {0, 10}, {0, 10}},
            [](X x) { return x[0] * (0.5 * x[1] * x[1] + 9.81 * x[2]); }, {}, 25, 10, "E = m*(v^2/2 + 9.81*h)"},
        // Medium: inverse square and one unary function.
        {"coulomb", {"q1", "q2", "r"}, {{1, 5}, {1, 5}, {0.5, 3}},
            [](X x) { return 8.99 * x[0] * x[1] / (x[2] * x[2]); }, {}, 25, 10, "F = 8.99*q1*q2/r^2"},
        {"range", {"v", "theta"}, {{5, 20}, {0.1, 1.4}},
            [](X x) { return x[0] * x[0] * std::sin(2 * x[1]) / 9.81; }, {"sin"}, 25, 10,
            "R = v^2*sin(2*theta)/9.81"},
        {"relativistic", {"m0", "v"}, {{1, 5}, {0, 0.9}},
            [](X x) { return x[0] / std::sqrt(1 - x[1] * x[1]); }, {"sqrt"}, 25, 10, "m = m0/sqrt(1 - v^2)"},
        // Hard: exponentials and long formulas.
        {"gaussian", {"x"}, {{-3, 3}},
            [](X x) { return 0.3989422804014327 * std::exp(-0.5 * x[0] * x[0]); }, {"exp"}, 25, 10,
            "p = exp(-x^2/2)/sqrt(2*pi)"},
        {"damped", {"t"}, {{0, 6}},
            [](X x) { return 2 * std::exp(-0.3 * x[0]) * std::cos(3 * x[0] + 0.5); }, {"exp", "cos"}, 25, 10,
            "x = 2*exp(-0.3*t)*cos(3*t + 0.5)"},
        {"resonance", {"F0", "w"}, {{1, 3}, {0.5, 3.5}},
            [](X x) {
                const double stiffness = 4 - x[1] * x[1], damping = 0.5 * x[1];
                return x[0] / std::sqrt(stiffness * stiffness + damping * damping);
            },
            {"sqrt", "square"}, 25, 10, "A = F0/sqrt((4 - w^2)^2 + (0.5*w)^2)"},
    };
}

Dataset generate_data(const PhysicalProblem& problem, std::size_t rows, std::uint64_t seed) {
    if (!problem.target || problem.feature_names.empty() || problem.feature_names.size() != problem.ranges.size()) {
        throw std::invalid_argument("Invalid physical problem definition");
    }
    for (const auto& [low, high] : problem.ranges) {
        if (!std::isfinite(low) || !std::isfinite(high) || low >= high || !std::isfinite(high - low)) {
            throw std::invalid_argument("Invalid sampling interval");
        }
    }
    std::mt19937_64 random(seed);
    Dataset dataset;
    dataset.feature_names = problem.feature_names;
    for (std::size_t i = 0; i < rows; ++i) {
        std::vector<double> row;
        for (const auto& [low, high] : problem.ranges) {
            row.push_back(std::uniform_real_distribution<double>(low, high)(random));
        }
        dataset.targets.push_back(problem.target(row));
        dataset.inputs.push_back(std::move(row));
    }
    dataset.validate();
    return dataset;
}

double target_standard_deviation(const Dataset& dataset) {
    dataset.validate();
    double mean = 0;
    double squared = 0;
    for (std::size_t i = 0; i < dataset.targets.size(); ++i) {
        const double delta = dataset.targets[i] - mean;
        mean += delta / static_cast<double>(i + 1);
        squared += delta * (dataset.targets[i] - mean);
    }
    const double deviation = std::sqrt(squared / static_cast<double>(dataset.targets.size()));
    if (!std::isfinite(deviation)) throw std::domain_error("Target variance overflow");
    return deviation;
}

Dataset with_noise(const Dataset& clean, double sigma, std::uint64_t seed) {
    clean.validate();
    if (!std::isfinite(sigma) || sigma < 0) throw std::invalid_argument("Invalid noise sigma");
    Dataset noisy = clean;
    if (sigma == 0) return noisy;
    std::mt19937_64 random(seed);
    std::normal_distribution<double> noise(0, sigma);
    for (auto& target : noisy.targets) target += noise(random);
    noisy.validate();
    return noisy;
}

} // namespace sr
