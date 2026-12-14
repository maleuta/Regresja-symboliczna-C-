// Tests for the expression parser, expression templates and allowed-variable lists.
#include "sr/benchmarks.hpp"
#include "sr/constraints.hpp"
#include "sr/search.hpp"
#include "test_util.hpp"

#include <cmath>
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

using test::check;
using test::near;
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
    check(sr::same_structure(sr::parse_expression("+(*(2.5, x), 0.75)"), f), "Parse a written expression");
    check(sr::same_structure(sr::parse_expression("  + ( * (2.5,x) ,0.75 ) "), f), "Whitespace is ignored");
    check(sr::parse_expression("-(x, -1.5e-3)").children()[1].value() == -1.5e-3, "Signed constant in scientific notation");
    check(sr::parse_expression("-(x)").kind() == E::Kind::unary, "A minus sign followed by '(' is an operator");
    check(sr::parse_expression("cos(.5)").children()[0].value() == 0.5, "Leading decimal point");
    check(sr::parse_expression("v0").kind() == E::Kind::variable, "Variable with a digit");
    check(!sr::same_structure(f, sr::parse_expression("+(*(2.5, x), 0.7500001)")), "Constants are compared exactly");
    check(!sr::same_structure(f, sr::parse_expression("+(*(x, 2.5), 0.75)")), "Argument order matters");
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
        check(sr::same_structure(sr::parse_expression(tree.to_string()), tree), "Round trip: " + tree.to_string());
    }
    const auto tiny = E::binary("*", E::constant(-4.9406564584124654e-324), E::constant(1.0 / 3.0));
    check(sr::same_structure(sr::parse_expression(tiny.to_string()), tiny), "Denormal and repeating constants survive");
}

sr::ExpressionTemplate projectile_template() {
    // h = v0*t + f(t): the initial-velocity term is known, the gravity term is learned.
    return {sr::parse_expression("+(*(v0, t), f)"), "f"};
}

void template_api_tests() {
    const auto tmpl = projectile_template();
    check(tmpl.placeholder_index() == 4, "Placeholder preorder index");
    const auto learned = sr::parse_expression("*(-4.5, square(t))");
    const auto full = tmpl.compose(learned);
    check(full.to_string() == "+(*(v0, t), *(-4.5, square(t)))", "Compose: " + full.to_string());
    check(tmpl.matches(full), "Composed expression matches its template");
    check(sr::same_structure(tmpl.learned_part(full), learned), "Learned part is recovered");
    check(tmpl.matches(tmpl.structure), "The structure itself matches (placeholder as learned part)");
    check(!tmpl.matches(sr::parse_expression("+(*(t, v0), t)")), "Changed outer structure does not match");
    check(!tmpl.matches(sr::parse_expression("+(*(v0, t))")), "Different arity does not match");
    check(!tmpl.matches(E::variable("t")), "A smaller tree does not match");
    throws([&] { tmpl.learned_part(E::variable("t")); });

    throws([] { sr::ExpressionTemplate{sr::parse_expression("+(t, t)"), "f"}.placeholder_index(); });
    throws([] { sr::ExpressionTemplate{sr::parse_expression("+(f, f)"), "f"}.placeholder_index(); });
    throws([] { sr::ExpressionTemplate{sr::parse_expression("+(f, t)"), ""}.placeholder_index(); });
    check(sr::ExpressionTemplate{E::variable("g"), "g"}.placeholder_index() == 0, "Root placeholder = plain search");
}

void subtree_constraint_tests() {
    sr::SearchOptions options;
    check(sr::subtree_constraints(options).max_size == 20, "Without a template the constraints are unchanged");
    options.expression_template = projectile_template();
    auto limits = sr::subtree_constraints(options);
    check(limits.max_size == 16 && limits.max_depth == 9, "Size and depth left by the structure");

    options.unary_operators = {"cos"};
    options.expression_template = sr::ExpressionTemplate{sr::parse_expression("*(1.5, cos(+(t, f)))"), "f"};
    options.constraints.arguments["cos"] = {5, std::nullopt};
    limits = sr::subtree_constraints(options);
    check(limits.max_size == 3, "Argument limit of an enclosing operator: 5 - |{+, t}| = 3");
    check(limits.max_depth == 7, "Placeholder at depth 4 leaves depth 7");
    check(limits.arguments.at("cos").first == 5u, "Limits still apply inside the learned subtree");

    options.constraints.arguments["cos"] = {2, std::nullopt};
    throws([&] { sr::subtree_constraints(options); });  // + and t already fill the cos argument
    options.constraints.arguments.clear();
    options.constraints.max_size = 6;
    check(sr::subtree_constraints(options).max_size == 1, "Exactly one node left for the placeholder");
    options.constraints.max_size = 5;
    throws([&] { sr::subtree_constraints(options); });  // the structure alone has 6 nodes
    options.constraints.max_size = 20;
    options.constraints.max_depth = 3;
    throws([&] { sr::subtree_constraints(options); });  // the structure alone is deeper

    sr::SearchOptions power;
    power.binary_operators = {"+", "*", "pow"};
    power.constraints.exponent = sr::ExponentLimit{};
    power.expression_template = sr::ExpressionTemplate{sr::parse_expression("pow(t, f)"), "f"};
    throws([&] { sr::subtree_constraints(power); });  // learned exponent would bypass the rule
    power.expression_template = sr::ExpressionTemplate{sr::parse_expression("pow(f, 2)"), "f"};
    check(sr::subtree_constraints(power).max_size == 18, "Placeholder as the base of pow is fine");
    power.expression_template = sr::ExpressionTemplate{sr::parse_expression("pow(f, 2.5)"), "f"};
    power.constraints.exponent->integer_only = true;
    throws([&] { sr::subtree_constraints(power); });  // the structure itself violates the exponent rule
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
    rejects([](auto& o) { o.expression_template->placeholder = "t"; });  // a feature, occurs twice
    rejects([](auto& o) { o.expression_template = sr::ExpressionTemplate{sr::parse_expression("+(*(v0, t), t)"), "t"}; });
    rejects([](auto& o) { o.expression_template->structure = sr::parse_expression("+(*(v0, q), f)"); });
    rejects([](auto& o) { o.expression_template->structure = sr::parse_expression("+(tanh(t), f)"); });
    rejects([](auto& o) { o.expression_template->structure = sr::parse_expression("cos(t, f)"); });   // arity
    rejects([](auto& o) { o.expression_template->structure = sr::parse_expression("+(t, t)"); });     // no placeholder
    rejects([](auto& o) { o.variables = {"t", "f"}; });
    rejects([](auto& o) { o.constraints.max_size = 4; });  // the 5-node structure does not fit

    // Operators used only by the structure may carry argument limits and need not be searched.
    auto options = base;
    options.expression_template->structure = sr::parse_expression("+(*(v0, t), cos(f))");
    options.constraints.arguments["cos"] = {7, std::nullopt};
    sr::validate(options, functions, data);
    check(sr::subtree_constraints(options).max_size == 7, "Limit of a structure-only operator shrinks the subtree");
    options.constraints.arguments["cos"] = {7, 1};
    throws([&] { sr::validate(options, functions, data); });  // cos has no second argument
}

