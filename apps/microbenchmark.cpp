// Microbenchmark for expression evaluation (recursive evaluate vs compiled predict) and constant optimization.
#include "sr/expression.hpp"
#include "sr/problems.hpp"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr const char* usage =
    "Usage: sr_microbenchmark [--rows N] [--repeats R] [--output FILE.csv]\n"
    "Measures recursive evaluate() vs compiled predict() across expression sizes.\n";

std::size_t to_size(std::string_view text) {
    std::size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || value == 0) {
        throw std::invalid_argument("Expected a positive integer: " + std::string(text));
    }
    return value;
}

struct BenchmarkRow {
    std::string label;
    std::size_t complexity;
    std::size_t rows;
    std::size_t repeats;
    double evaluate_ms;
    double predict_ms;
    double evaluate_ns_per_eval;
    double predict_ns_per_eval;
    double speedup;
};

} // namespace

int main(int argc, char** argv) {
    try {
        std::size_t rows = 2048;
        std::size_t repeats = 200;
        std::optional<std::filesystem::path> output_path;

        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            const auto next = [&]() -> std::string {
                if (i + 1 >= argc) throw std::invalid_argument("Missing value for " + arg);
                return argv[++i];
            };
            if (arg == "--help") {
                std::cout << usage;
                return 0;
            } else if (arg == "--rows") {
                rows = to_size(next());
            } else if (arg == "--repeats") {
                repeats = to_size(next());
            } else if (arg == "--output") {
                output_path = next();
            } else {
                throw std::invalid_argument("Unknown option: " + arg + "\n" + usage);
            }
        }

        const auto problem = sr::physical_problems()[2];  // oscillator: t in [0, 4]
        const auto data = sr::generate_data(problem, rows, 20261207);
        sr::FunctionRegistry functions;

        const std::vector<std::pair<std::string, sr::Expression>> expressions{
            {"spring_5", sr::parse_expression("+( *(2.5, t), 0.75 )")},
            {"oscillator_8", sr::parse_expression("*(1.5, cos(+(*(2.0, t), 0.3)))")},
            {"poly_15", sr::parse_expression("+(+(*(1.2, t), *(t, *(t, -0.5))), *(cos(+(t, 0.3)), +(t, 1.1)))")},
            {"deep_19", sr::parse_expression("*(1.5, cos(+(+(*(2.0, t), 0.3), /(*(0.1, square(t)), +(1.0, square(t))))))")},
        };

        std::vector<BenchmarkRow> results;
        volatile double sink = 0;  // prevents dead-code elimination of benchmarked calls

        for (const auto& [label, expr] : expressions) {
            // Warmup once
            double warm = 0;
            for (const auto& row : data.inputs) warm += sr::evaluate(expr, functions, data.feature_names, row);
            const auto warm_pred = sr::predict(expr, functions, data);
            sink = warm + (warm_pred.empty() ? 0.0 : warm_pred[0]);

            const auto t0 = std::chrono::steady_clock::now();
            double eval_acc = 0;
            for (std::size_t r = 0; r < repeats; ++r) {
                for (const auto& row : data.inputs) {
                    eval_acc += sr::evaluate(expr, functions, data.feature_names, row);
                }
            }
            const auto t1 = std::chrono::steady_clock::now();

            double pred_acc = 0;
            for (std::size_t r = 0; r < repeats; ++r) {
                const auto preds = sr::predict(expr, functions, data);
                for (const double v : preds) pred_acc += v;
            }
            const auto t2 = std::chrono::steady_clock::now();
            sink = eval_acc + pred_acc;

            const double eval_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            const double pred_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();
            const double total_evals = static_cast<double>(rows) * static_cast<double>(repeats);
            const double eval_ns = (eval_ms * 1e6) / total_evals;
            const double pred_ns = (pred_ms * 1e6) / total_evals;
            results.push_back({label, expr.size(), rows, repeats, eval_ms, pred_ms, eval_ns, pred_ns,
                               pred_ms > 0 ? eval_ms / pred_ms : 0.0});
        }
        (void)sink;

        std::cout.imbue(std::locale::classic());
        std::cout << "Expression evaluation microbenchmark (" << rows << " rows x " << repeats << " repeats)\n\n"
                  << std::left << std::setw(15) << "expression" << std::right << std::setw(6) << "size"
                  << std::setw(13) << "evaluate_ms" << std::setw(12) << "predict_ms"
                  << std::setw(13) << "eval_ns/row" << std::setw(13) << "pred_ns/row"
                  << std::setw(10) << "speedup" << '\n';
        for (const auto& r : results) {
            std::cout << std::left << std::setw(15) << r.label << std::right << std::setw(6) << r.complexity
                      << std::fixed << std::setprecision(2) << std::setw(13) << r.evaluate_ms
                      << std::setw(12) << r.predict_ms << std::setw(13) << r.evaluate_ns_per_eval
                      << std::setw(13) << r.predict_ns_per_eval << std::setw(9) << r.speedup << "x\n";
        }

        if (output_path) {
            if (output_path->has_parent_path()) std::filesystem::create_directories(output_path->parent_path());
            std::ofstream out(*output_path);
            out.imbue(std::locale::classic());
            out << std::setprecision(9)
                << "expression,size,rows,repeats,evaluate_ms,predict_ms,eval_ns_per_row,pred_ns_per_row,speedup\n";
            for (const auto& r : results) {
                out << r.label << ',' << r.complexity << ',' << r.rows << ',' << r.repeats << ','
                    << r.evaluate_ms << ',' << r.predict_ms << ',' << r.evaluate_ns_per_eval << ','
                    << r.predict_ns_per_eval << ',' << r.speedup << '\n';
            }
            if (!out) throw std::runtime_error("Cannot write " + output_path->string());
            std::cout << "\nSaved " << output_path->string() << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
