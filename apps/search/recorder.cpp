#include "recorder.hpp"

#include "sr/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace search_app {
namespace {

using sr::text::json_number, sr::text::json_string;

Scored scored(const sr::Candidate& candidate) { return {candidate.expression.to_string(), candidate.train_loss}; }

// Six significant digits: enough for plots, keeps traces small.
std::string json_short(double value) { return json_number(value, 6); }

std::string json_strings(const std::vector<std::string>& items) {
    std::string text = "[";
    for (std::size_t i = 0; i < items.size(); ++i) text += (i ? "," : "") + json_string(items[i]);
    return text + "]";
}

std::string json_candidates(const std::vector<sr::Candidate>& front) {
    std::string text = "[";
    for (std::size_t i = 0; i < front.size(); ++i) {
        text += std::string(i ? "," : "") + "{\"c\":" + std::to_string(front[i].complexity()) +
                ",\"loss\":" + json_number(front[i].train_loss) +
                (front[i].validation_loss ? ",\"val\":" + json_number(*front[i].validation_loss) : "") +
                ",\"expr\":" + json_string(front[i].expression.to_string()) + "}";
    }
    return text + "]";
}

std::string json_scored(const Scored& item) { return "[" + json_string(item.expression) + "," + json_number(item.loss) + "]"; }

std::string json_scored_list(const std::vector<Scored>& items) {
    std::string text = "[";
    for (std::size_t i = 0; i < items.size(); ++i) text += (i ? "," : "") + json_scored(items[i]);
    return text + "]";
}

std::string json_draw(const DrawRecord& draw) {
    return "{\"c\":" + json_scored_list(draw.contestants) + ",\"w\":" + std::to_string(draw.winner) + "}";
}

DrawRecord draw_record(const sr::TournamentDraw& tournament, const sr::OffspringEvent& event) {
    DrawRecord record{{}, tournament.winner};
    for (const auto index : tournament.contestants) record.contestants.push_back(scored(event.population[index]));
    return record;
}

} // namespace

void RunRecorder::attach(sr::SearchOptions& options, std::vector<std::string> variables, bool record_events) {
    options_ = &options;
    variables_ = std::move(variables);
    options.observer.on_iteration = [this](const sr::IterationSnapshot& snapshot) { on_iteration(snapshot); };
    if (record_events) options.observer.on_offspring = [this](const sr::OffspringEvent& event) { on_offspring(event); };
}

void RunRecorder::on_iteration(const sr::IterationSnapshot& snapshot) {
    SnapshotRecord record{snapshot.iterations, snapshot.offspring, snapshot.seconds, {}, snapshot.front, {},
                          std::move(counts_)};
    counts_.clear();
    for (const auto& member : snapshot.population) record.population.emplace_back(member.complexity(), member.train_loss);
    if (snapshot.offspring == 0) {
        for (const auto& member : snapshot.population) initial_population_.push_back(scored(member));
        for (const auto& entry : snapshot.hall_of_fame) initial_hall_.push_back(scored(entry));
    }
    // Entries that differ from the mirror were improved by the end-of-iteration optimization.
    for (const auto& entry : snapshot.hall_of_fame) {
        const auto found = hall_mirror_.find(entry.complexity());
        if (found != hall_mirror_.end() && entry.train_loss < found->second.loss) {
            record.refined.push_back({entry.complexity(), found->second.loss, entry.train_loss, entry.expression.to_string()});
        }
        hall_mirror_[entry.complexity()] = scored(entry);
    }
    if (!snapshot.front.empty()) best_so_far_ = std::min(best_so_far_, snapshot.front.back().train_loss);
    snapshots_.push_back(std::move(record));
}

// Probabilities of the mutation kinds applicable to the parent, given that a mutation is chosen.
std::vector<double> RunRecorder::mutation_probabilities(const sr::Expression& parent) {
    if (!variation_) variation_.emplace(*options_, variables_);
    const auto& w = options_->mutation_weights;
    const std::array weights{w.perturb_constant, w.change_operator, w.replace_leaf,
                             w.replace_subtree,  w.insert_node,     w.delete_node};
    using M = sr::Variation::Mutation;
    const std::array kinds{M::perturb_constant, M::change_operator, M::replace_leaf,
                           M::replace_subtree,  M::insert_node,     M::delete_node};
    std::vector<double> probabilities;
    double total = 0;
    for (std::size_t k = 0; k < kinds.size(); ++k) {
        probabilities.push_back(variation_->applicable(parent, kinds[k]) ? weights[k] : 0);
        total += probabilities.back();
    }
    for (auto& p : probabilities) p = total > 0 ? p / total : 0;
    return probabilities;
}

