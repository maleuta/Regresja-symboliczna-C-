// Demonstrates a fixed template with one learned subtree and an explicit list of allowed variables.
#include "common/cli.hpp"
#include "sr/problems.hpp"
#include "sr/search.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

using sr::Operator;

namespace {

using E = sr::Expression;

void names_of(const E& expression, std::set<std::string>& output) {
    if (expression.kind() == E::Kind::variable) output.insert(expression.name());
    for (const auto& child : expression.children()) names_of(child, output);
}

// Runs one templated search and checks its invariants on every returned candidate.
void run(const std::string& title, const sr::PhysicalProblem& problem, sr::SearchOptions options) {
    const auto train = sr::generate_data(problem, 256, 20261130);
    const auto validation = sr::generate_data(problem, 128, 20261131);
    const auto test = sr::generate_data(problem, 256, 20261132);
    sr::FunctionRegistry functions;
    const auto& shape = *options.expression_template;
    std::cout << title << "\n  template: " << shape.outer.to_string() << "   (" << shape.placeholder
              << " is learned)\n  allowed variables in " << shape.placeholder << ":";
    for (const auto& name : options.variables) std::cout << ' ' << name;
    std::cout << '\n';

    const auto result = sr::fit(train, validation, options, functions);
    const sr::Variation variation(options, options.variables);
    for (const auto* group : {&result.hall_of_fame, &result.population}) {
        for (const auto& candidate : *group) {
            const auto learned = shape.match(candidate.expression);
            if (!learned || !variation.admissible(*learned)) {
                throw std::logic_error("Template invariant violated by " + candidate.expression.to_string());
            }
        }
    }
    const auto learned = *shape.match(result.best.expression);
    std::set<std::string> used;
    names_of(learned, used);
    const double test_mse =
        sr::mean_loss(sr::predict(result.best.expression, functions, test), test.targets, functions.loss(sr::Loss::mse));
    std::cout << "  learned " << shape.placeholder << " = " << learned.to_string() << "\n  model     = "
              << result.best.expression.to_string() << "\n  variables used in " << shape.placeholder << ":";
    for (const auto& name : used) std::cout << ' ' << name;
    std::cout << "\n  test MSE  = " << test_mse << "\n  outer structure kept by all " << result.hall_of_fame.size()
              << " front entries and " << result.population.size() << " population members\n\n";
}

} // namespace

int main(int argc, char** argv) {
    const std::string usage = "Usage: sr_template\n";
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv), {});
        if (args.positional().size() > 0) throw cli::UsageError("Too many arguments");
        const auto problems = sr::physical_problems();
        sr::SearchOptions base;
        base.constraints.max_size = 9;
        base.iterations = 40;
        base.seed = 2;

        // Known kinematics v0*t, unknown gravity term learned from t only.
        auto projectile = base;
        projectile.expression_template =
            sr::ExpressionTemplate{E::binary(Operator::add, E::binary(Operator::multiply, E::variable("v0"), E::variable("t")), E::variable("f"))};
        projectile.variables = {"t"};
        run("Projectile, y = v0*t + f(t):", problems[1], projectile);

        // Known amplitude and cosine shape, unknown phase function learned from t.
        auto oscillator = base;
        oscillator.unary_operators = {};
        oscillator.expression_template =
            sr::ExpressionTemplate{E::binary(Operator::multiply, E::constant(1.5), E::unary(Operator::cos, E::variable("f")))};
        oscillator.variables = {"t"};
        run("Oscillator, y = 1.5*cos(f(t)):", problems[2], oscillator);
    });
}
