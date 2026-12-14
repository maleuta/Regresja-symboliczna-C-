// Demonstrates expression templates: a fixed outer structure with one learned subtree that may
// use only an explicit list of variables.
#include "sr/benchmarks.hpp"
#include "sr/search.hpp"

#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {

void collect_variables(const sr::Expression& node, std::set<std::string>& output) {
    if (node.kind() == sr::Expression::Kind::variable) output.insert(node.name());
    for (const auto& child : node.children()) collect_variables(child, output);
}

std::string join(const std::set<std::string>& names) {
    std::string text;
    for (const auto& name : names) text += (text.empty() ? "" : ", ") + name;
    return text.empty() ? "(none)" : text;
}

// Runs one template search and verifies its invariants; returns false if any is violated.
bool demonstrate(const std::string& title, const sr::Dataset& train, const sr::Dataset& validation,
                 const sr::SearchOptions& options) {
    const auto& tmpl = *options.expression_template;
    sr::FunctionRegistry functions;
    const auto result = sr::fit(train, validation, options, functions);
    const auto allowed = options.variables.empty() ? train.feature_names : options.variables;
    const std::set<std::string> allowed_set(allowed.begin(), allowed.end());
    const auto learned_limits = sr::subtree_constraints(options);
    std::cout << "== " << title << " ==\nStructure: " << tmpl.structure.to_string() << "   (placeholder "
              << tmpl.placeholder << ")\nLearned subtree: variables {" << join(allowed_set) << "}, max size "
              << learned_limits.max_size << ", max depth " << learned_limits.max_depth << "\n\n";
    sr::write_hall_of_fame_csv(std::cout, result);

    const sr::Variation variation(options, allowed);
    std::size_t checked = 0, violations = 0;
    auto members = result.population;
    members.insert(members.end(), result.hall_of_fame.begin(), result.hall_of_fame.end());
    for (const auto& member : members) {
        ++checked;
        if (!tmpl.matches(member.expression)) { ++violations; continue; }
        const auto learned = tmpl.learned_part(member.expression);
        std::set<std::string> used;
        collect_variables(learned, used);
        bool ok = variation.admissible(learned) && sr::satisfies(member.expression, options.constraints);
        for (const auto& name : used) ok = ok && allowed_set.contains(name);
        violations += !ok;
    }
    const auto learned = tmpl.learned_part(result.best.expression);
    std::set<std::string> used;
    collect_variables(learned, used);
    std::cout << "Selected: " << result.best.expression.to_string() << "\nLearned part: " << learned.to_string()
              << "  (uses " << join(used) << ")\nValidation mse: " << *result.best.validation_loss
              << "\nMembers and hall-of-fame entries keeping the structure and variable list: "
              << checked - violations << " of " << checked << "\n\n";
    return violations == 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 1 && argc != 3) throw std::invalid_argument("Usage: sr_template [PROJECTILE_TRAIN VALIDATION]");
        const auto projectile = sr::physical_problems()[1];
        const auto train = argc == 3 ? sr::read_csv(std::filesystem::path(argv[1])) : sr::generate_data(projectile, 256, 20261130);
        const auto validation = argc == 3 ? sr::read_csv(std::filesystem::path(argv[2])) : sr::generate_data(projectile, 128, 20261131);

        // Known initial-velocity term, learned gravity term that may depend on time only.
        sr::SearchOptions options;
        options.expression_template = sr::ExpressionTemplate{sr::parse_expression("+(*(v0, t), f)"), "f"};
        options.variables = {"t"};
        options.iterations = 40;
        options.seed = 1;
        bool ok = demonstrate("Projectile: h = v0*t + f(t)", train, validation, options);

        // Fixed amplitude, learned phase: the constant 1.5 of the structure is never optimized.
        const auto oscillator = sr::physical_problems()[2];
        sr::SearchOptions wave;
        wave.unary_operators = {"cos"};
        wave.expression_template = sr::ExpressionTemplate{sr::parse_expression("*(1.5, cos(f))"), "f"};
        wave.constraints.arguments["cos"] = {7, std::nullopt};
        wave.iterations = 40;
        wave.seed = 1;
        ok = demonstrate("Oscillator: x = 1.5*cos(f(t)), cos argument <= 7 nodes", sr::generate_data(oscillator, 256, 20261132),
                         sr::generate_data(oscillator, 128, 20261133), wave) && ok;
        if (!ok) throw std::logic_error("A template invariant was violated");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
