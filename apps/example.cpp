#include "common/cli.hpp"
#include "sr/expression.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>

using sr::Operator;

int main(int argc, char** argv) {
    const std::string usage = "Usage: sr_example [SPRING_CSV]\n";
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv), {});
        if (args.positional().size() > 1) throw cli::UsageError("Too many arguments");
        std::istringstream sample("x,y\n-1,-1.75\n0,0.75\n1,3.25\n");
        const auto dataset = args.positional().size() == 1 ? sr::read_csv(std::filesystem::path(args.positional(0))) : sr::read_csv(sample);
        sr::FunctionRegistry functions;
        using E = sr::Expression;
        const auto formula = E::binary(Operator::add,
            E::binary(Operator::multiply, E::constant(2.5), E::variable("x")), E::constant(0.75));
        const auto predictions = sr::predict(formula, functions, dataset);
        std::cout << "Formula: " << formula.to_string()
                  << "\nTree:\n" << formula.to_tree()
                  << "\nNodes: " << formula.size() << ", depth: " << formula.depth()
                  << "\nRows: " << predictions.size()
                  << "\nMSE: " << sr::mean_loss(predictions, dataset.targets, functions.loss(sr::Loss::mse))
                  << "\nMAE: " << sr::mean_loss(predictions, dataset.targets, functions.loss(sr::Loss::mae)) << '\n';
    });
}
