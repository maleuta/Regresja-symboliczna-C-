#include "sr/search.hpp"
#include "search_detail.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <numeric>
#include <ostream>
#include <set>
#include <stdexcept>

namespace sr {
using namespace detail;

// ---------------------------------------------------------------- search

std::string to_string(StopReason reason) {
    switch (reason) {
    case StopReason::iterations: return "iterations";
    case StopReason::time_limit: return "time_limit";
    case StopReason::target_loss: return "target_loss";
    }
    return "unknown";
}


namespace {

// Pareto front of the hall of fame: ascending complexity, strictly decreasing train loss.
std::vector<Candidate> pareto_front(const std::map<std::size_t, std::pair<Candidate, bool>>& hall) {
    std::vector<Candidate> front;
    for (const auto& [complexity, entry] : hall) {
        if (front.empty() || entry.first.train_loss < front.back().train_loss) front.push_back(entry.first);
    }
    return front;
}

SearchResult run_search(const Dataset& train, const Dataset* validation, const SearchOptions& options,
                        const FunctionRegistry& functions) {
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed = [&] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    };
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
    // With a template, candidates hold the learned subtree until the result is assembled.
    const ExpressionTemplate* const shape = options.expression_template ? &*options.expression_template : nullptr;
    const Variation variation(options, variables);
    const LossFunction& loss = functions.loss(options.loss);
    Evaluator evaluator(functions, train);  // column-wise evaluation of every candidate on the training data
    const bool squared_error = options.loss == name(Loss::mse);  // built-in names cannot be re-registered
    Random random(options.seed);
    SearchStatistics statistics;

    // Undefined arithmetic (division by zero, overflow, NaN) gives +inf instead of an error,
    // so such candidates lose every tournament and never enter the hall of fame.
    const auto train_loss = [&](const Expression& expression) {
        ++statistics.loss_evaluations;
        try {
            const auto predictions = shape ? evaluator.predict(shape->apply(expression)) : evaluator.predict(expression);
            if (!squared_error) return mean_loss(predictions, train.targets, loss);
            // Built-in MSE inline: the same arithmetic as mean_loss with the "mse" function, without
            // a std::function call per row (predictions are finite, targets were validated).
            double sum = 0;
            for (std::size_t i = 0; i < predictions.size(); ++i) {
                const double difference = predictions[i] - train.targets[i];
                sum += difference * difference;
            }
            const double mean = sum / static_cast<double>(predictions.size());
            if (!std::isfinite(mean)) throw std::domain_error("Loss overflow");
            return mean;
        } catch (const std::domain_error&) {
            ++statistics.failed_evaluations;
            return infinity;
        }
    };
    const std::function<double(const Expression&)> objective = [&](const Expression& expression) {
        return variation.admissible(expression) ? train_loss(expression) : infinity;
    };
    const auto evaluated = [&](Expression expression) {
        const double value = train_loss(expression);
        return Candidate{std::move(expression), value, std::nullopt};
    };

    // Hall of fame: best train loss for each complexity; the flag marks converged constants.
    std::map<std::size_t, std::pair<Candidate, bool>> hall;
    double best_loss = infinity;
    // Returns true when the candidate became the hall-of-fame entry of its complexity.
    const auto record = [&](const Candidate& candidate) {
        if (!std::isfinite(candidate.train_loss)) return false;
        best_loss = std::min(best_loss, candidate.train_loss);
        auto [entry, inserted] = hall.try_emplace(candidate.complexity(), candidate, false);
        if (inserted) return true;
        if (candidate.train_loss >= entry->second.first.train_loss) return false;
        entry->second = {candidate, false};
        return true;
    };
    const auto target_reached = [&] { return options.target_loss && best_loss <= *options.target_loss; };
    const auto out_of_time = [&] { return options.time_limit_seconds && elapsed() >= *options.time_limit_seconds; };

