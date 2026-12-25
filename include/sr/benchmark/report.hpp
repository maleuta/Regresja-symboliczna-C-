#pragma once

// Comparison reports: runs.csv, ecdf.csv, summary.md and the LaTeX tables of the report.
#include "sr/benchmark/scoring.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace sr::benchmark {

// Writes RESULTS/runs.csv, ecdf.csv, head_to_head.csv and summary.md, and with TEX_DIR also results_table.tex,
// runs_table.tex, problems_table.tex and head_to_head.tex. Returns the console summary.
std::string write_reports(const std::vector<PlanRow>& plan, const std::vector<Score>& scores,
                          const std::filesystem::path& results, const std::optional<std::filesystem::path>& tex);

} // namespace sr::benchmark
