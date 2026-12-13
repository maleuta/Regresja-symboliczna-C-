#pragma once

// Console report and result files of sr_search.
#include "sr/search.hpp"

#include <filesystem>
#include <iosfwd>
#include <optional>

namespace search_app {

// Configuration, statistics, the hall of fame and the selected model with its losses.
void print_report(std::ostream& output, const sr::SearchOptions& options, const sr::SearchResult& result,
                  std::optional<double> test_loss);
// hall_of_fame.csv and result.json (field names shared with the PySR adapter).
void write_result_files(const std::filesystem::path& directory, const sr::SearchOptions& options,
                        const sr::SearchResult& result, std::optional<double> test_loss);

} // namespace search_app