    std::vector<Candidate> population;
    population.reserve(options.population_size);
    const std::size_t initial_max = std::min(options.initial_max_size, options.constraints.max_size);
    for (std::size_t i = 0; i < options.population_size; ++i) {
        population.push_back(evaluated(variation.random_tree(random, uniform_size(random, 1, initial_max))));
        record(population.back());
    }

    std::vector<std::size_t> order(population.size());
    // Fills `draw` (reported to observers) and returns the selected member.
    // Number of population members of each complexity, for adaptive parsimony.
    std::map<std::size_t, std::size_t> size_counts;
    for (const auto& member : population) ++size_counts[member.complexity()];
    const auto score = [&](const Candidate& member) {
        if (options.parsimony_scaling == 0) return member.train_loss;
        const double share = static_cast<double>(size_counts[member.complexity()]) / static_cast<double>(population.size());
        return member.train_loss * std::exp(options.parsimony_scaling * share);
    };
    const auto tournament = [&](TournamentDraw& draw) -> const Candidate& {
        // Distinct contestants by a partial Fisher-Yates shuffle, then rank by score (the train loss,
        // with adaptive parsimony scaled by how common the member's complexity is).
        std::iota(order.begin(), order.end(), std::size_t{0});
        for (std::size_t k = 0; k < options.tournament_size; ++k) {
            std::swap(order[k], order[k + uniform_index(random, order.size() - k)]);
        }
        const auto end = order.begin() + static_cast<std::ptrdiff_t>(options.tournament_size);
        std::stable_sort(order.begin(), end, [&](std::size_t a, std::size_t b) {
            return score(population[a]) < score(population[b]);
        });
        draw.contestants.assign(order.begin(), end);
        draw.winner = options.tournament_size - 1;
        for (std::size_t k = 0; k + 1 < options.tournament_size; ++k) {
            if (chance(random, options.tournament_win_probability)) {
                draw.winner = k;
                break;
            }
        }
        return population[draw.contestants[draw.winner]];
    };
    TournamentDraw first_draw, second_draw;

    const auto& observer = options.observer;
    std::optional<std::size_t> last_snapshot;  // offspring count of the previous snapshot
    const auto snapshot = [&] {
        if (observer.on_iteration && last_snapshot != statistics.offspring) {
            last_snapshot = statistics.offspring;
            std::vector<Candidate> entries;
            for (const auto& [complexity, entry] : hall) entries.push_back(entry.first);
            observer.on_iteration(
                {statistics.iterations, statistics.offspring, elapsed(), population, pareto_front(hall), std::move(entries)});
        }
    };
    snapshot();

