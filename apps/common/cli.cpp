#include "cli.hpp"

#include <iostream>

namespace cli {

Arguments::Arguments(const std::vector<std::string>& arguments, const Spec& spec) {
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto& argument = arguments[i];
        if (argument == "--help") {
            help_ = true;
        } else if (spec.flags.contains(argument)) {
            flags_.insert(argument);
        } else if (spec.options.contains(argument)) {
            if (i + 1 >= arguments.size()) throw UsageError("Missing value for " + argument);
            values_[argument].push_back(arguments[++i]);
        } else if (argument.starts_with("--")) {
            throw UsageError("Unknown option " + argument);
        } else {
            positional_.push_back(argument);
        }
    }
}

const std::string& Arguments::positional(std::size_t index) const {
    if (index >= positional_.size()) throw UsageError("Missing argument");
    return positional_[index];
}

std::optional<std::string> Arguments::value(const std::string& name) const {
    const auto found = values_.find(name);
    if (found == values_.end()) return std::nullopt;
    return found->second.back();
}

std::vector<std::string> Arguments::values(const std::string& name) const {
    const auto found = values_.find(name);
    return found == values_.end() ? std::vector<std::string>{} : found->second;
}

std::string Arguments::value_or(const std::string& name, const std::string& fallback) const {
    return value(name).value_or(fallback);
}

std::vector<std::string> arguments(int argc, char** argv) { return {argv + 1, argv + argc}; }

int run(const std::string& usage, const std::function<void()>& body) {
    try {
        body();
        return 0;
    } catch (const UsageError& error) {
        std::cerr << error.what() << '\n' << usage;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}

} // namespace cli
