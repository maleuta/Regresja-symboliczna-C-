#include "common/cli.hpp"
#include "sr/expression.hpp"
#include "sr/search.hpp"

#include <cmath>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using sr::Operator;

int main(int argc, char** argv) {
    const std::string usage = "Usage: sr_custom [PROJECTILE_CSV]\n";
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv), {});
        if (args.positional().size() > 1) throw cli::UsageError("Too many arguments");
        std::istringstream sample("t,v0,y\n0.5,12,4.79\n1,15,10.12\n2,20,20.35\n");
        const auto dataset = args.positional().size() == 1 ? sr::read_csv(std::filesystem::path(args.positional(0))) : sr::read_csv(sample);

        // User functions are registered once by name; trees refer to them like built-in operators.
        sr::FunctionRegistry functions;
        functions.add_unary("cosh", [](double x) { return std::cosh(x); });
        functions.add_binary("hypot", [](double a, double b) { return std::hypot(a, b); });
        functions.add_loss("huber", [](double prediction, double target) {
            constexpr double delta = 1.0;
            const double error = std::abs(prediction - target);
            return error <= delta ? 0.5 * error * error : delta * (error - 0.5 * delta);
        });
        std::cout << "Registered: unary cosh, binary hypot, loss huber\n";

        using E = sr::Expression;
        const auto magnitude = E::binary("hypot", E::binary(Operator::multiply, E::constant(3), E::variable("x")), E::constant(4));
        const std::vector<std::string> names{"x"};
        std::cout << "\nCustom binary: " << magnitude.to_string() << "\n" << magnitude.to_tree()
                  << "x = 1 -> " << sr::evaluate(magnitude, functions, names, std::vector<double>{1}) << '\n';

        try {
            sr::evaluate(E::unary("cosh", E::constant(1000)), functions, {}, {});
        } catch (const std::domain_error& error) {
            std::cout << "\nCustom unary cosh(1000) rejected: " << error.what() << '\n';
        }
        try {
            functions.add_loss("huber", [](double, double) { return 0.0; });
        } catch (const std::invalid_argument& error) {
            std::cout << "Duplicate loss rejected: " << error.what() << '\n';
        }

        const auto projectile = E::binary(Operator::subtract, E::binary(Operator::multiply, E::variable("v0"), E::variable("t")),
                                          E::binary(Operator::multiply, E::constant(4.905), E::unary(Operator::square, E::variable("t"))));
        const auto predictions = sr::predict(projectile, functions, dataset);
        std::cout << "\nProjectile: " << projectile.to_string() << "\nRows: " << predictions.size()
                  << "\nMSE:   " << sr::mean_loss(predictions, dataset.targets, functions.loss(sr::Loss::mse))
                  << "\nMAE:   " << sr::mean_loss(predictions, dataset.targets, functions.loss(sr::Loss::mae))
                  << "\nHuber: " << sr::mean_loss(predictions, dataset.targets, functions.loss("huber")) << '\n';

        // The search refers to operators and losses by name only: the custom hypot and Huber
        // loss registered above are used without any change to the search loop.
        sr::Dataset forces{{"Fx", "Fy"}, {}, {}};
        sr::Random random(2026);
        std::uniform_real_distribution<double> component(-3, 3);
        for (int i = 0; i < 128; ++i) {
            const double fx = component(random), fy = component(random);
            forces.inputs.push_back({fx, fy});
            forces.targets.push_back(std::hypot(fx, fy));  // resultant of perpendicular forces
        }
        sr::SearchOptions options;
        options.binary_operators = sr::names({Operator::add, Operator::subtract, Operator::multiply});
        options.binary_operators.push_back("hypot");  // the custom operator registered above
        options.unary_operators = {"cosh"};
        options.loss = "huber";
        options.iterations = 15;
        const auto result = sr::fit(forces, options, functions);
        std::cout << "\nSearch for |F| from (Fx, Fy) with binary [+, -, *, hypot], unary [cosh], loss huber\n";
        sr::write_hall_of_fame_csv(std::cout, result);
        std::cout << "Selected: " << result.best.expression.to_string() << " (Huber loss "
                  << result.best.train_loss << ")\nUndefined candidates rejected: "
                  << result.statistics.failed_evaluations << '\n';
    });
}
