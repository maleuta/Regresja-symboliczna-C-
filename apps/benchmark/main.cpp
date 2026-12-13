// sr_benchmark: the C++ side of the C++/PySR comparison. Each subcommand is one step:
//   plan    -> plan.csv, the frozen run list read by both systems
//   search  -> C++ runs of the plan (baseline/run_pysr.py does the PySR runs)
//   eval    -> expression-evaluation microbenchmark
//   compare -> scores both systems with the same code and writes the reports
#include "../common/cli.hpp"
#include "sr/benchmark/plan.hpp"
#include "sr/benchmark/report.hpp"
#include "sr/benchmark/runner.hpp"
#include "sr/benchmark/scoring.hpp"
#include "sr/text.hpp"

#include <iostream>

namespace {

namespace fs = std::filesystem;
namespace bench = sr::benchmark;

const std::string usage =
    "Usage:\n"
    "  sr_benchmark plan DATA_DIR PLAN.csv [--budget S] [--seeds 0,1,2] [--suite main|extended]\n"
    "      frozen run list: problem, variant, seed, budget, limits, operators, target loss\n"
    "  sr_benchmark search PLAN.csv DATA_DIR OUTPUT_DIR [--only RUN] [--shard K/N] [--set NAME=VALUE]...\n"
    "      C++ runs, one directory per run: summary.csv, predictions.csv, hall_of_fame.csv\n"
    "  sr_benchmark eval DATA_DIR OUTPUT.csv [--seconds S]\n"
    "      expression evaluation microbenchmark on the true formulas\n"
    "  sr_benchmark compare PLAN.csv DATA_DIR RESULTS_DIR [TEX_DIR]\n"
    "      scores RESULTS_DIR/{cpp,pysr}/RUN; writes runs.csv, summary.md and LaTeX tables\n";

std::vector<std::size_t> parse_seeds(const std::string& text) {
    std::vector<std::size_t> seeds;
    for (const auto& part : sr::text::split(text, ',')) seeds.push_back(sr::text::parse_size(part));
    return seeds;
}

void plan(const cli::Arguments& args) {
    const fs::path data = args.positional(1), path = args.positional(2);
    bench::write_plan(data, path, sr::text::parse_double(args.value_or("--budget", "90")),
                      parse_seeds(args.value_or("--seeds", "0,1,2")), sr::parse_suite(args.value_or("--suite", "main")));
    std::cout << "Wrote " << path << '\n';
}

void search(const cli::Arguments& args) {
    bench::RunSelection selection{args.value("--only"), {}, args.values("--set")};
    if (const auto shard = args.value("--shard")) selection.shard = bench::parse_shard(*shard);
    bench::run_cpp(bench::read_plan(args.positional(1)), args.positional(2), args.positional(3), selection, std::cout);
}

void eval(const cli::Arguments& args) {
    bench::run_microbenchmark(args.positional(1), args.positional(2),
                              sr::text::parse_double(args.value_or("--seconds", "2")), std::cout);
}

void compare(const cli::Arguments& args) {
    const auto plan = bench::read_plan(args.positional(1));
    const fs::path data = args.positional(2), results = args.positional(3);
    const auto tex = args.positional().size() == 5 ? std::optional<fs::path>(args.positional(4)) : std::nullopt;
    std::cout << bench::write_reports(plan, bench::score_all(plan, data, results), results, tex);
}

} // namespace

int main(int argc, char** argv) {
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv),
                                  {{"--budget", "--seeds", "--suite", "--only", "--shard", "--set", "--seconds"}, {}});
        const std::size_t count = args.positional().size();
        const auto command = count == 0 ? std::string() : args.positional(0);
        if (args.help()) {
            std::cout << usage;
        } else if (command == "plan" && count == 3) {
            plan(args);
        } else if (command == "search" && count == 4) {
            search(args);
        } else if (command == "eval" && count == 3) {
            eval(args);
        } else if (command == "compare" && (count == 4 || count == 5)) {
            compare(args);
        } else {
            throw cli::UsageError("Unknown command or wrong number of arguments");
        }
    });
}