void RunRecorder::on_offspring(const sr::OffspringEvent& event) {
    const bool new_best = event.child.train_loss < best_so_far_;
    if (new_best) best_so_far_ = event.child.train_loss;
    ++counts_[event.operation];
    if (event.optimized) ++counts_["optimized"];
    if (event.hall_of_fame_updated) ++counts_["hall_updated"];
    if (new_best) ++counts_["new_best"];
    if (!std::isfinite(event.child.train_loss)) ++counts_["undefined"];
    counts_["inadmissible"] += event.inadmissible;

    const auto found = hall_mirror_.find(event.child.complexity());
    std::optional<Scored> hall_before;
    if (found != hall_mirror_.end()) hall_before = found->second;
    if (event.hall_of_fame_updated) hall_mirror_[event.child.complexity()] = scored(event.child);

    // Keep the whole first iteration (to show the mechanics) and every cycle that improved the best loss.
    if ((event.cycle >= options_->population_size && !new_best) || events_.size() >= 400) return;
    events_.push_back({event.cycle, event.iteration, event.inadmissible, event.replaced, event.operation,
                       event.parent.expression.to_string(),
                       event.second_parent ? event.second_parent->expression.to_string() : std::string{},
                       event.child.expression.to_string(), event.parent.train_loss, event.child.train_loss,
                       event.optimized, new_best, draw_record(event.tournament, event),
                       event.second_tournament ? std::optional(draw_record(*event.second_tournament, event)) : std::nullopt,
                       event.second_parent ? std::vector<double>{} : mutation_probabilities(event.parent.expression),
                       scored(event.proposal), hall_before, event.hall_of_fame_updated,
                       scored(event.population[event.replaced])});
}

void RunRecorder::write_progress_csv(const std::filesystem::path& path) const {
    std::ofstream progress(path);
    progress.imbue(std::locale::classic());
    progress << std::setprecision(17) << "iterations,offspring,seconds,best_train_loss,front_size\n";
    for (const auto& snapshot : snapshots_) {
        progress << snapshot.iterations << ',' << snapshot.offspring << ',' << snapshot.seconds << ','
                 << (snapshot.front.empty() ? "" : json_number(snapshot.front.back().train_loss)) << ','
                 << snapshot.front.size() << '\n';
    }
    if (!progress) throw std::runtime_error("Cannot write " + path.string());
}

