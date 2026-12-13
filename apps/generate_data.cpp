// sr_generate: writes the CSV datasets of a benchmark suite and manifest.csv (see data/SPEC.md).
#include "common/cli.hpp"
#include "sr/problems.hpp"
#include "sr/text.hpp"

#include <iostream>

int main(int argc, char** argv) {
    const std::string usage = "Usage: sr_generate OUTPUT_DIRECTORY [SEED] [--suite main|extended]\n";
    return cli::run(usage, [&] {
        const cli::Arguments args(cli::arguments(argc, argv), {{"--suite"}, {}});
        if (args.help()) {
            std::cout << usage;
            return;
        }
        if (args.positional().empty() || args.positional().size() > 2) throw cli::UsageError("Expected 1 or 2 arguments");
        const std::filesystem::path output = args.positional(0);
        const auto seed = args.positional().size() == 2 ? sr::text::parse_size(args.positional(1)) : 20261019;
        const auto files = sr::write_datasets(output, seed, sr::parse_suite(args.value_or("--suite", "main")));
        std::cout << "Generated " << files << " CSV files and manifest.csv in " << output << '\n';
    });
}
