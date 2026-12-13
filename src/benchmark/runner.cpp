#include "sr/benchmark/runner.hpp"

#include "sr/text.hpp"

#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace sr::benchmark {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

struct RunSummary {
    std::string status = "failed";
    std::size_t complexity = 0, evaluations = 0;
    double train = NAN, validation = NAN, seconds = NAN, time_to_target = NAN;
    std::string stop_reason, equation;
};

// The same columns are written by baseline/run_pysr.py.
void write_summary(const fs::path& directory, const PlanRow& row, const RunSummary& run) {
    using text::format;
    const bool ok = run.status == "ok";
    auto output = text::open_output(directory / "summary.csv");
    output << "system,problem,variant,seed,status,complexity,train_mse,validation_mse,search_s,time_to_target_s,"
              "stop_reason,evaluations,equation\n"
           << "cpp," << row.problem << ',' << row.variant << ',' << row.seed << ',' << run.status << ','
           << (ok ? std::to_string(run.complexity) : "") << ',' << format(run.train) << ',' << format(run.validation)
           << ',' << format(run.seconds) << ',' << format(run.time_to_target) << ',' << run.stop_reason << ','
           << (ok ? std::to_string(run.evaluations) : "") << ',' << text::csv_quote(run.equation) << '\n';
}

// The search of a plan row: its operators and limits, the whole budget, the row's seed.
SearchOptions options_for(const PlanRow& row, const std::vector<std::string>& settings) {
    SearchOptions options;
    options.binary_operators = row.binary;
    options.unary_operators = row.unary;
    options.constraints.max_size = row.max_size;
    options.constraints.max_depth = row.max_depth;
    options.iterations = std::numeric_limits<std::size_t>::max();
    options.time_limit_seconds = row.budget;
    options.seed = row.seed;
    for (const auto& setting : settings) apply_setting(options, setting);
    return options;
}

// Runs one plan row and writes its files; throws on any failure.
RunSummary run_row(const PlanRow& row, const fs::path& data, const fs::path& directory,
                   const std::vector<std::string>& settings, const FunctionRegistry& functions) {
    const auto train = read_csv(dataset_file(data, row.problem, row.variant, "train"));
    const auto validation = read_csv(dataset_file(data, row.problem, row.variant, "validation"));
    const auto test = read_csv(dataset_file(data, row.problem, row.variant, "test"));
    auto options = options_for(row, settings);
    // The search always uses the whole budget; observers (which do not change the run) record
    // when the best train loss first reached the target loss.
    const auto started = Clock::now();
    RunSummary run;
    const auto reached = [&](double loss) {
        if (loss <= row.target_loss && std::isnan(run.time_to_target)) run.time_to_target = seconds_since(started);
    };
    options.observer.on_offspring = [&](const OffspringEvent& event) { reached(event.child.train_loss); };
    options.observer.on_iteration = [&](const IterationSnapshot& snapshot) {
        if (!snapshot.front.empty()) reached(snapshot.front.back().train_loss);
    };
    const auto result = fit(train, validation, options, functions);
    run.seconds = seconds_since(started);

    const auto predictions = predict(result.best.expression, functions, test);
    {
        auto output = text::open_output(directory / "predictions.csv");
        output << std::setprecision(17) << "target,prediction\n";
        for (std::size_t i = 0; i < predictions.size(); ++i) output << test.targets[i] << ',' << predictions[i] << '\n';
    }
    {
        auto output = text::open_output(directory / "hall_of_fame.csv");
        write_hall_of_fame_csv(output, result);
    }
    run.status = "ok";
    run.complexity = result.best.complexity();
    run.evaluations = result.statistics.loss_evaluations;
    run.train = result.best.train_loss;
    run.validation = result.best.validation_loss.value_or(NAN);
    run.stop_reason = to_string(result.statistics.stop_reason);
    run.equation = result.best.expression.to_string();
    return run;
}

} // namespace

Shard parse_shard(std::string_view text) {
    const auto slash = text.find('/');
    if (slash == std::string_view::npos) throw std::invalid_argument("--shard expects K/N");
    const Shard shard{text::parse_size(text.substr(0, slash)), text::parse_size(text.substr(slash + 1))};
    if (shard.count == 0 || shard.index >= shard.count) throw std::invalid_argument("--shard expects 0 <= K < N");
    return shard;
}

