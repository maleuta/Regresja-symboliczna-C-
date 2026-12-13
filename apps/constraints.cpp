// Demonstrates complexity limits: rule checks on hand-written trees and a constrained search.
#include "common/cli.hpp"
#include "sr/problems.hpp"
#include "sr/constraints.hpp"
#include "sr/search.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>

using sr::Operator;

int main(int argc, char** argv) {
    const std::string usage = "Usage: sr_constraints [PROJECTILE_TRAIN_CSV]\n";
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv), {});
        if (args.positional().size() > 1) throw cli::UsageError("Too many arguments");
        const auto train = args.positional().size() == 1 ? sr::read_csv(std::filesystem::path(args.positional(0)))
                                     : sr::generate_data(sr::physical_problems()[1], 256, 20261119);

        sr::SearchOptions options;
        options.binary_operators = sr::names({Operator::add, Operator::subtract, Operator::multiply, Operator::divide,
                                              Operator::power});
        options.unary_operators = sr::names({Operator::cos});
        options.constraints.max_size = 11;
        options.constraints.max_depth = 5;
        options.constraints.arguments[sr::name(Operator::power)] = {3, 1};   // like PySR constraints={"pow": (3, 1)}
        options.constraints.arguments[sr::name(Operator::cos)] = {3, std::nullopt};
        options.constraints.exponent = sr::ExponentLimit{.operator_name = sr::name(Operator::power), .max_abs_value = 3,
                                                         .constant_only = true, .integer_only = true};
        options.iterations = 60;
        options.seed = 1;

        std::cout << "Constraints: max_size 11, max_depth 5, pow arguments (3, 1), cos argument 3,\n"
                     "             pow exponent: constant integer with |e| <= 3\n\nRule checks:\n";
        using E = sr::Expression;
        const auto t = E::variable("t");
        const E examples[] = {
            E::binary(Operator::power, t, E::constant(2)),
            E::binary(Operator::power, t, E::constant(2.5)),
            E::binary(Operator::power, t, E::constant(4)),
            E::binary(Operator::power, t, t),
            E::binary(Operator::power, E::binary(Operator::add, t, E::binary(Operator::multiply, t, t)), E::constant(2)),
            E::unary(Operator::cos, E::binary(Operator::multiply, E::constant(2), E::binary(Operator::add, t, E::constant(1)))),
        };
        for (const auto& example : examples) {
            const auto message = sr::violation(example, options.constraints);
            std::cout << "  " << example.to_string() << " -> " << (message ? *message : "admissible") << '\n';
        }

        sr::FunctionRegistry functions;
        const auto result = sr::fit(train, options, functions);
        const sr::Variation variation(options, train.feature_names);
        std::size_t admissible = 0;
        for (const auto& member : result.population) admissible += variation.admissible(member.expression);
        for (const auto& entry : result.hall_of_fame) admissible += variation.admissible(entry.expression);
        const auto& stats = result.statistics;
        std::cout << "\nConstrained search on the projectile problem (" << stats.offspring << " offspring):\n";
        sr::write_hall_of_fame_csv(std::cout, result);
        std::cout << "Selected: " << result.best.expression.to_string()
                  << "\nInadmissible proposals rejected: " << stats.inadmissible_proposals
                  << "\nOffspring kept as a parent copy: " << stats.rejected_offspring
                  << "\nAdmissible members and hall-of-fame entries: " << admissible << " of "
                  << result.population.size() + result.hall_of_fame.size() << '\n';
        if (admissible != result.population.size() + result.hall_of_fame.size()) {
            throw std::logic_error("Search produced an inadmissible candidate");
        }
    });
}
