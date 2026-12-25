#include "sr/text.hpp"

#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace sr::text {

std::size_t parse_size(std::string_view text) {
    std::size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::invalid_argument("Expected a nonnegative integer: " + std::string(text));
    }
    return value;
}

double parse_double(const std::string& text) {
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double value = 0;
    if (!(input >> value) || !input.eof() || !std::isfinite(value)) {
        throw std::invalid_argument("Expected a finite number: " + text);
    }
    return value;
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream input(text);
    while (std::getline(input, part, separator)) parts.push_back(part);
    if (!text.empty() && text.back() == separator) parts.emplace_back();
    return parts;
}

std::string join(const std::vector<std::string>& items, std::string_view separator) {
    std::string output;
    for (std::size_t i = 0; i < items.size(); ++i) output += (i ? std::string(separator) : "") + items[i];
    return output;
}

std::string format(double value, int digits) {
    if (std::isnan(value)) return "";
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(digits) << value;
    return output.str();
}

std::string fixed(double value, int digits) {
    if (!std::isfinite(value)) return "--";
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::fixed << std::setprecision(digits) << value;
    return output.str();
}

std::string scientific(double value, int digits) {
    if (!std::isfinite(value)) return "--";
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::scientific << std::setprecision(digits) << value;
    return output.str();
}

std::string json_number(double value, int digits) {
    if (!std::isfinite(value)) return "null";
    return format(value, digits);
}

std::string json_string(const std::string& text) {
    std::string output = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') output += '\\';
        output += c;
    }
    return output + '"';
}

std::string csv_quote(const std::string& text) {
    std::string output = "\"";
    for (const char c : text) {
        if (c == '"') output += '"';
        if (c != '\n' && c != '\r') output += c;
    }
    return output + '"';
}

std::vector<std::string> csv_fields(const std::string& line) {
    std::vector<std::string> fields(1);
    bool in_quotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quotes) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                fields.back() += '"';
                ++i;
            } else if (c == '"') {
                in_quotes = false;
            } else {
                fields.back() += c;
            }
        } else if (c == '"') {
            in_quotes = true;
        } else if (c == ',') {
            fields.emplace_back();
        } else if (c != '\r') {
            fields.back() += c;
        }
    }
    return fields;
}

std::vector<Row> read_table(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    std::string line;
    if (!std::getline(input, line)) throw std::runtime_error("Empty file " + path.string());
    const auto header = csv_fields(line);
    std::vector<Row> rows;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        const auto fields = csv_fields(line);
        if (fields.size() != header.size()) throw std::runtime_error("Malformed row in " + path.string());
        auto& row = rows.emplace_back();
        for (std::size_t i = 0; i < header.size(); ++i) row[header[i]] = fields[i];
    }
    return rows;
}

std::ofstream open_output(const std::filesystem::path& path) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path);
    if (!output) throw std::runtime_error("Cannot write " + path.string());
    output.imbue(std::locale::classic());
    return output;
}

} // namespace sr::text
