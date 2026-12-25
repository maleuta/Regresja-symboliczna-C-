#pragma once

// Text helpers shared by the programs and the benchmark tools: number parsing and formatting
// (always in the classic "C" locale), JSON strings and CSV tables with quoted text fields.
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace sr::text {

std::size_t parse_size(std::string_view text);  // nonnegative integer, whole text
double parse_double(const std::string& text);   // finite number, whole text
std::vector<std::string> split(const std::string& text, char separator);
std::string join(const std::vector<std::string>& items, std::string_view separator = ",");

// Shortest text with `digits` significant digits; empty for NaN (an empty CSV cell).
std::string format(double value, int digits = 17);
std::string fixed(double value, int digits);       // "--" for nonfinite values
std::string scientific(double value, int digits);  // "--" for nonfinite values

std::string json_number(double value, int digits = 17);  // "null" for nonfinite values
std::string json_string(const std::string& text);

// CSV with a header row; a field may be double-quoted ("" is a quote inside a field).
std::string csv_quote(const std::string& text);
std::vector<std::string> csv_fields(const std::string& line);
using Row = std::map<std::string, std::string>;
std::vector<Row> read_table(const std::filesystem::path& path);

// Creates the parent directories and opens the file for writing in the classic locale.
std::ofstream open_output(const std::filesystem::path& path);

} // namespace sr::text
