// Benchmark tool for the C++/PySR comparison. All metrics of both systems are computed here,
// from the predictions each system exports, so that both are scored by the same code.
#include "sr/benchmarks.hpp"
#include "sr/search.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr const char* usage =
    "Usage:\n"
    "  sr_benchmark plan DATA_DIR PLAN.csv [--budget S] [--seeds 0,1,2]\n"
    "      frozen run list: problem, variant, seed, budget, limits, operators, target loss\n"
    "  sr_benchmark search PLAN.csv DATA_DIR OUTPUT_DIR [--only RUN]\n"
    "      C++ runs, one directory per run: summary.csv, predictions.csv, hall_of_fame.csv\n"
    "  sr_benchmark eval DATA_DIR OUTPUT.csv [--seconds S]\n"
    "      expression evaluation microbenchmark on the true formulas\n"
    "  sr_benchmark compare PLAN.csv DATA_DIR RESULTS_DIR [TEX_DIR]\n"
    "      scores RESULTS_DIR/{cpp,pysr}/RUN; writes runs.csv, summary.md and LaTeX tables\n";

// Search settings shared by both systems (PySR reads them from the plan).
constexpr std::size_t max_size = 20;
constexpr std::size_t max_depth = 8;
constexpr double recovery_threshold = 1e-5;  // NMSE against the noiseless test targets
const std::vector<std::string> systems{"cpp", "pysr"};

// ---------------------------------------------------------------- small utilities

std::size_t to_size(std::string_view text) {
    std::size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::invalid_argument("Expected a nonnegative integer: " + std::string(text));
    }
    return value;
}

double to_double(const std::string& text) {
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double value = 0;
    if (!(input >> value) || !input.eof()) throw std::invalid_argument("Expected a number: " + text);
    return value;
}

std::string number(double value, int digits = 17) {
    if (std::isnan(value)) return "";
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(digits) << value;
    return output.str();
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream input(text);
    while (std::getline(input, part, separator)) parts.push_back(part);
    if (!text.empty() && text.back() == separator) parts.emplace_back();
    return parts;
}

std::string quoted(const std::string& text) {
    std::string output = "\"";
    for (const char c : text) {
        if (c == '"') output += '"';
        if (c != '\n' && c != '\r') output += c;
    }
    return output + '"';
}

// One CSV record with optional double-quoted fields ("" is a quote inside a field).
std::vector<std::string> csv_fields(const std::string& line) {
    std::vector<std::string> fields(1);
    bool in_quotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quotes) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                fields.back() += '"';
                ++i;
            } else if (c == '"') {
                in_quotes = false;
            } else {
                fields.back() += c;
            }
        } else if (c == '"') {
            in_quotes = true;
        } else if (c == ',') {
            fields.emplace_back();
        } else if (c != '\r') {
            fields.back() += c;
        }
    }
    return fields;
}

// Rows of a CSV file as maps from header names to fields.
std::vector<std::map<std::string, std::string>> read_table(const fs::path& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    std::string line;
    if (!std::getline(input, line)) throw std::runtime_error("Empty file " + path.string());
    const auto header = csv_fields(line);
    std::vector<std::map<std::string, std::string>> rows;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        const auto fields = csv_fields(line);
        if (fields.size() != header.size()) throw std::runtime_error("Malformed row in " + path.string());
        auto& row = rows.emplace_back();
        for (std::size_t i = 0; i < header.size(); ++i) row[header[i]] = fields[i];
    }
    return rows;
}

std::ofstream open_output(const fs::path& path) {
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    std::ofstream output(path);
    if (!output) throw std::runtime_error("Cannot write " + path.string());
    output.imbue(std::locale::classic());
    return output;
}

double variance(const std::vector<double>& values) {
    double mean = 0;
    for (const double value : values) mean += value;
    mean /= static_cast<double>(values.size());
    double sum = 0;
    for (const double value : values) sum += (value - mean) * (value - mean);
    return sum / static_cast<double>(values.size());
}

