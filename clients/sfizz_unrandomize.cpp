
#define CXXOPTS_NO_REGEX
#include <cxxopts.hpp>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <regex>
#include <string>

#define LOG_ERROR(ostream) std::cerr  << ostream << '\n'
#define ERROR_IF(check, ostream) if ((check)) { LOG_ERROR(ostream); std::exit(-1); }

namespace fs = std::filesystem;

namespace {

// Strip a // comment from a line, returning the code part.
std::string stripComment(const std::string& line)
{
    const auto pos = line.find("//");
    return pos == std::string::npos ? line : line.substr(0, pos);
}

// Process a single line of SFZ text, neutralizing random-inducing opcodes.
std::string processLine(const std::string& line)
{
    const std::string code = stripComment(line);
    const std::string comment = line.substr(code.size());

    std::string result = code;

    // Opcodes whose default value is already deterministic: remove them.
    // Matches: delay_random, offset_random, amp_random, gain_random,
    // pitch_random, lorand, hirand, filN_random, fil_random,
    // cutoffN_random, cutoff_random
    static const std::regex removable(
        R"(\b(delay_random|offset_random|amp_random|gain_random|pitch_random|lorand|hirand|fil\d*_random|cutoff\d*_random)\s*=\s*[^\s]+)");
    result = std::regex_replace(result, removable, "");

    // oscillator_phase with a negative value means random: remove it.
    // The default (0) is deterministic.
    static const std::regex oscillatorPhase(
        R"(\boscillator_phase\s*=\s*-\d+(\.\d+)?)");
    result = std::regex_replace(result, oscillatorPhase, "");

    // LFO wave = 12 (RandomSH): remap to 0 (Triangle).
    // Matches: lfoN_wave, lfoN_waveX, amplfo_wave, pitchlfo_wave, fillfo_wave
    // Handles 12, 12.0, 12.00 etc. but not 120 or 12.5.
    static const std::regex lfoWave(
        R"(\b((?:lfo\d+_wave\d*|amplfo_wave|pitchlfo_wave|fillfo_wave)\s*=\s*)12(?:\.0+)?(?![\d.]))");
    {
        std::string replaced;
        auto begin = std::sregex_iterator(result.begin(), result.end(), lfoWave);
        auto end = std::sregex_iterator();
        auto last = result.cbegin();
        for (auto it = begin; it != end; ++it) {
            replaced.append(last, (*it)[0].first);
            replaced += (*it)[1].str();
            replaced += '0';
            last = (*it)[0].second;
        }
        replaced.append(last, result.cend());
        result = std::move(replaced);
    }

    // Collapse runs of whitespace left behind by removed opcodes
    static const std::regex multiSpace(R"([ \t]{2,})");
    result = std::regex_replace(result, multiSpace, " ");

    // Trim trailing whitespace
    static const std::regex trailingSpace(R"([ \t]+$)");
    result = std::regex_replace(result, trailingSpace, "");

    // Add back one space before a trailing comment if the line has content
    if (!comment.empty() && !result.empty())
        result += ' ';

    return result + comment;
}

} // namespace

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

    std::ifstream in(input);
    ERROR_IF(!in, "Failed to open input file " << input.string());

    std::ofstream out(output, std::ios::trunc);
    ERROR_IF(!out, "Failed to open output file " << output.string());

    std::string line;
    while (std::getline(in, line))
        out << processLine(line) << '\n';

    return 0;
}
