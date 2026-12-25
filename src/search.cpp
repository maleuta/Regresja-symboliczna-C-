#include "sr/search.hpp"

#include "hall_of_fame.hpp"
#include "search_detail.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <numeric>
#include <ostream>
#include <stdexcept>

namespace sr {
using namespace detail;

std::string to_string(StopReason reason) {
    switch (reason) {
    case StopReason::iterations: return "iterations";
    case StopReason::time_limit: return "time_limit";
    case StopReason::target_loss: return "target_loss";
    }
    return "unknown";
}

namespace {

// One island of the population. Members are replaced in birth order, so `oldest` is the next one
// to replace; `size_counts` counts members per complexity for adaptive parsimony.
struct Island {
    std::vector<Candidate> members;
    std::size_t oldest = 0;
    std::map<std::size_t, std::size_t> size_counts;

    void add(Candidate member) {
        ++size_counts[member.complexity()];
        members.push_back(std::move(member));
    }
    void replace(std::size_t index, Candidate member) {
        --size_counts[members[index].complexity()];
        ++size_counts[member.complexity()];
        members[index] = std::move(member);
    }
};

// Validates the options and data and returns the search variables.
std::vector<std::string> checked_variables(const Dataset& train, const Dataset* validation,
                                           const SearchOptions& options, const FunctionRegistry& functions) {
    validate(options, functions, train);
    const auto variables = options.variables.empty() ? train.feature_names : options.variables;
    if (validation) {
        validation->validate();
        auto needed = variables;
        if (options.expression_template) {
            for (const auto& name : options.expression_template->outer_variables()) {
                if (!contains(needed, name)) needed.push_back(name);
            }
        }
        for (const auto& name : needed) {
            require(contains(validation->feature_names, name), "Validation data lacks variable: " + name);
        }
    }
    return variables;
}

// One run of the search. run() is the algorithm; every step is a method below it.
class Search {
public:
    Search(const Dataset& train, const Dataset* validation, const SearchOptions& options,
           const FunctionRegistry& functions);
    SearchResult run();

private:
    // Steps of the evolution, in the order run() uses them.
    void initialize_islands();
    void run_iteration(std::size_t iteration);
    void evolve_island(std::size_t iteration, std::size_t island);
    void cycle(std::size_t iteration, std::size_t island);
    void migrate(Island& island);
    SearchResult finish();

    // Building blocks.
    const Candidate& tournament(const Island& island, TournamentDraw& draw);
    double score(const Island& island, const Candidate& member) const;
    Candidate evaluated(Expression expression);
    double train_loss(const Expression& expression);
    double loss_of(std::span<const double> predictions) const;
    OptimizedExpression optimize(const Expression& expression);
    Candidate optimized(Candidate child);
    std::size_t select_model(std::vector<Candidate>& front) const;
    std::vector<Candidate> all_members() const;
    void report_snapshot();
    void report_offspring(std::size_t iteration, std::size_t island, const Candidate& parent,
                          const Candidate* second_parent, const Variation::Offspring& offspring,
                          const std::optional<Candidate>& proposal, const Candidate& child, bool optimized,
                          bool hall_updated);
    bool target_reached() const { return options_.target_loss && hall_.best_loss() <= *options_.target_loss; }
    bool out_of_time() const { return options_.time_limit_seconds && elapsed() >= *options_.time_limit_seconds; }
    double elapsed() const;
    void stop(StopReason reason);

    const std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
    const Dataset& train_;
    const Dataset* const validation_;
    const SearchOptions& options_;
    const FunctionRegistry& functions_;
    const std::vector<std::string> variables_;
    // With a template, candidates hold the learned subtree until the result is assembled.
    const ExpressionTemplate* const shape_;
    const Variation variation_;
    const LossFunction& loss_;
    Evaluator evaluator_;  // column-wise evaluation of every candidate on the training data
    const bool squared_error_;
    // Objective of the constant optimizer: +inf for trees outside the limits.
    const std::function<double(const Expression&)> objective_;
    Random random_;

