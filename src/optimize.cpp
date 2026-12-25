#include "sr/optimize.hpp"
#include "search_detail.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace sr {
using namespace detail;

// ---------------------------------------------------------------- constant optimization

OptimizedExpression optimize_constants(const Expression& expression,
                                       const std::function<double(const Expression&)>& objective,
                                       const ConstantOptimizationOptions& options) {
    require(static_cast<bool>(objective), "Constant optimization needs an objective");
    const ConstantObjective of_values = [&](std::span<const double> values) {
        return objective(expression.with_constants(values));
    };
    return optimize_constant_values(expression, of_values, options);
}

OptimizedExpression optimize_constant_values(const Expression& expression, const ConstantObjective& objective,
                                             const ConstantOptimizationOptions& options) {
    require(static_cast<bool>(objective), "Constant optimization needs an objective");
    require(options.max_evaluations >= 1, "Constant optimization needs at least one evaluation");
    require(std::isfinite(options.initial_step) && options.initial_step > 0 && std::isfinite(options.min_step) &&
                options.min_step > 0,
            "Constant optimization steps must be finite and positive");

    std::vector<double> values = expression.constants();
    Expression best_expression = expression;
    double best = objective(values);
    std::size_t evaluations = 1;
    if (values.empty()) return {std::move(best_expression), best, evaluations};

    if (options.method == ConstantOptimizationOptions::Method::bfgs) {
        const std::size_t n = values.size();
        const auto at = [&](const std::vector<double>& point) {
            if (evaluations >= options.max_evaluations) return infinity;
            for (const double value : point) {
                if (!std::isfinite(value)) return infinity;
            }
            ++evaluations;
            return objective(point);
        };
        // Central differences; a coordinate whose neighbourhood is undefined gets a zero slope.
        const auto gradient = [&](const std::vector<double>& point, std::vector<double>& output) {
            output.assign(n, 0);
            for (std::size_t i = 0; i < n && evaluations + 2 <= options.max_evaluations; ++i) {
                const double h = 1e-6 * std::max(1.0, std::abs(point[i]));
                auto plus = point, minus = point;
                plus[i] += h;
                minus[i] -= h;
                const double up = at(plus), down = at(minus);
                if (std::isfinite(up) && std::isfinite(down)) output[i] = (up - down) / (2 * h);
            }
        };
        std::vector<double> g, g_new, direction(n), inverse(n * n, 0);  // inverse Hessian approximation
        for (std::size_t i = 0; i < n; ++i) inverse[i * n + i] = 1;
        if (std::isfinite(best)) gradient(values, g);
        bool first = true;
        while (std::isfinite(best) && evaluations + 2 * n + 1 < options.max_evaluations) {
            double slope = 0, norm = 0;
            for (std::size_t i = 0; i < n; ++i) {
                direction[i] = 0;
                for (std::size_t j = 0; j < n; ++j) direction[i] -= inverse[i * n + j] * g[j];
                slope += direction[i] * g[i];
                norm += g[i] * g[i];
            }
            if (norm == 0) break;
            if (!(slope < 0)) {  // not a descent direction: restart from steepest descent
                std::fill(inverse.begin(), inverse.end(), 0.0);
                for (std::size_t i = 0; i < n; ++i) inverse[i * n + i] = 1, direction[i] = -g[i];
                slope = -norm;
            }
            // The first step is limited to the size of the constants; later ones use the curvature.
            double alpha = 1;
            if (first) {
                double scale = 0;
                for (const double value : values) scale = std::max(scale, std::abs(value));
                alpha = std::min(1.0, options.initial_step * std::max(1.0, scale) / std::sqrt(norm));
            }
            std::vector<double> trial(n);
            double loss = infinity;
            bool accepted = false;
            for (int backtrack = 0; backtrack < 20 && evaluations < options.max_evaluations; ++backtrack) {
                for (std::size_t i = 0; i < n; ++i) trial[i] = values[i] + alpha * direction[i];
                loss = at(trial);
                if (loss <= best + 1e-4 * alpha * slope) {
                    accepted = true;
                    break;
                }
                alpha *= 0.5;
            }
            if (!accepted) break;
            gradient(trial, g_new);
            std::vector<double> step(n), change(n);
            double curvature = 0;
            for (std::size_t i = 0; i < n; ++i) {
                step[i] = trial[i] - values[i];
                change[i] = g_new[i] - g[i];
                curvature += step[i] * change[i];
            }
            const double improvement = best - loss;
            values = trial;
            best = loss;
            g = g_new;
            if (curvature > 1e-300) {
                // H <- (I - r s y^T) H (I - r y s^T) + r s s^T with r = 1 / (y^T s)
                const double r = 1 / curvature;
                std::vector<double> hy(n, 0);
                double yhy = 0;
                for (std::size_t i = 0; i < n; ++i) {
                    for (std::size_t j = 0; j < n; ++j) hy[i] += inverse[i * n + j] * change[j];
                }
                for (std::size_t i = 0; i < n; ++i) yhy += change[i] * hy[i];
                for (std::size_t i = 0; i < n; ++i) {
                    for (std::size_t j = 0; j < n; ++j) {
                        inverse[i * n + j] += (1 + r * yhy) * r * step[i] * step[j] - r * (hy[i] * step[j] + step[i] * hy[j]);
                    }
                }
            }
            first = false;
            if (improvement <= 1e-15 * std::abs(best)) break;  // converged to round-off
        }
    }

    std::vector<double> steps(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) steps[i] = options.initial_step * std::max(1.0, std::abs(values[i]));

    const auto try_point = [&](std::size_t i, double value) -> double {
        if (!std::isfinite(value) || evaluations >= options.max_evaluations) return infinity;
        auto trial = values;
        trial[i] = value;
        ++evaluations;
        return objective(trial);
    };
    while (evaluations < options.max_evaluations) {
        bool active = false;
        for (std::size_t i = 0; i < values.size() && evaluations < options.max_evaluations; ++i) {
            const double scale = std::max(1.0, std::abs(values[i]));
            if (steps[i] < options.min_step * scale) continue;
            active = true;
            const double centre = values[i];
            const double up = try_point(i, centre + steps[i]);
            const double down = try_point(i, centre - steps[i]);
            double best_value = centre, best_loss = best;
            if (up < best_loss) best_value = centre + steps[i], best_loss = up;
            if (down < best_loss) best_value = centre - steps[i], best_loss = down;
            // Vertex of the parabola through (c-h, down), (c, best), (c+h, up).
            const double curvature = up - 2 * best + down;
            if (std::isfinite(curvature) && curvature > 0) {
                const double vertex = centre - steps[i] * (up - down) / (2 * curvature);
                if (vertex != centre) {
                    const double loss = try_point(i, vertex);
                    if (loss < best_loss) best_value = vertex, best_loss = loss;
                }
            }
            if (best_loss < best) {
                steps[i] = std::max(std::abs(best_value - centre), options.min_step * scale);
                values[i] = best_value;
                best = best_loss;
            } else {
                steps[i] *= 0.5;
            }
        }
        if (!active) break;
    }
    best_expression = expression.with_constants(values);
    return {std::move(best_expression), best, evaluations};
}

} // namespace sr