double median(std::vector<double> values) {
    if (values.empty()) return std::numeric_limits<double>::quiet_NaN();
    std::sort(values.begin(), values.end());
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

fs::path data_file(const fs::path& data, const std::string& problem, const std::string& variant,
                   const std::string& split) {
    return data / (problem + "_" + variant + "_" + split + ".csv");
}

// ---------------------------------------------------------------- plan

struct PlanRow {
    std::string problem, variant;
    std::uint64_t seed = 0;
    double budget = 0;
    std::size_t max_size = 0, max_depth = 0;
    std::vector<std::string> binary, unary;
    double target_loss = 0;

    std::string run() const { return problem + "_" + variant + "_s" + std::to_string(seed); }
};

std::vector<PlanRow> read_plan(const fs::path& path) {
    std::vector<PlanRow> plan;
    for (const auto& row : read_table(path)) {
        PlanRow entry{row.at("problem"), row.at("variant"), to_size(row.at("seed")), to_double(row.at("budget_s")),
                      to_size(row.at("max_size")), to_size(row.at("max_depth")), split(row.at("binary"), ' '),
                      row.at("unary").empty() ? std::vector<std::string>{} : split(row.at("unary"), ' '),
                      to_double(row.at("target_loss"))};
        plan.push_back(std::move(entry));
    }
    if (plan.empty()) throw std::runtime_error("The plan contains no runs");
    return plan;
}

void make_plan(const fs::path& data, const fs::path& path, double budget, const std::vector<std::size_t>& seeds) {
    auto output = open_output(path);
    output << "problem,variant,seed,budget_s,max_size,max_depth,binary,unary,target_loss\n";
    for (const auto& problem : sr::physical_problems()) {
        const std::string unary = problem.name == "oscillator" ? "cos" : "";
        // Target loss for the time-to-target measurement, reached only by a (nearly) exact formula:
        // 1e-10 of the target variance without noise, 1.5 times the noise variance with noise.
        // sigma is recomputed exactly as the generator does it, from the clean training targets.
        const auto clean = sr::read_csv(data_file(data, problem.name, "clean", "train"));
        const double sigma = 0.01 * sr::target_standard_deviation(clean);
        for (const std::string variant : {"clean", "noisy"}) {
            const double target = variant == "clean" ? 1e-10 * variance(clean.targets) : 1.5 * sigma * sigma;
            for (const auto seed : seeds) {
                output << problem.name << ',' << variant << ',' << seed << ',' << number(budget) << ',' << max_size
                       << ',' << max_depth << ",+ - * /," << unary << ',' << number(target) << '\n';
            }
        }
    }
    std::cout << "Wrote " << path << '\n';
}

// ---------------------------------------------------------------- C++ runs

struct RunSummary {
    std::string status = "failed";
    std::size_t complexity = 0, evaluations = 0;
    double train = NAN, validation = NAN, seconds = NAN, time_to_target = NAN;
    std::string stop_reason, equation;
};

// The same columns are written by baseline/run_pysr.py.
void write_summary(const fs::path& directory, const PlanRow& row, const RunSummary& run) {
    const bool ok = run.status == "ok";
    auto output = open_output(directory / "summary.csv");
    output << "system,problem,variant,seed,status,complexity,train_mse,validation_mse,search_s,time_to_target_s,"
              "stop_reason,evaluations,equation\n"
           << "cpp," << row.problem << ',' << row.variant << ',' << row.seed << ',' << run.status << ','
           << (ok ? std::to_string(run.complexity) : "") << ',' << number(run.train) << ',' << number(run.validation)
           << ',' << number(run.seconds) << ',' << number(run.time_to_target) << ',' << run.stop_reason << ','
           << (ok ? std::to_string(run.evaluations) : "") << ',' << quoted(run.equation) << '\n';
}

void search(const fs::path& plan_path, const fs::path& data, const fs::path& output_root,
            const std::optional<std::string>& only) {
    const auto plan = read_plan(plan_path);
    sr::FunctionRegistry functions;
    for (const auto& row : plan) {
        if (only && row.run() != *only) continue;
        const auto directory = output_root / row.run();
        fs::create_directories(directory);
        std::cout << row.run() << ": " << std::flush;
        const auto nan = std::numeric_limits<double>::quiet_NaN();
        try {
            const auto train = sr::read_csv(data_file(data, row.problem, row.variant, "train"));
            const auto validation = sr::read_csv(data_file(data, row.problem, row.variant, "validation"));
            const auto test = sr::read_csv(data_file(data, row.problem, row.variant, "test"));
            sr::SearchOptions options;
            options.binary_operators = row.binary;
            options.unary_operators = row.unary;
            options.constraints.max_size = row.max_size;
            options.constraints.max_depth = row.max_depth;
            options.iterations = std::numeric_limits<std::size_t>::max();
            options.time_limit_seconds = row.budget;
            options.seed = row.seed;
            // The search always uses the whole budget; observers (which do not change the run)
            // record when the best train loss first reached the target loss.
            const auto started = Clock::now();
            RunSummary run;
            const auto reached = [&](double loss) {
                if (loss <= row.target_loss && std::isnan(run.time_to_target)) {
                    run.time_to_target = std::chrono::duration<double>(Clock::now() - started).count();
                }
            };
            options.observer.on_offspring = [&](const sr::OffspringEvent& event) { reached(event.child.train_loss); };
            options.observer.on_iteration = [&](const sr::IterationSnapshot& snapshot) {
                if (!snapshot.front.empty()) reached(snapshot.front.back().train_loss);
            };
            const auto result = sr::fit(train, validation, options, functions);
            const double seconds = std::chrono::duration<double>(Clock::now() - started).count();
            const auto predictions = sr::predict(result.best.expression, functions, test);
            {
                auto output = open_output(directory / "predictions.csv");
                output << std::setprecision(17) << "target,prediction\n";
                for (std::size_t i = 0; i < predictions.size(); ++i) {
                    output << test.targets[i] << ',' << predictions[i] << '\n';
                }
            }
            {
                auto output = open_output(directory / "hall_of_fame.csv");
                sr::write_hall_of_fame_csv(output, result);
            }
            const auto& stats = result.statistics;
            run.status = "ok";
            run.complexity = result.best.complexity();
            run.evaluations = stats.loss_evaluations;
            run.train = result.best.train_loss;
            run.validation = result.best.validation_loss.value_or(nan);
            run.seconds = seconds;
            run.stop_reason = sr::to_string(stats.stop_reason);
            run.equation = result.best.expression.to_string();
            write_summary(directory, row, run);
            std::cout << run.equation << "  (" << number(seconds, 4) << " s, target after "
                      << number(run.time_to_target, 3) << " s)\n";
        } catch (const std::exception& error) {
            // Failed runs are kept: the summary records the reason instead of a formula.
            fs::remove(directory / "predictions.csv");
            write_summary(directory, row, RunSummary{.stop_reason = "", .equation = error.what()});
            std::cout << "failed: " << error.what() << '\n';
        }
    }
}

// ---------------------------------------------------------------- evaluation microbenchmark

void eval_benchmark(const fs::path& data, const fs::path& path, double seconds) {
    using E = sr::Expression;
    const auto x = E::variable("x"), t = E::variable("t"), v0 = E::variable("v0");
    const std::vector<std::pair<std::string, E>> formulas{
        {"spring", E::binary("+", E::binary("*", E::constant(2.5), x), E::constant(0.75))},
        {"projectile", E::binary("-", E::binary("*", v0, t), E::binary("*", E::constant(4.905), E::binary("*", t, t)))},
        {"oscillator", E::binary("*", E::constant(1.5),
                                 E::unary("cos", E::binary("+", E::binary("*", E::constant(2), t), E::constant(0.3))))},
    };
    sr::FunctionRegistry functions;
    auto output = open_output(path);
    output << "system,problem,nodes,rows,repeats,seconds,ns_per_row,ns_per_node\n";
    for (const auto& [problem, formula] : formulas) {
        const auto train = sr::read_csv(data_file(data, problem, "clean", "train"));
        const auto check = sr::mean_loss(sr::predict(formula, functions, train), train.targets, functions.loss("mse"));
        if (check > 1e-20) throw std::logic_error("Microbenchmark formula does not match the data: " + problem);
        std::size_t repeats = 0;
        double sink = 0;
        const auto started = Clock::now();
        double elapsed = 0;
        while (elapsed < seconds) {
            for (int i = 0; i < 100; ++i) sink += sr::predict(formula, functions, train).back();
            repeats += 100;
            elapsed = std::chrono::duration<double>(Clock::now() - started).count();
        }
        const double rows = static_cast<double>(train.targets.size()) * static_cast<double>(repeats);
        const double ns_per_row = elapsed * 1e9 / rows;
        output << "cpp," << problem << ',' << formula.size() << ',' << train.targets.size() << ',' << repeats << ','
               << number(elapsed, 6) << ',' << number(ns_per_row, 6) << ','
               << number(ns_per_row / static_cast<double>(formula.size()), 6) << '\n';
        std::cout << problem << ": " << number(ns_per_row, 4) << " ns per row (" << formula.size()
                  << " nodes, checksum " << number(sink, 3) << ")\n";
    }
}

// ---------------------------------------------------------------- comparison

struct Score {
    std::string system, run, problem, variant, status, equation, stop_reason;
    std::uint64_t seed = 0;
    std::size_t complexity = 0;
    double train = NAN, validation = NAN, test = NAN, truth_nmse = NAN, seconds = NAN, time_to_target = NAN;
    bool recovered = false;
};

Score score(const std::string& system, const PlanRow& row, const fs::path& data, const fs::path& results) {
    Score result{system, row.run(), row.problem, row.variant, "missing", "", "", row.seed};
    const auto directory = results / system / row.run();
    if (!fs::exists(directory / "summary.csv")) return result;
    const auto summary = read_table(directory / "summary.csv").at(0);
    result.status = summary.at("status");
    result.equation = summary.at("equation");
    if (result.status != "ok") return result;
    result.complexity = to_size(summary.at("complexity"));
    result.train = to_double(summary.at("train_mse"));
    result.validation = to_double(summary.at("validation_mse"));
    result.seconds = to_double(summary.at("search_s"));
    result.stop_reason = summary.at("stop_reason");
    if (!summary.at("time_to_target_s").empty()) result.time_to_target = to_double(summary.at("time_to_target_s"));

    const auto test = sr::read_csv(data_file(data, row.problem, row.variant, "test"));
    const auto truth = sr::read_csv(data_file(data, row.problem, "clean", "test"));
    const auto predictions = sr::read_csv(directory / "predictions.csv", "prediction");
    if (predictions.targets.size() != test.targets.size()) throw std::runtime_error("Prediction count differs: " + row.run());
    double test_sum = 0, truth_sum = 0;
    for (std::size_t i = 0; i < test.targets.size(); ++i) {
        if (std::abs(predictions.inputs[i][0] - test.targets[i]) > 1e-9 * (1 + std::abs(test.targets[i]))) {
            throw std::runtime_error("Prediction rows are not in test order: " + row.run());
        }
        const double prediction = predictions.targets[i];
        test_sum += (prediction - test.targets[i]) * (prediction - test.targets[i]);
        truth_sum += (prediction - truth.targets[i]) * (prediction - truth.targets[i]);
    }
    const auto rows = static_cast<double>(test.targets.size());
    result.test = test_sum / rows;
    result.truth_nmse = truth_sum / rows / variance(truth.targets);
    if (!std::isfinite(result.test)) {
        result.status = "invalid_test";
        return result;
    }
    result.recovered = result.truth_nmse <= recovery_threshold;
    return result;
}

std::string scientific(double value) {
    if (!std::isfinite(value)) return "--";
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::scientific << std::setprecision(1) << value;
    return output.str();
}

std::string fixed(double value, int digits) {
    if (!std::isfinite(value)) return "--";
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::fixed << std::setprecision(digits) << value;
    return output.str();
}

// 1.2e-05 -> $1{,}2\cdot10^{-5}$ (Polish decimal comma).
std::string tex_number(double value) {
    if (!std::isfinite(value)) return "--";
    if (value == 0) return "$0$";
    const auto exponent = static_cast<int>(std::floor(std::log10(std::abs(value))));
    double mantissa = value / std::pow(10.0, exponent);
    std::string text = fixed(mantissa, 1);
    if (text == "10.0" || text == "-10.0") return tex_number(value * 1.0000001);
    std::replace(text.begin(), text.end(), '.', ',');
    const auto comma = text.find(',');
    text.replace(comma, 1, "{,}");
    if (exponent == 0) return "$" + text + "$";
    return "$" + text + "\\cdot10^{" + std::to_string(exponent) + "}$";
}

std::string tex_seconds(double value) {
    if (!std::isfinite(value)) return "--";
    auto text = fixed(value, value < 0.1 ? 3 : value < 10 ? 2 : 1);
    std::replace(text.begin(), text.end(), '.', ',');
    return text;
}

struct Group {
    std::size_t runs = 0, ok = 0, recovered = 0, reached = 0;
    std::vector<double> test, complexity, time_to_target;
};

Group summarize(const std::vector<Score>& scores, const std::string& system, const std::string& problem,
                const std::string& variant) {
    Group group;
    for (const auto& s : scores) {
        if (s.system != system || (!problem.empty() && s.problem != problem) || (!variant.empty() && s.variant != variant)) continue;
        ++group.runs;
        if (s.status != "ok") continue;
        ++group.ok;
        group.recovered += s.recovered;
        group.test.push_back(s.test);
        group.complexity.push_back(static_cast<double>(s.complexity));
        if (std::isfinite(s.time_to_target)) {
            ++group.reached;
            group.time_to_target.push_back(s.time_to_target);
        }
    }
    return group;
}

void compare(const fs::path& plan_path, const fs::path& data, const fs::path& results,
             const std::optional<fs::path>& tex) {
    const auto plan = read_plan(plan_path);
    std::vector<Score> scores;
    for (const auto& system : systems) {
        for (const auto& row : plan) scores.push_back(score(system, row, data, results));
    }

    {
        auto output = open_output(results / "runs.csv");
        output << "system,run,problem,variant,seed,status,complexity,train_mse,validation_mse,test_mse,truth_nmse,"
                  "recovered,search_s,time_to_target_s,stop_reason,equation\n";
        for (const auto& s : scores) {
            const bool ok = s.status == "ok";
            output << s.system << ',' << s.run << ',' << s.problem << ',' << s.variant << ',' << s.seed << ',' << s.status
                   << ',' << (ok ? std::to_string(s.complexity) : "") << ',' << number(s.train) << ','
                   << number(s.validation) << ',' << number(s.test) << ',' << number(s.truth_nmse) << ','
                   << (ok ? (s.recovered ? "1" : "0") : "") << ',' << number(s.seconds) << ',' << number(s.time_to_target)
                   << ',' << s.stop_reason << ','
                   << quoted(s.equation) << '\n';
        }
    }

    std::vector<std::pair<std::string, std::string>> groups;
    for (const auto& row : plan) {
        const std::pair key{row.problem, row.variant};
        if (std::find(groups.begin(), groups.end(), key) == groups.end()) groups.push_back(key);
    }
    const std::map<std::string, std::string> names{{"cpp", "C++"}, {"pysr", "PySR"}};
    const std::map<std::string, std::string> polish{
        {"spring", "Sprężyna"}, {"projectile", "Ruch pionowy"}, {"oscillator", "Oscylator"}};
    const auto tex_problem = [&](const std::string& problem) {
        return polish.contains(problem) ? polish.at(problem) : problem;
    };

    // Time to target: median over the runs that reached the target loss ("--" if none did).
    std::ostringstream markdown;
    markdown << "# C++ vs PySR: benchmark summary\n\nGenerated by `sr_benchmark compare` from `runs.csv`. "
             << "Recovered: NMSE of test predictions against the noiseless targets <= "
             << number(recovery_threshold, 3) << ". Target reached: best train loss <= target loss of the plan; "
             << "time to target is the median over runs that reached it. Other medians are over completed runs.\n\n"
             << "| Problem | Variant | System | Completed | Recovered | Target reached | Median time to target [s] | "
                "Median test MSE | Median complexity |\n|---|---|---|---|---|---|---|---|---|\n";
    std::ostringstream table;
    table << "% Generated by sr_benchmark compare; do not edit.\n"
          << "\\begin{tabular}{lllccccc}\n\\toprule\n"
          << "Zależność & Wariant & System & Odtw. & Cel & Czas do celu [s] & MSE test. & Złożoność \\\\\n"
          << "\\midrule\n";
    const auto markdown_row = [&](const Group& group) {
        markdown << group.ok << "/" << group.runs << " | " << group.recovered << "/" << group.runs << " | "
                 << group.reached << "/" << group.runs << " | " << fixed(median(group.time_to_target), 3) << " | "
                 << scientific(median(group.test)) << " | " << fixed(median(group.complexity), 0) << " |\n";
    };
    const auto tex_row = [&](const Group& group) {
        table << group.recovered << "/" << group.runs << (group.ok < group.runs ? "$^{*}$" : "") << " & "
              << group.reached << "/" << group.runs << " & " << tex_seconds(median(group.time_to_target)) << " & "
              << tex_number(median(group.test)) << " & " << fixed(median(group.complexity), 0) << " \\\\\n";
    };
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const auto& [problem, variant] = groups[g];
        for (const auto& system : systems) {
            const auto group = summarize(scores, system, problem, variant);
            markdown << "| " << problem << " | " << variant << " | " << names.at(system) << " | ";
            markdown_row(group);
            table << (system == systems.front() ? tex_problem(problem) : "") << " & "
                  << (system == systems.front() ? (variant == "clean" ? "bez szumu" : "z szumem") : "") << " & "
                  << names.at(system) << " & ";
            tex_row(group);
        }
        if (g + 1 < groups.size()) table << (groups[g + 1].first != problem ? "\\midrule\n" : "\\addlinespace\n");
    }
    table << "\\midrule\n";
    markdown << "\n| System | Completed | Recovered | Target reached | Median time to target [s] | Median test MSE | "
                "Median complexity |\n|---|---|---|---|---|---|---|\n";
    for (const auto& system : systems) {
        const auto group = summarize(scores, system, "", "");
        markdown << "| " << names.at(system) << " | ";
        markdown_row(group);
        table << (system == systems.front() ? "\\multicolumn{2}{l}{Razem}" : "\\multicolumn{2}{l}{}") << " & "
              << names.at(system) << " & ";
        tex_row(group);
    }
    table << "\\bottomrule\n\\end{tabular}\n";

    markdown << "\n## All runs\n\n| System | Run | Status | Complexity | Test MSE | NMSE vs truth | Time to target [s] | "
                "Search [s] | Formula |\n|---|---|---|---|---|---|---|---|---|\n";
    std::ostringstream runs;
    runs << "% Generated by sr_benchmark compare; do not edit.\n"
         << "\\begin{tabular}{llc|cccc|cccc}\n\\toprule\n"
         << "& & & \\multicolumn{4}{c|}{C++} & \\multicolumn{4}{c}{PySR} \\\\\n"
         << "Zależność & Szum & Ziarno & Złoż. & MSE test. & $\\mathrm{NMSE}_{\\mathrm{true}}$ & Cel [s]\n"
         << " & Złoż. & MSE test. & $\\mathrm{NMSE}_{\\mathrm{true}}$ & Cel [s] \\\\\n\\midrule\n";
    for (const auto& s : scores) {
        markdown << "| " << names.at(s.system) << " | " << s.run << " | " << s.status << " | "
                 << (s.status == "ok" ? std::to_string(s.complexity) : "") << " | " << scientific(s.test) << " | "
                 << scientific(s.truth_nmse) << " | " << fixed(s.time_to_target, 3) << " | " << fixed(s.seconds, 1)
                 << " | `" << s.equation << "` |\n";
        if (s.system != systems.front()) continue;
        // One LaTeX row per run with both systems side by side.
        const auto other = std::find_if(scores.begin(), scores.end(), [&](const Score& o) {
            return o.system != s.system && o.run == s.run;
        });
        const auto cells = [](const Score& x) {
            if (x.status != "ok") return std::string("\\multicolumn{4}{c}{") + x.status + "}";
            return std::to_string(x.complexity) + " & " + tex_number(x.test) + " & " + tex_number(x.truth_nmse) +
                   " & " + tex_seconds(x.time_to_target);
        };
        runs << tex_problem(s.problem) << " & " << (s.variant == "clean" ? "bez" : "z") << " & " << s.seed << " & " << cells(s)
             << " & " << cells(*other) << " \\\\\n";
    }
    runs << "\\bottomrule\n\\end{tabular}\n";

    {
        auto output = open_output(results / "summary.md");
        output << markdown.str();
        if (fs::exists(results / "microbenchmark_cpp.csv")) {
            output << "\n## Expression evaluation microbenchmark\n\n| System | Problem | Nodes | ns per row |\n|---|---|---|---|\n";
            for (const auto* file : {"microbenchmark_cpp.csv", "microbenchmark_pysr.csv"}) {
                if (!fs::exists(results / file)) continue;
                for (const auto& row : read_table(results / file)) {
                    output << "| " << names.at(row.at("system")) << " | " << row.at("problem") << " | "
                           << row.at("nodes") << " | " << fixed(to_double(row.at("ns_per_row")), 2) << " |\n";
                }
            }
        }
    }
    if (tex) {
        auto output = open_output(*tex / "results_table.tex");
        output << table.str();
        auto per_run = open_output(*tex / "runs_table.tex");
        per_run << runs.str();
    }
    std::cout << markdown.str().substr(0, markdown.str().find("\n## All runs"));
}