    std::vector<Island> islands_;
    HallOfFame hall_;
    SearchStatistics statistics_;
    bool stopped_ = false;
    std::vector<std::size_t> order_;            // tournament scratch: member indices
    TournamentDraw first_draw_, second_draw_;   // reported to observers
    std::optional<std::size_t> last_snapshot_;  // offspring count of the previous snapshot
};

Search::Search(const Dataset& train, const Dataset* validation, const SearchOptions& options,
               const FunctionRegistry& functions)
    : train_(train), validation_(validation), options_(options), functions_(functions),
      variables_(checked_variables(train, validation, options, functions)),
      shape_(options.expression_template ? &*options.expression_template : nullptr), variation_(options, variables_),
      loss_(functions.loss(options.loss)), evaluator_(functions, train),
      squared_error_(options.loss == name(Loss::mse)),  // built-in names cannot be re-registered
      objective_([this](const Expression& expression) {
          return variation_.admissible(expression) ? train_loss(expression) : infinity;
      }),
      random_(options.seed), order_(options.population_size) {}

SearchResult Search::run() {
    initialize_islands();
    report_snapshot();
    if (target_reached()) stop(StopReason::target_loss);
    for (std::size_t iteration = 0; iteration < options_.iterations && !stopped_; ++iteration) run_iteration(iteration);
    return finish();
}

// Random admissible trees with sizes in [1, initial_max_size] on every island.
void Search::initialize_islands() {
    islands_.resize(options_.populations);
    const std::size_t initial_max = std::min(options_.initial_max_size, options_.constraints.max_size);
    for (auto& island : islands_) {
        island.members.reserve(options_.population_size);
        for (std::size_t i = 0; i < options_.population_size; ++i) {
            island.add(evaluated(variation_.random_tree(random_, uniform_size(random_, 1, initial_max))));
            hall_.record(island.members.back());
        }
    }
}

// Every island evolves for population_size cycles and then receives migrants. At the end of the
// iteration the constants of the hall-of-fame entries are refined.
void Search::run_iteration(std::size_t iteration) {
    for (std::size_t island = 0; island < islands_.size() && !stopped_; ++island) {
        evolve_island(iteration, island);
        if (!stopped_) migrate(islands_[island]);
    }
    if (stopped_) {
        report_snapshot();
        return;
    }
    hall_.refine([this](const Expression& expression) { return optimize(expression); });
    ++statistics_.iterations;
    report_snapshot();
    if (target_reached()) stop(StopReason::target_loss);
}

void Search::evolve_island(std::size_t iteration, std::size_t island) {
    for (std::size_t c = 0; c < options_.population_size; ++c) {
        if (out_of_time()) {
            stop(StopReason::time_limit);
            return;
        }
        cycle(iteration, island);
        if (target_reached()) {
            stop(StopReason::target_loss);
            return;
        }
    }
}

// One evolution cycle: select a parent, vary it, simplify, evaluate, sometimes optimize the
// constants, update the hall of fame and replace the island's oldest member.
void Search::cycle(std::size_t iteration, std::size_t island_index) {
    auto& island = islands_[island_index];
    const Candidate& parent = tournament(island, first_draw_);
    const Candidate* second_parent = nullptr;
    Variation::Offspring offspring;
    if (chance(random_, options_.crossover_probability)) {
        second_parent = &tournament(island, second_draw_);
        offspring = variation_.crossover(parent.expression, second_parent->expression, random_);
    } else {
        offspring = variation_.mutate(parent.expression, random_);
    }
    statistics_.inadmissible_proposals += offspring.inadmissible;
    if (options_.simplify && offspring.expression) {
        auto simpler = simplify(*offspring.expression, functions_);
        if (variation_.admissible(simpler)) offspring.expression = std::move(simpler);
    }
    // Without an admissible proposal the child is a copy of the parent.
    Candidate child = offspring.expression ? evaluated(std::move(*offspring.expression)) : parent;
    if (!offspring.expression) ++statistics_.rejected_offspring;

    bool optimized_child = false;
    std::optional<Candidate> proposal;  // pre-optimization child, kept only for observers
    if (chance(random_, options_.optimize_probability) && !child.expression.constants().empty()) {
        optimized_child = true;
        if (options_.observer.on_offspring) proposal = child;
        child = optimized(std::move(child));
    }
    const bool hall_updated = hall_.record(child);
    report_offspring(iteration, island_index, parent, second_parent, offspring, proposal, child, optimized_child,
                     hall_updated);
    island.replace(island.oldest, std::move(child));
    island.oldest = (island.oldest + 1) % island.members.size();
    ++statistics_.offspring;
}

// With several islands, migration_fraction of the island's members (chosen at random) are
// replaced by copies of random Pareto-front entries.
void Search::migrate(Island& island) {
    if (options_.populations < 2) return;
    const auto migrants = static_cast<std::size_t>(
        std::lround(options_.migration_fraction * static_cast<double>(options_.population_size)));
    if (migrants == 0) return;
    const auto front = hall_.pareto_front();
    if (front.empty()) return;
    for (std::size_t m = 0; m < migrants; ++m) {
        island.replace(uniform_index(random_, island.members.size()), front[uniform_index(random_, front.size())]);
    }
}

// The Pareto front of the hall of fame becomes the result; the model is selected on validation data.
SearchResult Search::finish() {
    std::vector<Candidate> front = hall_.pareto_front();
    if (front.empty()) throw std::runtime_error("Search found no candidate with a finite loss");
    auto population = all_members();
    if (shape_) {
        for (auto& candidate : front) candidate.expression = shape_->apply(candidate.expression);
        for (auto& member : population) member.expression = shape_->apply(member.expression);
    }
    const std::size_t chosen = select_model(front);
    statistics_.seconds = elapsed();
    Candidate best = front[chosen];
    return SearchResult{std::move(front), std::move(best), std::move(population), statistics_};
}

// Distinct contestants by a partial Fisher-Yates shuffle, ranked by score; the k-th best wins
// with probability p(1-p)^k (the last one takes the rest).
const Candidate& Search::tournament(const Island& island, TournamentDraw& draw) {
    std::iota(order_.begin(), order_.end(), std::size_t{0});
    for (std::size_t k = 0; k < options_.tournament_size; ++k) {
        std::swap(order_[k], order_[k + uniform_index(random_, order_.size() - k)]);
    }
    const auto end = order_.begin() + static_cast<std::ptrdiff_t>(options_.tournament_size);
    std::stable_sort(order_.begin(), end, [&](std::size_t a, std::size_t b) {
        return score(island, island.members[a]) < score(island, island.members[b]);
    });
    draw.contestants.assign(order_.begin(), end);
    draw.winner = options_.tournament_size - 1;
    for (std::size_t k = 0; k + 1 < options_.tournament_size; ++k) {
        if (chance(random_, options_.tournament_win_probability)) {
            draw.winner = k;
            break;
        }
    }
    return island.members[draw.contestants[draw.winner]];
}

// Train loss with adaptive parsimony: multiplied by exp(scaling * share of the member's
// complexity on the island), so that common sizes lose.
double Search::score(const Island& island, const Candidate& member) const {
    if (options_.parsimony_scaling == 0) return member.train_loss;
    const double share = static_cast<double>(island.size_counts.at(member.complexity())) /
                         static_cast<double>(island.members.size());
    return member.train_loss * std::exp(options_.parsimony_scaling * share);
}

Candidate Search::evaluated(Expression expression) {
    const double value = train_loss(expression);
    return Candidate{std::move(expression), value, std::nullopt};
}

// Undefined arithmetic (division by zero, overflow, NaN) gives +inf instead of an error,
// so such candidates lose every tournament and never enter the hall of fame.
double Search::train_loss(const Expression& expression) {
    ++statistics_.loss_evaluations;
    try {
        return loss_of(shape_ ? evaluator_.predict(shape_->apply(expression)) : evaluator_.predict(expression));
    } catch (const std::domain_error&) {
        ++statistics_.failed_evaluations;
        return infinity;
    }
}

// Training loss of finite predictions; domain_error when the loss overflows.
double Search::loss_of(std::span<const double> predictions) const {
    if (!squared_error_) return mean_loss(predictions, train_.targets, loss_);
    // Built-in MSE inline: the same arithmetic as mean_loss with the "mse" function, without
    // a std::function call per row (predictions are finite, targets were validated).
    double sum = 0;
    for (std::size_t i = 0; i < predictions.size(); ++i) {
        const double difference = predictions[i] - train_.targets[i];
        sum += difference * difference;
    }
    const double mean = sum / static_cast<double>(predictions.size());
    if (!std::isfinite(mean)) throw std::domain_error("Loss overflow");
    return mean;
}

// Constant optimization of one tree. The tree is compiled once and every trial only replaces
// the constants (Evaluator::run), instead of building and compiling a new tree per trial: the
// v3 profile spent about a fifth of the time copying trees. Admissibility depends on constant
// values only through an exponent limit, and a template rewrites the tree, so these cases (and
// inadmissible trees) keep the general objective; the losses are identical either way.
OptimizedExpression Search::optimize(const Expression& expression) {
    if (shape_ || options_.constraints.exponent || !variation_.admissible(expression)) {
        return optimize_constants(expression, objective_, options_.optimization);
    }
    evaluator_.compile(expression);
    const ConstantObjective objective = [this](std::span<const double> constants) {
        ++statistics_.loss_evaluations;
        try {
            return loss_of(evaluator_.run(constants));
        } catch (const std::domain_error&) {
            ++statistics_.failed_evaluations;
            return infinity;
        }
    };
    return optimize_constant_values(expression, objective, options_.optimization);
}

// The child with optimized constants, if that lowers its loss.
Candidate Search::optimized(Candidate child) {
    auto result = optimize(child.expression);
    if (result.loss < child.train_loss) return {std::move(result.expression), result.loss, std::nullopt};
    return child;
}

// Model selection, returns the index into `front`: the least complex entry whose selection loss
// (validation loss when available) is <= max(min_loss * (1 + tolerance), 1e-12 * loss of the
// simplest entry). The second term treats round-off-level losses as equal.
std::size_t Search::select_model(std::vector<Candidate>& front) const {
    if (validation_) {
        for (auto& candidate : front) {
            try {
                candidate.validation_loss =
                    mean_loss(predict(candidate.expression, functions_, *validation_), validation_->targets, loss_);
            } catch (const std::domain_error&) {
                candidate.validation_loss = infinity;
            }
        }
    }
    const bool use_validation = validation_ && std::any_of(front.begin(), front.end(), [](const Candidate& c) {
        return std::isfinite(*c.validation_loss);
    });
    const auto selection_loss = [&](const Candidate& c) { return use_validation ? *c.validation_loss : c.train_loss; };
    double minimum = infinity;
    for (const auto& candidate : front) minimum = std::min(minimum, selection_loss(candidate));
    const double simplest = selection_loss(front.front());
    const double threshold =
        std::max(minimum * (1 + options_.selection_tolerance), std::isfinite(simplest) ? 1e-12 * simplest : 0.0);
    const auto chosen = std::find_if(front.begin(), front.end(), [&](const Candidate& c) {
        return selection_loss(c) <= threshold;
    });
    return static_cast<std::size_t>(chosen - front.begin());
}

std::vector<Candidate> Search::all_members() const {
    std::vector<Candidate> members;
    for (const auto& island : islands_) members.insert(members.end(), island.members.begin(), island.members.end());
    return members;
}

void Search::report_snapshot() {
    if (!options_.observer.on_iteration || last_snapshot_ == statistics_.offspring) return;
    last_snapshot_ = statistics_.offspring;
    const auto members = all_members();
    options_.observer.on_iteration(
        {statistics_.iterations, statistics_.offspring, elapsed(), members, hall_.pareto_front(), hall_.entries()});
}

void Search::report_offspring(std::size_t iteration, std::size_t island, const Candidate& parent,
                              const Candidate* second_parent, const Variation::Offspring& offspring,
                              const std::optional<Candidate>& proposal, const Candidate& child, bool optimized,
                              bool hall_updated) {
    if (!options_.observer.on_offspring) return;
    const auto& state = islands_[island];
    options_.observer.on_offspring({iteration, statistics_.offspring,
                                    offspring.expression ? offspring.operation : std::string("parent_copy"), parent,
                                    second_parent, proposal ? *proposal : child, child, offspring.inadmissible,
                                    optimized, state.oldest, state.members, first_draw_,
                                    second_parent ? &second_draw_ : nullptr, hall_updated, island});
}

double Search::elapsed() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
}

void Search::stop(StopReason reason) {
    stopped_ = true;
    statistics_.stop_reason = reason;
}

} // namespace

SearchResult fit(const Dataset& train, const SearchOptions& options, const FunctionRegistry& functions) {
    return Search(train, nullptr, options, functions).run();
}

SearchResult fit(const Dataset& train, const Dataset& validation, const SearchOptions& options,
                 const FunctionRegistry& functions) {
    return Search(train, &validation, options, functions).run();
}

void write_hall_of_fame_csv(std::ostream& output, const SearchResult& result) {
    output.imbue(std::locale::classic());
    output << std::setprecision(17) << "complexity,train_loss,validation_loss,selected,expression\n";
    const auto best = result.best.expression.to_string();
    for (const auto& candidate : result.hall_of_fame) {
        const auto text = candidate.expression.to_string();
        output << candidate.complexity() << ',' << candidate.train_loss << ',';
        if (candidate.validation_loss) output << *candidate.validation_loss;
        output << ',' << (text == best ? 1 : 0) << ",\"" << text << "\"\n";
    }
}

} // namespace sr
