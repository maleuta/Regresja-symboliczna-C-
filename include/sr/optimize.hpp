#pragma once

// Optimization of the constants of a fixed expression tree.
#include "sr/expression.hpp"
#include <cstddef>
#include <functional>
#include <span>

namespace sr {

// ---------------------------------------------------------------- constant optimization

struct ConstantOptimizationOptions {
    // coordinate: coordinate search with a parabolic step (below). bfgs: quasi-Newton BFGS with
    // central-difference gradients and a backtracking line search (as PySR uses BFGS), followed by
    // the coordinate search for any evaluations left; better for coupled nonlinear constants.
    enum class Method { coordinate, bfgs };
    Method method = Method::bfgs;
    std::size_t max_evaluations = 200;  // objective calls, including the starting point
    double initial_step = 0.5;         // first step for constant c is initial_step * max(1, |c|)
    double min_step = 1e-10;           // relative step below which a coordinate is converged
};

struct OptimizedExpression {
    Expression expression;
    double loss;
    std::size_t evaluations;
};

// Coordinate search over the constants of a fixed tree. For each constant c_i in turn it
// evaluates c_i + h_i and c_i - h_i and, when the three losses are convex, the vertex of the
// parabola through them (exact for a coefficient entering linearly under MSE). The best point
// is accepted and h_i becomes the length of the move; without improvement h_i is halved.
// The objective may return +infinity for inadmissible or undefined candidates.
OptimizedExpression optimize_constants(const Expression& expression,
                                       const std::function<double(const Expression&)>& objective,
                                       const ConstantOptimizationOptions& options = {});

// The same search with an objective of the constant values (in the order of
// Expression::constants()), so that a caller can evaluate a trial without building a new tree
// (see Evaluator::compile/run). Gives the same result as optimize_constants for an objective
// equal to objective(expression.with_constants(values)).
using ConstantObjective = std::function<double(std::span<const double>)>;
OptimizedExpression optimize_constant_values(const Expression& expression, const ConstantObjective& objective,
                                             const ConstantOptimizationOptions& options = {});

} // namespace sr
