#include "hall_of_fame.hpp"

#include <algorithm>
#include <cmath>

namespace sr::detail {

bool HallOfFame::record(const Candidate& candidate) {
    if (!std::isfinite(candidate.train_loss)) return false;
    best_loss_ = std::min(best_loss_, candidate.train_loss);
    auto [entry, inserted] = entries_.try_emplace(candidate.complexity(), Entry{candidate, false});
    if (inserted) return true;
    if (candidate.train_loss >= entry->second.candidate.train_loss) return false;
    entry->second = {candidate, false};
    return true;
}

void HallOfFame::refine(const std::function<double(const Expression&)>& objective,
                        const ConstantOptimizationOptions& options) {
    for (auto& [complexity, entry] : entries_) {
        if (entry.converged) continue;
        auto optimized = optimize_constants(entry.candidate.expression, objective, options);
        const bool improved = optimized.loss < entry.candidate.train_loss;
        if (improved) {
            entry.candidate = {std::move(optimized.expression), optimized.loss, std::nullopt};
            best_loss_ = std::min(best_loss_, optimized.loss);
        }
        entry.converged = !improved;
    }
}

std::vector<Candidate> HallOfFame::entries() const {
    std::vector<Candidate> output;
    for (const auto& [complexity, entry] : entries_) output.push_back(entry.candidate);
    return output;
}

std::vector<Candidate> HallOfFame::pareto_front() const {
    std::vector<Candidate> front;
    for (const auto& [complexity, entry] : entries_) {
        if (front.empty() || entry.candidate.train_loss < front.back().train_loss) front.push_back(entry.candidate);
    }
    return front;
}

} // namespace sr::detail
