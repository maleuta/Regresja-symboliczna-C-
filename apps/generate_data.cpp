#include "sr/benchmarks.hpp"

#include <array>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        // --suite extended: the nine further laws with a third noise level (10%).
        bool extended = false;
        if (args.size() >= 2 && args[args.size() - 2] == "--suite") {
            if (args.back() != "main" && args.back() != "extended") throw std::invalid_argument("--suite main|extended");
            extended = args.back() == "extended";
            args.resize(args.size() - 2);
        }
        if (args.empty() || args.size() > 2) {
            throw std::invalid_argument("Usage: sr_generate OUTPUT_DIRECTORY [SEED] [--suite main|extended]");
        }
        std::uint64_t seed = 20261019;
        if (args.size() == 2) {
            const std::string text(args[1]);
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), seed);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
                throw std::invalid_argument("SEED must be an unsigned integer");
            }
        }
        const std::filesystem::path output(args[0]);
        std::filesystem::create_directories(output);
        std::ofstream manifest(output / "manifest.csv");
        if (!manifest) throw std::runtime_error("Cannot write dataset manifest");
        manifest << std::setprecision(17)
                 << "problem,variant,split,rows,data_seed,noise_seed,noise_sigma,filename\n";
        const auto problems = extended ? sr::extended_problems() : sr::physical_problems();
        // Noise sigma = level * std(clean train targets); "noisy" is 1% in both suites.
        const std::vector<std::pair<std::string, double>> variants =
            extended ? std::vector<std::pair<std::string, double>>{{"clean", 0}, {"noisy", 0.01}, {"noisy10", 0.1}}
                     : std::vector<std::pair<std::string, double>>{{"clean", 0}, {"noisy", 0.01}};
        // Extended laws use their own seed block so that no dataset repeats a main-suite seed.
        const std::size_t first_index = extended ? 10 : 0;
        std::size_t files = 0;
        const std::array<std::string, 3> splits{"train", "validation", "test"};
        const std::array<std::size_t, 3> sizes{256, 128, 256};
        for (std::size_t p = 0; p < problems.size(); ++p) {
            const auto base = seed + 100 * (p + first_index);
            const auto train = sr::generate_data(problems[p], sizes[0], base);
            const double deviation = sr::target_standard_deviation(train);
            for (std::size_t split = 0; split < splits.size(); ++split) {
                const auto data_seed = base + split;
                const auto clean = sr::generate_data(problems[p], sizes[split], data_seed);
                for (std::size_t v = 0; v < variants.size(); ++v) {
                    const auto& [variant, level] = variants[v];
                    const double sigma = level * deviation;
                    // The 1% variant keeps the original noise seed; further levels use new ones.
                    const auto noise_seed = base + split + 10000 * v;
                    const std::string filename = problems[p].name + "_" + variant + "_" + splits[split] + ".csv";
                    sr::write_csv(output / filename, level > 0 ? sr::with_noise(clean, sigma, noise_seed) : clean);
                    manifest << problems[p].name << ',' << variant << ',' << splits[split] << ','
                             << sizes[split] << ',' << data_seed << ',' << (level > 0 ? noise_seed : base + split + 10000)
                             << ',' << sigma << ',' << filename << '\n';
                    ++files;
                }
            }
        }
        manifest.close();
        if (!manifest) throw std::runtime_error("Failed to write dataset manifest");
        std::cout << "Generated " << files << " CSV files and manifest.csv in " << output << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