void apply_setting(SearchOptions& options, const std::string& setting) {
    const auto equals = setting.find('=');
    if (equals == std::string::npos) throw std::invalid_argument("--set expects NAME=VALUE");
    const auto name = setting.substr(0, equals), value = setting.substr(equals + 1);
    using text::parse_double, text::parse_size;
    if (name == "population") options.population_size = parse_size(value);
    else if (name == "populations") options.populations = parse_size(value);
    else if (name == "migration") options.migration_fraction = parse_double(value);
    else if (name == "parsimony") options.parsimony_scaling = parse_double(value);
    else if (name == "simplify") options.simplify = value == "1" || value == "true";
    else if (name == "optimize") options.optimize_probability = parse_double(value);
    else if (name == "crossover") options.crossover_probability = parse_double(value);
    else if (name == "tournament") options.tournament_size = parse_size(value);
    else if (name == "win_probability") options.tournament_win_probability = parse_double(value);
    else if (name == "optimizer_evaluations") options.optimization.max_evaluations = parse_size(value);
    else if (name == "vector_math") use_vector_math(value == "1" || value == "true");  // process-wide
    else if (name == "optimizer") {
        if (value != "bfgs" && value != "coordinate") throw std::invalid_argument("optimizer=bfgs|coordinate");
        options.optimization.method = value == "bfgs" ? ConstantOptimizationOptions::Method::bfgs
                                                      : ConstantOptimizationOptions::Method::coordinate;
    } else {
        throw std::invalid_argument("Unknown setting: " + name);
    }
}

void run_cpp(const std::vector<PlanRow>& plan, const fs::path& data, const fs::path& output,
             const RunSelection& selection, std::ostream& log) {
    const FunctionRegistry functions;
    for (std::size_t index = 0; index < plan.size(); ++index) {
        const auto& row = plan[index];
        if (selection.only && row.run() != *selection.only) continue;
        if (index % selection.shard.count != selection.shard.index) continue;
        const auto directory = output / row.run();
        fs::create_directories(directory);
        log << row.run() << ": " << std::flush;
        try {
            const auto run = run_row(row, data, directory, selection.settings, functions);
            write_summary(directory, row, run);
            log << run.equation << "  (" << text::format(run.seconds, 4) << " s, target after "
                << text::format(run.time_to_target, 3) << " s)\n";
        } catch (const std::exception& error) {
            // Failed runs are kept: the summary records the reason instead of a formula.
            fs::remove(directory / "predictions.csv");
            write_summary(directory, row, RunSummary{.stop_reason = "", .equation = error.what()});
            log << "failed: " << error.what() << '\n';
        }
    }
}

void run_microbenchmark(const fs::path& data, const fs::path& path, double seconds, std::ostream& log) {
    using E = Expression;
    const auto x = E::variable("x"), t = E::variable("t"), v0 = E::variable("v0");
    const auto add = name(Operator::add), subtract = name(Operator::subtract), multiply = name(Operator::multiply);
    const std::vector<std::pair<std::string, E>> formulas{
        {"spring", E::binary(add, E::binary(multiply, E::constant(2.5), x), E::constant(0.75))},
        {"projectile", E::binary(subtract, E::binary(multiply, v0, t),
                                 E::binary(multiply, E::constant(4.905), E::binary(multiply, t, t)))},
        {"oscillator", E::binary(multiply, E::constant(1.5),
                                 E::unary(name(Operator::cos),
                                          E::binary(add, E::binary(multiply, E::constant(2), t), E::constant(0.3))))},
    };
    const FunctionRegistry functions;
    auto output = text::open_output(path);
    output << "system,problem,nodes,rows,repeats,seconds,ns_per_row,ns_per_node\n";
    for (const auto& [problem, formula] : formulas) {
        const auto train = read_csv(dataset_file(data, problem, "clean", "train"));
        const auto check = mean_loss(predict(formula, functions, train), train.targets, functions.loss(name(Loss::mse)));
        if (check > 1e-20) throw std::logic_error("Microbenchmark formula does not match the data: " + problem);
        // The search evaluates candidates through one Evaluator per dataset, as timed here.
        Evaluator evaluator(functions, train);
        std::size_t repeats = 0;
        double sink = 0;
        const auto started = Clock::now();
        double elapsed = 0;
        while (elapsed < seconds) {
            for (int i = 0; i < 100; ++i) sink += evaluator.predict(formula).back();
            repeats += 100;
            elapsed = seconds_since(started);
        }
        const double rows = static_cast<double>(train.targets.size()) * static_cast<double>(repeats);
        const double ns_per_row = elapsed * 1e9 / rows;
        output << "cpp," << problem << ',' << formula.size() << ',' << train.targets.size() << ',' << repeats << ','
               << text::format(elapsed, 6) << ',' << text::format(ns_per_row, 6) << ','
               << text::format(ns_per_row / static_cast<double>(formula.size()), 6) << '\n';
        log << problem << ": " << text::format(ns_per_row, 4) << " ns per row (" << formula.size()
            << " nodes, checksum " << text::format(sink, 3) << ")\n";
    }
}

} // namespace sr::benchmark
