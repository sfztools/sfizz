
#include "sfizz/Synth.h"
#include "sfizz/Filesystem.h"
#define CXXOPTS_NO_REGEX
#include <cxxopts.hpp>
#include <iostream>
#include <string>

#define LOG_ERROR(ostream) std::cerr  << ostream << '\n'
#define ERROR_IF(check, ostream) if ((check)) { LOG_ERROR(ostream); std::exit(-1); }

int main(int argc, char** argv)
{
    cxxopts::Options options("sfizz-unrandomize", "Convert an SFZ file to a deterministic form by removing randomness-inducing opcodes.");

    bool help { false };
    std::string inputPath;
    std::string outputPath;

    options.add_options()
        ("i,input", "Input SFZ file", cxxopts::value(inputPath))
        ("o,output", "Output SFZ file", cxxopts::value(outputPath))
        ("h,help", "Show help", cxxopts::value(help))
    ;

    auto params = [&]() {
        try { return options.parse(argc, argv); }
        catch (std::exception& e) {
            LOG_ERROR(e.what());
            std::exit(-1);
        }
    }();

    if (help) {
        std::cout << options.help();
        std::exit(0);
    }

    ERROR_IF(params.count("input") != 1, "Please specify an input SFZ file using --input");
    ERROR_IF(params.count("output") != 1, "Please specify an output SFZ file using --output");

    fs::path input = fs::current_path() / inputPath;
    fs::path output = fs::current_path() / outputPath;

    ERROR_IF(!fs::exists(input) || !fs::is_regular_file(input),
        "Input SFZ file " << input.string() << " does not exist or is not a regular file");

    sfz::Synth synth;
    ERROR_IF(!synth.loadSfzFile(input), "Failed to load SFZ file " << input.string());

    synth.unrandomizeRegions();

    ERROR_IF(!synth.saveSfzFile(output), "Failed to save SFZ file " << output.string());

    return 0;
}