    std::size_t oldest = 0;  // members are replaced in birth order, so this index is the oldest one
    bool stop = false;
    if (target_reached()) {
        stop = true;
        statistics.stop_reason = StopReason::target_loss;
    }
    for (std::size_t iteration = 0; iteration < options.iterations && !stop; ++iteration) {
        for (std::size_t cycle = 0; cycle < options.population_size; ++cycle) {
            if (out_of_time()) {
                stop = true;
                statistics.stop_reason = StopReason::time_limit;
                break;
            }
            const Candidate& parent = tournament(first_draw);
            const Candidate* second_parent = nullptr;
            Variation::Offspring offspring;
            if (chance(random, options.crossover_probability)) {
                second_parent = &tournament(second_draw);
                offspring = variation.crossover(parent.expression, second_parent->expression, random);
            } else {
                offspring = variation.mutate(parent.expression, random);
            }
            statistics.inadmissible_proposals += offspring.inadmissible;
            if (options.simplify && offspring.expression) {
                auto simpler = sr::simplify(*offspring.expression, functions);
                if (variation.admissible(simpler)) offspring.expression = std::move(simpler);
            }
            Candidate child = offspring.expression ? evaluated(std::move(*offspring.expression)) : parent;
            if (!offspring.expression) ++statistics.rejected_offspring;
            bool optimized_child = false;
            std::optional<Candidate> proposal;  // pre-optimization child, kept only for observers
            if (chance(random, options.optimize_probability) && !child.expression.constants().empty()) {
                optimized_child = true;
                if (observer.on_offspring) proposal = child;
                auto optimized = optimize_constants(child.expression, objective, options.optimization);
                if (optimized.loss < child.train_loss) child = {std::move(optimized.expression), optimized.loss, std::nullopt};
            }
            const bool hall_updated = record(child);
            if (observer.on_offspring) {
                observer.on_offspring({iteration, statistics.offspring,
                                       offspring.expression ? offspring.operation : std::string("parent_copy"),
                                       parent, second_parent, proposal ? *proposal : child, child,
                                       offspring.inadmissible, optimized_child, oldest, population, first_draw,
                                       second_parent ? &second_draw : nullptr, hall_updated});
            }
            --size_counts[population[oldest].complexity()];
            ++size_counts[child.complexity()];
            population[oldest] = std::move(child);
            oldest = (oldest + 1) % population.size();
            ++statistics.offspring;
            if (target_reached()) {
                stop = true;
                statistics.stop_reason = StopReason::target_loss;
                break;
            }
        }
        if (stop) {
            snapshot();
            break;
        }
        // Constants of hall-of-fame entries are refined at the end of each iteration until
        // a refinement no longer improves the loss; a replaced entry is refined again.
        for (auto& [complexity, entry] : hall) {
            if (entry.second) continue;
            auto optimized = optimize_constants(entry.first.expression, objective, options.optimization);
            const bool improved = optimized.loss < entry.first.train_loss;
            if (improved) {
                entry.first = {std::move(optimized.expression), optimized.loss, std::nullopt};
                best_loss = std::min(best_loss, optimized.loss);
            }
            entry.second = !improved;
        }
        ++statistics.iterations;
        snapshot();
        if (target_reached()) {
            stop = true;
            statistics.stop_reason = StopReason::target_loss;
        }
    }

    std::vector<Candidate> front = pareto_front(hall);
    if (front.empty()) throw std::runtime_error("Search found no candidate with a finite loss");
    if (shape) {
        for (auto& candidate : front) candidate.expression = shape->apply(candidate.expression);
        for (auto& member : population) member.expression = shape->apply(member.expression);
    }
    if (validation) {
        for (auto& candidate : front) {
            try {
                candidate.validation_loss =
                    mean_loss(predict(candidate.expression, functions, *validation), validation->targets, loss);
            } catch (const std::domain_error&) {
                candidate.validation_loss = infinity;
            }
        }
    }
    const bool use_validation = validation && std::any_of(front.begin(), front.end(), [](const Candidate& c) {
        return std::isfinite(*c.validation_loss);
    });
    const auto selection_loss = [&](const Candidate& c) { return use_validation ? *c.validation_loss : c.train_loss; };
    double minimum = infinity;
    for (const auto& candidate : front) minimum = std::min(minimum, selection_loss(candidate));
    // Losses below 1e-12 of the simplest entry's loss are round-off: treat them as equal.
    const double threshold = std::max(minimum * (1 + options.selection_tolerance),
                                      std::isfinite(selection_loss(front.front())) ? 1e-12 * selection_loss(front.front()) : 0.0);
    const auto chosen = std::find_if(front.begin(), front.end(), [&](const Candidate& c) {
        return selection_loss(c) <= threshold;
    });

    statistics.seconds = elapsed();
    Candidate best = *chosen;
    return SearchResult{std::move(front), std::move(best), std::move(population), statistics};
}

} // namespace

SearchResult fit(const Dataset& train, const SearchOptions& options, const FunctionRegistry& functions) {
    return run_search(train, nullptr, options, functions);
}

SearchResult fit(const Dataset& train, const Dataset& validation, const SearchOptions& options,
                 const FunctionRegistry& functions) {
    return run_search(train, &validation, options, functions);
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
