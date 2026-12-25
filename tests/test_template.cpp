// Tests for the expression parser, expression templates and allowed-variable lists.
#include "sr/problems.hpp"
#include "sr/search.hpp"
#include "sr/variation.hpp"
#include "test_util.hpp"

#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

using test::check;
using test::throws;
using E = sr::Expression;

void collect_variables(const E& node, std::set<std::string>& output) {
    if (node.kind() == E::Kind::variable) output.insert(node.name());
    for (const auto& child : node.children()) collect_variables(child, output);
}

std::set<std::string> variables_of(const E& expression) {
    std::set<std::string> output;
    collect_variables(expression, output);
    return output;
}

void parser_tests() {
    const auto f = E::binary("+", E::binary("*", E::constant(2.5), E::variable("x")), E::constant(0.75));
    check(sr::parse_expression("+(*(2.5, x), 0.75)") == f, "Parse a written expression");
    check(sr::parse_expression("  + ( * (2.5,x) ,0.75 ) ") == f, "Whitespace is ignored");
    check(sr::parse_expression("-(x, -1.5e-3)").children()[1].value() == -1.5e-3, "Signed constant in scientific notation");
    check(sr::parse_expression("-(x)").kind() == E::Kind::unary, "A minus sign followed by '(' is an operator");
    check(sr::parse_expression("cos(.5)").children()[0].value() == 0.5, "Leading decimal point");
    check(sr::parse_expression("v0").kind() == E::Kind::variable, "Variable with a digit");
    check(sr::parse_expression("+(*(2.5, x), 0.7500001)") != f, "Constants are compared exactly");
    check(sr::parse_expression("+(*(x, 2.5), 0.75)") != f, "Argument order matters");
    for (const char* bad : {"", "   ", "(x)", "x y", "+(x, y, z)", "*(x, ", "+(x, y))", "1e999", "1.2.3", "+()", "f(,x)"}) {
        throws([&] { sr::parse_expression(bad); });
    }

    // Round trip of every generated tree, including awkward constants.
    sr::SearchOptions options;
    options.unary_operators = {"sin", "cos", "square"};
    options.binary_operators = {"+", "-", "*", "/", "pow"};
    options.constraints.exponent = sr::ExponentLimit{.constant_only = false};
    options.constant_scale = 1e6;
    const sr::Variation variation(options, {"t", "v0", "x_1"});
    sr::Random random(3);
    for (int i = 0; i < 500; ++i) {
        const auto tree = variation.random_tree(random, 1 + static_cast<std::size_t>(i % 20));
        check(sr::parse_expression(tree.to_string()) == tree, "Round trip: " + tree.to_string());
    }
    const auto tiny = E::binary("*", E::constant(-4.9406564584124654e-324), E::constant(1.0 / 3.0));
    check(sr::parse_expression(tiny.to_string()) == tiny, "Denormal and repeating constants survive");
}

sr::ExpressionTemplate projectile_template() {
    // h = v0*t + f(t): the initial-velocity term is known, the gravity term is learned.
    return {sr::parse_expression("+(*(v0, t), f)"), "f"};
}

void template_api_tests() {
    const auto tmpl = projectile_template();
    const auto learned = sr::parse_expression("*(-4.5, square(t))");
    const auto full = tmpl.apply(learned);
    check(full.to_string() == "+(*(v0, t), *(-4.5, square(t)))", "Apply: " + full.to_string());
    check(tmpl.match(full) == learned, "Learned part is recovered");
    check(tmpl.match(tmpl.outer).has_value(), "The structure itself matches (placeholder as learned part)");
    check(!tmpl.match(sr::parse_expression("+(*(t, v0), t)")), "Changed outer structure does not match");
    check(!tmpl.match(sr::parse_expression("+(*(v0, t))")), "Different arity does not match");
    check(!tmpl.match(E::variable("t")), "A smaller tree does not match");
}

void template_validation_tests() {
    const auto data = sr::generate_data(sr::physical_problems()[1], 32, 1);
    sr::FunctionRegistry functions;
    sr::SearchOptions base;
    base.expression_template = projectile_template();
    sr::validate(base, functions, data);
    const auto rejects = [&](auto edit) {
        auto options = base;
        edit(options);
        throws([&] { sr::validate(options, functions, data); });
        throws([&] { sr::fit(data, options, functions); });
    };
    rejects([](auto& o) { o.expression_template->placeholder = "t"; });  // a feature
    rejects([](auto& o) { o.expression_template->outer = sr::parse_expression("+(*(v0, q), f)"); });
    rejects([](auto& o) { o.expression_template->outer = sr::parse_expression("+(tanh(t), f)"); });
    rejects([](auto& o) { o.expression_template->outer = sr::parse_expression("cos(t, f)"); });  // arity
    rejects([](auto& o) { o.expression_template->outer = sr::parse_expression("+(t, t)"); });    // no placeholder
    rejects([](auto& o) { o.variables = {"t", "f"}; });
}

void template_search_tests() {
    // Outer constants stay fixed while the inner phase and frequency are learned and optimized.
    const auto data = sr::generate_data(sr::physical_problems()[2], 128, 21);
    sr::FunctionRegistry functions;
    sr::SearchOptions wave;
    wave.unary_operators = {"cos"};
    wave.expression_template = sr::ExpressionTemplate{sr::parse_expression("*(1.5, cos(f))"), "f"};
    wave.optimize_probability = 0.3;  // exercise constant optimization heavily
    wave.populations = 1;
    wave.iterations = 30;
    wave.seed = 1;
    const auto fitted = sr::fit(data, wave, functions);
    check(fitted.best.train_loss < 1e-12, "Phase recovered inside the template: " + fitted.best.expression.to_string());
    const sr::Variation variation(wave, data.feature_names);
    for (const auto* group : {&fitted.population, &fitted.hall_of_fame}) {
        for (const auto& candidate : *group) {
            const auto learned = wave.expression_template->match(candidate.expression);
            check(learned.has_value(), "Outer structure or constant changed: " + candidate.expression.to_string());
            check(variation.admissible(*learned), "Learned part violates the limits: " + learned->to_string());
        }
    }
}

void allowed_variable_tests() {
    // Without a template the allowed-variable list restricts the whole expression.
    const auto data = sr::generate_data(sr::physical_problems()[1], 64, 5);
    sr::FunctionRegistry functions;
    sr::SearchOptions options;
    options.variables = {"t"};
    options.iterations = 10;
    const auto result = sr::fit(data, options, functions);
    std::vector<sr::Candidate> all = result.population;
    all.insert(all.end(), result.hall_of_fame.begin(), result.hall_of_fame.end());
    for (const auto& candidate : all) {
        check(!variables_of(candidate.expression).contains("v0"), "Excluded variable used: " + candidate.expression.to_string());
    }
    const sr::Variation variation(options, options.variables);
    check(!variation.admissible(sr::parse_expression("*(v0, t)")), "Excluded variables are inadmissible");
}

} // namespace

int main() {
    try {
        parser_tests();
        template_api_tests();
        template_validation_tests();
        template_search_tests();
        allowed_variable_tests();
        std::cout << "Parser, template and allowed-variable tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
