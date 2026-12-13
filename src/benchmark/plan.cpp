#include "sr/benchmark/plan.hpp"

#include "sr/benchmark/scoring.hpp"
#include "sr/operators.hpp"
#include "sr/text.hpp"

#include <stdexcept>

namespace sr::benchmark {

void write_plan(const std::filesystem::path& data, const std::filesystem::path& path, double budget,
                const std::vector<std::size_t>& seeds, Suite suite) {
    if (!(budget > 0)) throw std::invalid_argument("The budget must be positive");
    if (seeds.empty()) throw std::invalid_argument("No seeds given");
    auto output = text::open_output(path);
    output << "problem,variant,seed,budget_s,max_size,max_depth,binary,unary,target_loss\n";
    const auto binary = text::join(names({Operator::add, Operator::subtract, Operator::multiply, Operator::divide}), " ");
    for (const auto& problem : problems(suite)) {
        const auto unary = text::join(problem.unary_operators, " ");
        const auto clean = read_csv(dataset_file(data, problem.name, "clean", "train"));
        const double deviation = target_standard_deviation(clean);
        for (const auto& [variant, level] : noise_levels(suite)) {
            const double sigma = level * deviation;
            const double target = level == 0 ? 1e-10 * variance(clean.targets) : 1.5 * sigma * sigma;
            for (const auto seed : seeds) {
                output << problem.name << ',' << variant << ',' << seed << ',' << text::format(budget) << ','
                       << problem.max_size << ',' << problem.max_depth << ',' << binary << ',' << unary << ','
                       << text::format(target) << '\n';
            }
        }
    }
}

std::vector<PlanRow> read_plan(const std::filesystem::path& path) {
    std::vector<PlanRow> plan;
    for (const auto& row : text::read_table(path)) {
        plan.push_back({row.at("problem"), row.at("variant"), text::parse_size(row.at("seed")),
                        text::parse_double(row.at("budget_s")), text::parse_size(row.at("max_size")),
                        text::parse_size(row.at("max_depth")), text::split(row.at("binary"), ' '),
                        row.at("unary").empty() ? std::vector<std::string>{} : text::split(row.at("unary"), ' '),
                        text::parse_double(row.at("target_loss"))});
    }
    if (plan.empty()) throw std::runtime_error("The plan contains no runs");
    return plan;
}

} // namespace sr::benchmark
