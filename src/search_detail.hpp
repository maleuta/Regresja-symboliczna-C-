#pragma once

// Small helpers shared by the search sources (not part of the public API).
#include "sr/options.hpp"

#include <algorithm>
#include <limits>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace sr::detail {

inline constexpr double infinity = std::numeric_limits<double>::infinity();

inline std::size_t uniform_index(Random& random, std::size_t count) {
    return std::uniform_int_distribution<std::size_t>(0, count - 1)(random);
}

inline std::size_t uniform_size(Random& random, std::size_t low, std::size_t high) {
    return std::uniform_int_distribution<std::size_t>(low, high)(random);
}

inline bool chance(Random& random, double probability) {
    return std::bernoulli_distribution(probability)(random);
}

template<class T>
const T& pick(Random& random, const std::vector<T>& items) {
    return items[uniform_index(random, items.size())];
}

inline bool contains(const std::vector<std::string>& items, const std::string& name) {
    return std::find(items.begin(), items.end(), name) != items.end();
}

inline void require(bool condition, const std::string& message) {
    if (!condition) throw std::invalid_argument(message);
}

inline bool is_probability(double value) { return std::isfinite(value) && value >= 0 && value <= 1; }

inline void require_unique(const std::vector<std::string>& names, const std::string& what) {
    std::set<std::string> seen;
    for (const auto& name : names) require(seen.insert(name).second, "Duplicate " + what + ": " + name);
}

} // namespace sr::detail
