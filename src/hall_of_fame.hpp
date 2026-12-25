#pragma once

// Hall of fame of a search (internal): the best candidate of every complexity seen so far.
#include "sr/optimize.hpp"
#include "sr/options.hpp"

#include <functional>
#include <limits>
#include <map>
#include <vector>

namespace sr::detail {

class HallOfFame {
public:
    // Keeps the candidate if it is the first or the best of its complexity; returns whether it
    // became the entry. Candidates with an infinite loss are never kept.
    bool record(const Candidate& candidate);

    // Optimizes the constants of every entry whose constants have not converged yet. An entry
    // converges when a refinement no longer improves it; a newly recorded entry is refined again.
    // `optimize` returns the expression with optimized constants and its loss.
    void refine(const std::function<OptimizedExpression(const Expression&)>& optimize);

    std::vector<Candidate> entries() const;       // ascending complexity
    std::vector<Candidate> pareto_front() const;  // ascending complexity, strictly decreasing train loss
    double best_loss() const { return best_loss_; }

private:
    struct Entry {
        Candidate candidate;
        bool converged = false;
    };
    std::map<std::size_t, Entry> entries_;  // by complexity
    double best_loss_ = std::numeric_limits<double>::infinity();
};

} // namespace sr::detail