void check_template_run(const sr::SearchResult& result, const sr::SearchOptions& options,
                        const std::vector<std::string>& allowed, const std::string& what) {
    const auto& tmpl = *options.expression_template;
    const sr::Variation variation(options, allowed);
    const std::set<std::string> allowed_set(allowed.begin(), allowed.end());
    std::vector<sr::Candidate> all = result.population;
    all.insert(all.end(), result.hall_of_fame.begin(), result.hall_of_fame.end());
    all.push_back(result.best);
    for (const auto& candidate : all) {
        const auto& expression = candidate.expression;
        check(tmpl.matches(expression), what + ": outer structure changed: " + expression.to_string());
        const auto learned = tmpl.learned_part(expression);
        check(variation.admissible(learned), what + ": learned part violates " + variation.violation(learned).value_or(""));
        for (const auto& name : variables_of(learned)) {
            check(allowed_set.contains(name), what + ": learned part uses " + name + ": " + expression.to_string());
        }
        check(sr::satisfies(expression, options.constraints), what + ": whole expression violates the constraints");
    }
}

void template_search_tests() {
    const auto problem = sr::physical_problems()[1];
    const auto train = sr::generate_data(problem, 128, 11), validation = sr::generate_data(problem, 64, 12);
    sr::FunctionRegistry functions;
    sr::SearchOptions options;
    options.expression_template = projectile_template();
    options.variables = {"t"};  // the learned gravity term may depend on time only
    options.iterations = 30;
    options.seed = 2;
    std::size_t events = 0;
    options.observer.on_offspring = [&](const sr::OffspringEvent& event) {
        ++events;
        check(options.expression_template->matches(event.child.expression), "Observed child keeps the structure");
    };
    const auto result = sr::fit(train, validation, options, functions);
    check(events > 0, "Observer saw the offspring");
    check_template_run(result, options, {"t"}, "projectile template");
    check(result.best.train_loss < 1e-20, "Gravity term recovered: " + result.best.expression.to_string());
    const auto& best = result.best.expression;
    check(result.best.complexity() == 4 + options.expression_template->learned_part(best).size(),
          "Complexity counts the whole expression: " + best.to_string());
    const auto again = sr::fit(train, validation, options, functions);
    check(sr::same_structure(again.best.expression, result.best.expression), "Template search is repeatable");

    // Outer constants stay fixed while the inner phase and frequency are learned and optimized.
    const auto oscillator = sr::physical_problems()[2];
    const auto data = sr::generate_data(oscillator, 128, 21);
    sr::SearchOptions wave;
    wave.unary_operators = {"cos"};
    wave.expression_template = sr::ExpressionTemplate{sr::parse_expression("*(1.5, cos(f))"), "f"};
    wave.optimize_probability = 0.3;  // exercise constant optimization heavily
    wave.iterations = 30;
    wave.seed = 1;
    const auto fitted = sr::fit(data, wave, functions);
    check_template_run(fitted, wave, data.feature_names, "oscillator template");
    check(fitted.best.train_loss < 1e-12, "Phase recovered inside the template: " + fitted.best.expression.to_string());
    for (const auto& entry : fitted.hall_of_fame) {
        check(entry.expression.children()[0].value() == 1.5, "Outer constant was not optimized");
    }

    // Restrictive argument limit inherited by the subtree from the structure.
    sr::SearchOptions limited = wave;
    limited.constraints.arguments["cos"] = {5, std::nullopt};
    limited.iterations = 10;
    const auto bounded = sr::fit(data, limited, functions);
    check_template_run(bounded, limited, data.feature_names, "limited template");
    for (const auto& member : bounded.population) {
        check(limited.expression_template->learned_part(member.expression).size() <= 5, "Subtree respects cos limit");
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
        subtree_constraint_tests();
        template_validation_tests();
        template_search_tests();
        allowed_variable_tests();
        std::cout << "Parser, template and allowed-variable tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