std::vector<std::size_t> parse_seeds(const std::string& text) {
    std::vector<std::size_t> seeds;
    for (const auto& part : split(text, ',')) seeds.push_back(to_size(part));
    if (seeds.empty()) throw std::invalid_argument("No seeds given");
    return seeds;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> args(argv + 1, argv + argc);
        if (args.empty()) throw std::invalid_argument(usage);
        const auto option = [&](const std::string& name, std::size_t first) -> std::optional<std::string> {
            for (std::size_t i = first; i + 1 < args.size(); ++i) {
                if (args[i] == name) return args[i + 1];
            }
            return std::nullopt;
        };
        const auto& command = args[0];
        if (command == "plan" && args.size() >= 3) {
            const double budget = to_double(option("--budget", 3).value_or("90"));
            if (!std::isfinite(budget) || budget <= 0) throw std::invalid_argument("--budget must be positive");
            make_plan(args[1], args[2], budget, parse_seeds(option("--seeds", 3).value_or("0,1,2")));
        } else if (command == "search" && args.size() >= 4) {
            search(args[1], args[2], args[3], option("--only", 4));
        } else if (command == "eval" && args.size() >= 3) {
            eval_benchmark(args[1], args[2], to_double(option("--seconds", 3).value_or("2")));
        } else if (command == "compare" && args.size() >= 4) {
            compare(args[1], args[2], args[3], args.size() >= 5 && !args[4].starts_with("--")
                                                    ? std::optional<fs::path>(args[4]) : std::nullopt);
        } else {
            throw std::invalid_argument(usage);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
