#pragma once

// Records a search through sr::SearchObserver (which does not change the run) for progress.csv
// and for the JSON trace read by presentation/visualizer.html and pipeline.html.
#include "sr/search.hpp"

#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace search_app {

struct Scored {  // expression with its train loss
    std::string expression;
    double loss;
};

struct Refinement {  // hall-of-fame entry improved by the end-of-iteration constant optimization
    std::size_t complexity;
    double before, after;
    std::string expression;
};

struct SnapshotRecord {
    std::size_t iterations, offspring;
    double seconds;
    std::vector<std::pair<std::size_t, double>> population;  // complexity, train loss
    std::vector<sr::Candidate> front;
    std::vector<Refinement> refined;
    std::map<std::string, std::size_t> counts;  // operations and outcomes of the offspring since the previous snapshot
};

struct DrawRecord {
    std::vector<Scored> contestants;  // best first
    std::size_t winner = 0;
};

struct EventRecord {
    std::size_t cycle, iteration, inadmissible, replaced;
    std::string operation, parent, second, child;
    double parent_loss, child_loss;
    bool optimized, new_best;
    // Details for the pipeline view.
    DrawRecord tournament;
    std::optional<DrawRecord> second_tournament;
    std::vector<double> mutation_probabilities;  // per Variation::Mutation, given that a mutation is chosen
    Scored proposal;                             // before constant optimization
    std::optional<Scored> hall_before;           // previous hall-of-fame entry of the child's complexity
    bool hall_updated;
    Scored removed;                              // replaced oldest member
};

class RunRecorder {
public:
    // Installs the observers into `options`, which must outlive the search. Snapshots are always
    // recorded; offspring events only with `record_events` (the whole first iteration and every
    // cycle that improved the best loss, at most 400). `variables` are the search variables.
    void attach(sr::SearchOptions& options, std::vector<std::string> variables, bool record_events);

    void write_progress_csv(const std::filesystem::path& path) const;
    void write_trace(const std::filesystem::path& path, const std::string& label, const sr::SearchOptions& options,
                     const std::vector<sr::Dataset>& data, const sr::SearchResult& result,
                     std::optional<double> test_loss) const;

private:
    void on_iteration(const sr::IterationSnapshot& snapshot);
    void on_offspring(const sr::OffspringEvent& event);
    std::vector<double> mutation_probabilities(const sr::Expression& parent);

    const sr::SearchOptions* options_ = nullptr;
    std::vector<std::string> variables_;
    std::optional<sr::Variation> variation_;  // created once the search has validated the options
    std::vector<SnapshotRecord> snapshots_;
    std::vector<EventRecord> events_;
    std::vector<Scored> initial_population_, initial_hall_;
    std::map<std::size_t, Scored> hall_mirror_;  // hall of fame as known from the events and snapshots
    std::map<std::string, std::size_t> counts_;  // offspring statistics since the last snapshot
    double best_so_far_ = std::numeric_limits<double>::infinity();
};

} // namespace search_app