void RunRecorder::write_trace(const std::filesystem::path& path, const std::string& label,
                              const sr::SearchOptions& options, const std::vector<sr::Dataset>& data,
                              const sr::SearchResult& result, std::optional<double> test_loss) const {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream trace(path);
    trace.imbue(std::locale::classic());
    const auto& train = data[0];
    trace << "{\"label\":" << json_string(label) << ",\"features\":" << json_strings(train.feature_names)
          << ",\"target\":" << json_string(train.target_name) << ",\"rows\":[";
    const std::size_t stride = std::max<std::size_t>(1, train.inputs.size() / 200);
    for (std::size_t row = 0, written = 0; row < train.inputs.size(); row += stride, ++written) {
        trace << (written ? "," : "") << '[';
        for (const double x : train.inputs[row]) trace << json_short(x) << ',';
        trace << json_short(train.targets[row]) << ']';
    }
    const auto& w = options.mutation_weights;
    trace << "],\"options\":{\"seed\":" << options.seed << ",\"population_size\":" << options.population_size
          << ",\"iterations\":" << options.iterations << ",\"tournament_size\":" << options.tournament_size
          << ",\"tournament_win_probability\":" << json_number(options.tournament_win_probability)
          << ",\"crossover_probability\":" << json_number(options.crossover_probability)
          << ",\"unary\":" << json_strings(options.unary_operators)
          << ",\"binary\":" << json_strings(options.binary_operators) << ",\"loss\":" << json_string(options.loss)
          << ",\"max_size\":" << options.constraints.max_size << ",\"max_depth\":" << options.constraints.max_depth
          << ",\"optimize_probability\":" << json_number(options.optimize_probability)
          << ",\"max_attempts\":" << options.max_attempts << ",\"initial_max_size\":" << options.initial_max_size
          << ",\"constant_scale\":" << json_number(options.constant_scale)
          << ",\"selection_tolerance\":" << json_number(options.selection_tolerance) << ",\"mutation_weights\":["
          << json_number(w.perturb_constant) << ',' << json_number(w.change_operator) << ','
          << json_number(w.replace_leaf) << ',' << json_number(w.replace_subtree) << ',' << json_number(w.insert_node)
          << ',' << json_number(w.delete_node) << "]}";
    trace << ",\"data_sizes\":[";
    for (std::size_t i = 0; i < data.size(); ++i) trace << (i ? "," : "") << data[i].targets.size();
    trace << "],\"initial_population\":" << json_scored_list(initial_population_)
          << ",\"initial_hall\":" << json_scored_list(initial_hall_) << ",\"snapshots\":[";
    for (std::size_t i = 0; i < snapshots_.size(); ++i) {
        const auto& snapshot = snapshots_[i];
        trace << (i ? "," : "") << "{\"iterations\":" << snapshot.iterations << ",\"offspring\":" << snapshot.offspring
              << ",\"seconds\":" << json_number(snapshot.seconds) << ",\"front\":" << json_candidates(snapshot.front)
              << ",\"counts\":{";
        std::size_t k = 0;
        for (const auto& [name, count] : snapshot.counts) trace << (k++ ? "," : "") << json_string(name) << ':' << count;
        trace << "},\"refined\":[";
        for (std::size_t j = 0; j < snapshot.refined.size(); ++j) {
            const auto& r = snapshot.refined[j];
            trace << (j ? "," : "") << "{\"c\":" << r.complexity << ",\"before\":" << json_number(r.before)
                  << ",\"after\":" << json_number(r.after) << ",\"expr\":" << json_string(r.expression) << '}';
        }
        trace << "],\"population\":[";
        for (std::size_t j = 0; j < snapshot.population.size(); ++j) {
            trace << (j ? "," : "") << '[' << snapshot.population[j].first << ','
                  << json_short(snapshot.population[j].second) << ']';
        }
        trace << "]}";
    }
    trace << "],\"events\":[";
    for (std::size_t i = 0; i < events_.size(); ++i) {
        const auto& event = events_[i];
        trace << (i ? "," : "") << "{\"cycle\":" << event.cycle << ",\"iteration\":" << event.iteration
              << ",\"op\":" << json_string(event.operation) << ",\"parent\":" << json_string(event.parent)
              << ",\"parent_loss\":" << json_number(event.parent_loss) << ",\"second\":" << json_string(event.second)
              << ",\"child\":" << json_string(event.child) << ",\"child_loss\":" << json_number(event.child_loss)
              << ",\"inadmissible\":" << event.inadmissible << ",\"optimized\":" << (event.optimized ? "true" : "false")
              << ",\"replaced\":" << event.replaced << ",\"new_best\":" << (event.new_best ? "true" : "false")
              << ",\"t1\":" << json_draw(event.tournament)
              << ",\"t2\":" << (event.second_tournament ? json_draw(*event.second_tournament) : "null") << ",\"p\":[";
        for (std::size_t j = 0; j < event.mutation_probabilities.size(); ++j) {
            trace << (j ? "," : "") << json_short(event.mutation_probabilities[j]);
        }
        trace << "],\"proposal\":" << json_scored(event.proposal)
              << ",\"hall_before\":" << (event.hall_before ? json_scored(*event.hall_before) : "null")
              << ",\"hall_updated\":" << (event.hall_updated ? "true" : "false")
              << ",\"removed\":" << json_scored(event.removed) << '}';
    }
    const auto& best = result.best;
    const auto& stats = result.statistics;
    trace << "],\"result\":{\"equation\":" << json_string(best.expression.to_string())
          << ",\"complexity\":" << best.complexity() << ",\"train_loss\":" << json_number(best.train_loss)
          << ",\"validation_loss\":" << (best.validation_loss ? json_number(*best.validation_loss) : "null")
          << ",\"test_loss\":" << (test_loss ? json_number(*test_loss) : "null")
          << ",\"stop_reason\":" << json_string(sr::to_string(stats.stop_reason))
          << ",\"seconds\":" << json_number(stats.seconds) << ",\"offspring\":" << stats.offspring
          << ",\"inadmissible\":" << stats.inadmissible_proposals << ",\"failed\":" << stats.failed_evaluations
          << ",\"front\":" << json_candidates(result.hall_of_fame) << "}}\n";
    if (!trace) throw std::runtime_error("Cannot write trace " + path.string());
}

} // namespace search_app
