#pragma once

// Command-line handling shared by all programs: positional arguments, "--name value" options,
// "--flag" switches and repeated options, with one error format and one exit-code convention.
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace cli {

// Thrown for wrong usage; run() prints the message and the program's usage text.
struct UsageError : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};

struct Spec {
    std::set<std::string> options;  // take a value: --name VALUE
    std::set<std::string> flags;    // take no value: --name
};

class Arguments {
public:
    // Parses everything after `first` (argv[0] is the program). Unknown options, a missing value
    // and "--help" (reported by help()) are recognized here.
    Arguments(const std::vector<std::string>& arguments, const Spec& spec);

    bool help() const { return help_; }
    const std::vector<std::string>& positional() const { return positional_; }
    const std::string& positional(std::size_t index) const;
    bool flag(const std::string& name) const { return flags_.contains(name); }
    std::optional<std::string> value(const std::string& name) const;  // last occurrence
    std::vector<std::string> values(const std::string& name) const;   // all occurrences, in order
    std::string value_or(const std::string& name, const std::string& fallback) const;

private:
    bool help_ = false;
    std::vector<std::string> positional_;
    std::set<std::string> flags_;
    std::map<std::string, std::vector<std::string>> values_;
};

// argv without the program name.
std::vector<std::string> arguments(int argc, char** argv);

// Runs `body`; prints errors to stderr (with `usage` for UsageError) and returns the exit code.
int run(const std::string& usage, const std::function<void()>& body);

} // namespace cli
