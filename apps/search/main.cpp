// sr_search: command-line symbolic regression.
//   1. parse the options into sr::SearchOptions    (parse_options)
//   2. load train [validation [test]] CSV files     (load_data; generated spring data without files)
//   3. attach the recorder (progress.csv, trace)    (RunRecorder, recorder.cpp)
//   4. sr::fit: search on train, select on validation
//   5. test loss of the selected model, report      (report.cpp)
#include "../common/cli.hpp"
#include "recorder.hpp"
#include "report.hpp"
#include "sr/problems.hpp"
#include "sr/search.hpp"
#include "sr/text.hpp"

#include <iostream>

namespace {

namespace fs = std::filesystem;
using sr::text::parse_double, sr::text::parse_size;

const std::string usage =
    "Usage: sr_search [TRAIN.csv [VALIDATION.csv [TEST.csv]]] [options]\n"
    "Without CSV files the clean spring problem is generated in memory.\n"
    "  --seed N              random seed (default 0)\n"
    "  --iterations N        iterations; each creates population-size offspring (default 40)\n"
    "  --population N        members of each island (default 32)\n"
    "  --populations N       number of islands sharing one hall of fame (default 4)\n"
    "  --migration F         share of an island replaced by Pareto-front migrants per iteration\n"
    "  --time SECONDS        wall-clock limit of the evolution\n"
    "  --target LOSS         stop when the best train loss is <= LOSS\n"
    "  --unary a,b           unary operators (default: none)\n"
    "  --binary a,b          binary operators (default: +,-,*,/)\n"
    "  --loss NAME           registered loss (default mse)\n"
    "  --max-size N          maximum expression size (default 20)\n"
    "  --max-depth N         maximum expression depth (default 10)\n"
    "  --constraint OP:A[:B] maximum argument sizes of OP, -1 = unlimited\n"
    "  --max-exponent K      constant exponent of pow limited to |e| <= K\n"
    "  --integer-exponent    exponent of pow must also be an integer\n"
    "  --tournament N        tournament size (default 8)\n"
    "  --win-probability P   probability that the best contestant wins (default 0.7)\n"
    "  --crossover P         crossover probability (default 0.2)\n"
    "  --optimize P          probability of optimizing constants of an offspring (default 0.15)\n"
    "  --output DIR          write hall_of_fame.csv, progress.csv and result.json\n"
    "  --trace FILE          write a JSON trace of the run for the visualizer\n"
    "  --label TEXT          name of the run stored in the trace\n";

const cli::Spec spec{{"--seed", "--iterations", "--population", "--populations", "--migration", "--time", "--target", "--unary", "--binary", "--loss",
                      "--max-size", "--max-depth", "--constraint", "--max-exponent", "--tournament",
                      "--win-probability", "--crossover", "--optimize", "--output", "--trace", "--label"},
                     {"--integer-exponent"}};

std::vector<std::string> operator_list(const std::string& text) {
    return text.empty() ? std::vector<std::string>{} : sr::text::split(text, ',');
}

std::optional<std::size_t> argument_limit(const std::string& text) {
    if (text == "-1") return std::nullopt;
    return parse_size(text);
}

sr::SearchOptions parse_options(const cli::Arguments& args) {
    sr::SearchOptions options;
    if (const auto v = args.value("--seed")) options.seed = parse_size(*v);
    if (const auto v = args.value("--iterations")) options.iterations = parse_size(*v);
    if (const auto v = args.value("--population")) options.population_size = parse_size(*v);
    if (const auto v = args.value("--populations")) options.populations = parse_size(*v);
    if (const auto v = args.value("--migration")) options.migration_fraction = parse_double(*v);
    if (const auto v = args.value("--time")) options.time_limit_seconds = parse_double(*v);
    if (const auto v = args.value("--target")) options.target_loss = parse_double(*v);
    if (const auto v = args.value("--unary")) options.unary_operators = operator_list(*v);
    if (const auto v = args.value("--binary")) options.binary_operators = operator_list(*v);
    if (const auto v = args.value("--loss")) options.loss = *v;
    if (const auto v = args.value("--max-size")) options.constraints.max_size = parse_size(*v);
    if (const auto v = args.value("--max-depth")) options.constraints.max_depth = parse_size(*v);
    for (const auto& text : args.values("--constraint")) {
        const auto parts = sr::text::split(text, ':');
        if (parts.size() < 2 || parts.size() > 3 || parts[0].empty()) {
            throw cli::UsageError("Expected --constraint OP:A[:B]");
        }
        options.constraints.arguments[parts[0]] = {argument_limit(parts[1]),
                                                   parts.size() == 3 ? argument_limit(parts[2]) : std::nullopt};
    }
    if (const auto v = args.value("--max-exponent")) {
        if (!options.constraints.exponent) options.constraints.exponent.emplace();
        options.constraints.exponent->max_abs_value = parse_double(*v);
    }
    if (args.flag("--integer-exponent")) {
        if (!options.constraints.exponent) options.constraints.exponent.emplace();
        options.constraints.exponent->integer_only = true;
    }
    if (const auto v = args.value("--tournament")) options.tournament_size = parse_size(*v);
    if (const auto v = args.value("--win-probability")) options.tournament_win_probability = parse_double(*v);
    if (const auto v = args.value("--crossover")) options.crossover_probability = parse_double(*v);
    if (const auto v = args.value("--optimize")) options.optimize_probability = parse_double(*v);
    return options;
}

// Train, optional validation and optional test data.
std::vector<sr::Dataset> load_data(const std::vector<std::string>& files) {
    std::vector<sr::Dataset> data;
    if (files.empty()) {
        const auto spring = sr::physical_problems()[0];
        for (std::uint64_t split = 0; split < 3; ++split) {
            data.push_back(sr::generate_data(spring, split == 1 ? 128 : 256, 20261019 + split));
        }
        std::cout << "Data: generated clean spring problem (train/validation/test)\n";
    } else {
        for (const auto& file : files) data.push_back(sr::read_csv(fs::path(file)));
        std::cout << "Data: " << files.size() << " CSV file(s), train = " << files[0] << '\n';
    }
    return data;
}

void run(const cli::Arguments& args) {
    if (args.positional().size() > 3) throw cli::UsageError("At most three CSV files");
    auto options = parse_options(args);
    const auto output = args.value("--output");
    const auto trace = args.value("--trace");
    const auto data = load_data(args.positional());

    // The recorder only observes; the same seed gives the same result with or without it.
    search_app::RunRecorder recorder;
    if (output || trace) {
        recorder.attach(options, options.variables.empty() ? data[0].feature_names : options.variables, trace.has_value());
    }
    const sr::FunctionRegistry functions;
    const auto result = data.size() >= 2 ? sr::fit(data[0], data[1], options, functions) : sr::fit(data[0], options, functions);
    std::optional<double> test_loss;
    if (data.size() == 3) {
        test_loss = sr::mean_loss(sr::predict(result.best.expression, functions, data[2]), data[2].targets,
                                  functions.loss(options.loss));
    }
    search_app::print_report(std::cout, options, result, test_loss);

    if (output) {
        search_app::write_result_files(*output, options, result, test_loss);
        recorder.write_progress_csv(fs::path(*output) / "progress.csv");
        std::cout << "Saved hall_of_fame.csv, progress.csv and result.json in " << *output << '\n';
    }
    if (trace) {
        recorder.write_trace(*trace, args.value_or("--label", "sr_search"), options, data, result, test_loss);
        std::cout << "Saved trace " << *trace << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv), spec);
        if (args.help()) {
            std::cout << usage;
            return;
        }
        run(args);
    });
}
