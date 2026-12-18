
#include "sfizz/parser/Parser.h"
#include "sfizz/parser/ParserListener.h"
#include "sfizz/Opcode.h"
#include "sfizz/Filesystem.h"
#define CXXOPTS_NO_REGEX
#include <cxxopts.hpp>
#include <iostream>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

#define LOG_ERROR(ostream) std::cerr  << ostream << '\n'
#define ERROR_IF(check, ostream) if ((check)) { LOG_ERROR(ostream); std::exit(-1); }

namespace {

// Check if an opcode name matches a random-inducing pattern whose default
// value is already deterministic. These opcodes can be safely removed.
bool isRemovableRandomOpcode(const std::string& name)
{
    static const std::regex pattern(
        R"(^(delay_random|offset_random|amp_random|gain_random|pitch_random|lorand|hirand|fil\d*_random|cutoff\d*_random)$)");
    return std::regex_match(name, pattern);
}

// Check if an opcode is an LFO wave set to RandomSH (12).
// Returns the replacement value (0 = Triangle) or empty if not matching.
bool isRandomLFOWave(const std::string& name, const std::string& value, std::string& newValue)
{
    static const std::regex namePattern(
        R"(^(lfo\d+_wave\d*|amplfo_wave|pitchlfo_wave|fillfo_wave)$)");
    if (!std::regex_match(name, namePattern))
        return false;

    // Match value "12", "12.0", "12.00" etc. but not "120" or "12.5"
    static const std::regex valuePattern(R"(^12(?:\.0+)?$)");
    if (!std::regex_match(value, valuePattern))
        return false;

    newValue = "0";
    return true;
}

// Check if oscillator_phase has a negative value (random phase).
bool isRandomOscillatorPhase(const std::string& name, const std::string& value)
{
    if (name != "oscillator_phase")
        return false;

    static const std::regex negativePattern(R"(^-\d+(\.\d+)?$)");
    return std::regex_match(value, negativePattern);
}

class UnrandomizeListener : public sfz::ParserListener {
public:
    explicit UnrandomizeListener(std::ostream& out) : out_(out) {}

    void onParseFullBlock(const std::string& header, const std::vector<sfz::Opcode>& opcodes) override
    {
        out_ << '<' << header << '>';

        for (const auto& opcode : opcodes) {
            std::string newValue;

            if (isRemovableRandomOpcode(opcode.name))
                continue;

            if (isRandomOscillatorPhase(opcode.name, opcode.value))
                continue;

            if (isRandomLFOWave(opcode.name, opcode.value, newValue)) {
                out_ << ' ' << opcode.name << '=' << newValue;
                continue;
            }

            out_ << ' ' << opcode.name << '=' << opcode.value;
        }

        out_ << '\n';
    }

    void onParseError(const sfz::SourceRange& /*range*/, const std::string& message) override
    {
        std::cerr << "Parse error: " << message << '\n';
        hasErrors_ = true;
    }

    bool hasErrors() const { return hasErrors_; }

private:
    std::ostream& out_;
    bool hasErrors_ = false;
};

} // namespace

int main(int argc, char** argv)
{
    cxxopts::Options options("sfizz-unrandomize", "Convert an SFZ file to a deterministic form by removing randomness-inducing opcodes. Includes and defines are expanded inline.");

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

    std::ofstream out(output, std::ios::trunc);
    ERROR_IF(!out, "Failed to open output file " << output.string());

    UnrandomizeListener listener(out);
    sfz::Parser parser;
    parser.setListener(&listener);
    parser.parseFile(input);

    ERROR_IF(listener.hasErrors(), "Failed to parse input file " << input.string());

    return 0;
}
