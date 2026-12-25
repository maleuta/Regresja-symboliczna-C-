#include "report.hpp"

#include "sr/text.hpp"

#include <fstream>
#include <iomanip>
#include <ostream>
#include <stdexcept>

namespace search_app {

using sr::text::join, sr::text::json_number, sr::text::json_string;

void print_report(std::ostream& output, const sr::SearchOptions& options, const sr::SearchResult& result,
                  std::optional<double> test_loss) {
    const auto& stats = result.statistics;
    output << "Operators: unary [" << join(options.unary_operators) << "], binary [" << join(options.binary_operators)
           << "], loss " << options.loss << ", seed " << options.seed << "\nStopped by "
           << sr::to_string(stats.stop_reason) << " after " << stats.iterations << " iteration(s), " << stats.offspring
           << " offspring, " << stats.loss_evaluations << " loss evaluations in " << std::setprecision(3)
           << stats.seconds << " s"
           << "\nUndefined arithmetic: " << stats.failed_evaluations
           << ", inadmissible proposals: " << stats.inadmissible_proposals
           << ", offspring kept as parent copy: " << stats.rejected_offspring << "\n\nHall of fame:\n";
    sr::write_hall_of_fame_csv(output, result);

    const auto& best = result.best;
    output << "\nSelected: " << best.expression.to_string() << "\nComplexity: " << best.complexity() << "\nTrain "
           << options.loss << ": " << json_number(best.train_loss);
    if (best.validation_loss) output << "\nValidation " << options.loss << ": " << json_number(*best.validation_loss);
    if (test_loss) output << "\nTest " << options.loss << ": " << json_number(*test_loss);
    output << '\n';
}

void write_result_files(const std::filesystem::path& directory, const sr::SearchOptions& options,
                        const sr::SearchResult& result, std::optional<double> test_loss) {
    std::filesystem::create_directories(directory);
    std::ofstream hall(directory / "hall_of_fame.csv");
    sr::write_hall_of_fame_csv(hall, result);
    const auto& stats = result.statistics;
    const auto& best = result.best;
    std::ofstream json(directory / "result.json");
    json << "{\n  \"system\": \"sr-cpp\",\n  \"seed\": " << options.seed
         << ",\n  \"population_size\": " << options.population_size
         << ",\n  \"iterations_requested\": " << options.iterations << ",\n  \"loss\": " << json_string(options.loss)
         << ",\n  \"unary_operators\": " << json_string(join(options.unary_operators))
         << ",\n  \"binary_operators\": " << json_string(join(options.binary_operators))
         << ",\n  \"max_size\": " << options.constraints.max_size << ",\n  \"max_depth\": " << options.constraints.max_depth
         << ",\n  \"stop_reason\": " << json_string(sr::to_string(stats.stop_reason))
         << ",\n  \"iterations\": " << stats.iterations << ",\n  \"offspring\": " << stats.offspring
         << ",\n  \"loss_evaluations\": " << stats.loss_evaluations
         << ",\n  \"failed_evaluations\": " << stats.failed_evaluations
         << ",\n  \"inadmissible_proposals\": " << stats.inadmissible_proposals
         << ",\n  \"rejected_offspring\": " << stats.rejected_offspring << ",\n  \"search_s\": " << json_number(stats.seconds)
         << ",\n  \"equation\": " << json_string(best.expression.to_string()) << ",\n  \"complexity\": " << best.complexity()
         << ",\n  \"train_loss\": " << json_number(best.train_loss)
         << ",\n  \"validation_loss\": " << (best.validation_loss ? json_number(*best.validation_loss) : "null")
         << ",\n  \"test_loss\": " << (test_loss ? json_number(*test_loss) : "null") << "\n}\n";
    if (!hall || !json) throw std::runtime_error("Cannot write results to " + directory.string());
}

} // namespace search_app
