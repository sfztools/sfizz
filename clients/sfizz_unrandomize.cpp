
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

enum class RRMode {
    Layer, // remove the round-robin opcodes: every RR region plays (layered)
    First, // keep only the first RR region of each set, drop the others
};

enum class SeqMode {
    Keep, // leave seq_length/seq_position untouched (deterministic per engine)
    Layer, // remove the seq opcodes: every sequential RR region plays (layered)
    First, // keep only the first sequential RR region of each set
};

// Check if an opcode name matches a random-inducing pattern whose default
// value is already deterministic. These opcodes can be safely removed.
bool isRemovableRandomOpcode(const std::string& name)
{
    static const std::regex pattern(
        R"(^(delay_random|offset_random|amp_random|gain_random|pitch_random|pan_random|tune_random|transpose_random|rand_note|fill_random|slide_random|ampeg\w*_random|fil\d*_random|cutoff\d*_random)$)");
    return std::regex_match(name, pattern);
}

// Random round-robin opcodes (lorand/hirand): genuinely random per note-on.
bool isRandomRROpcode(const std::string& name)
{
    return name == "lorand" || name == "hirand";
}

// Sequential round-robin opcodes (seq_length/seq_position): deterministic
// given the same event history, and often intentional articulation.
bool isSeqOpcode(const std::string& name)
{
    return name == "seq_length" || name == "seq_position";
}

// Parse a seq_position value; returns -1 when unparseable.
int parseSeqPosition(const std::string& value)
{
    try {
        size_t pos = 0;
        int result = std::stoi(value, &pos);
        return pos == value.size() ? result : -1;
    } catch (const std::exception&) {
        return -1;
    }
}

double parseLorand(const std::string& value)
{
    try {
        size_t pos = 0;
        double result = std::stod(value, &pos);
        return pos == value.size() ? result : -1;
    } catch (const std::exception&) {
        return -1;
    }
}

// Check if direction is set to random.
bool isRandomDirection(const std::string& name, const std::string& value)
{
    return name == "direction" && value == "random";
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
    UnrandomizeListener(std::ostream& out, RRMode rrMode, SeqMode seqMode)
        : out_(out), rrMode_(rrMode), seqMode_(seqMode) {}

    void onParseFullBlock(const std::string& header, const std::vector<sfz::Opcode>& opcodes) override
    {
        const bool isRegion = header == "region";

        // In "first" modes, drop the 2nd and later RR regions of each set:
        // regions with nonzero lorand (random RRs after the first, if rr-mode=first)
        // or seq_position >= 2 (sequential RRs after the first, if seq-mode=first).
        if (isRegion) {
            bool drop = false;
            for (const auto& opcode : opcodes) {
                if (rrMode_ == RRMode::First && opcode.name == "lorand" && parseLorand(opcode.value) != 0.0) {
                    drop = true;
                    break;
                }

                if (seqMode_ == SeqMode::First && opcode.name == "seq_position" && parseSeqPosition(opcode.value) >= 2) {
                    drop = true;
                    break;
                }
            }

            if (drop) {
                ++droppedRegions_;
                return;
            }
        }

        out_ << '<' << header << '>';

        for (const auto& opcode : opcodes) {
            std::string newValue;

            // Random RR opcodes are always removed from the output; in
            // "first" mode the surviving regions are the first of each set,
            // so removing the opcodes makes them play unconditionally.
            if (isRandomRROpcode(opcode.name))
                continue;

            // Sequential RR opcodes are removed only when collapsing them;
            // the default keeps them, as they are deterministic per engine.
            if (seqMode_ != SeqMode::Keep && isSeqOpcode(opcode.name))
                continue;

            if (isRemovableRandomOpcode(opcode.name))
                continue;

            if (isRandomDirection(opcode.name, opcode.value))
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
    unsigned droppedRegions() const { return droppedRegions_; }

private:
    std::ostream& out_;
    RRMode rrMode_;
    SeqMode seqMode_;
    bool hasErrors_ = false;
    unsigned droppedRegions_ = 0;
};

} // namespace

int main(int argc, char** argv)
{
    cxxopts::Options options("sfizz-unrandomize", "Convert an SFZ file to a deterministic form by removing randomness-inducing opcodes. Includes and defines are expanded inline. Write the output to a directory with the same relative layout as the input: sample paths are kept relative.");

    bool help { false };
    std::string inputPath;
    std::string outputPath;
    std::string rrModeArg { "layer" };
    std::string seqModeArg { "keep" };

    options.add_options()
        ("i,input", "Input SFZ file", cxxopts::value(inputPath))
        ("o,output", "Output SFZ file", cxxopts::value(outputPath))
        ("rr-mode", "Random round-robin (lorand/hirand) handling: 'layer' removes the opcodes so every RR region plays (layered, can raise the level); 'first' keeps only the first RR region of each set and drops the others (realistic levels)", cxxopts::value(rrModeArg))
        ("seq-mode", "Sequential round-robin (seq_length/seq_position) handling: 'keep' (default) leaves them untouched, as they are deterministic per engine and often intentional articulation; 'layer' removes them so every region plays; 'first' keeps only the first region of each set", cxxopts::value(seqModeArg))
        ("h,help", "Show help", cxxopts::value(help))
    ;

    auto params = [&]() {
        try { return options.parse(argc, argv); }
        catch (const std::exception& e) {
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

    RRMode rrMode;
    if (rrModeArg == "layer")
        rrMode = RRMode::Layer;
    else if (rrModeArg == "first")
        rrMode = RRMode::First;
    else {
        LOG_ERROR("Invalid --rr-mode '" << rrModeArg << "': expected 'layer' or 'first'");
        std::exit(-1);
    }

    SeqMode seqMode;
    if (seqModeArg == "keep")
        seqMode = SeqMode::Keep;
    else if (seqModeArg == "layer")
        seqMode = SeqMode::Layer;
    else if (seqModeArg == "first")
        seqMode = SeqMode::First;
    else {
        LOG_ERROR("Invalid --seq-mode '" << seqModeArg << "': expected 'keep', 'layer' or 'first'");
        std::exit(-1);
    }

    fs::path input = fs::current_path() / inputPath;
    fs::path output = fs::current_path() / outputPath;

    ERROR_IF(!fs::exists(input) || !fs::is_regular_file(input),
        "Input SFZ file " << input.string() << " does not exist or is not a regular file");

    std::ofstream out(output, std::ios::trunc);
    ERROR_IF(!out, "Failed to open output file " << output.string());

    UnrandomizeListener listener(out, rrMode, seqMode);
    sfz::Parser parser;
    parser.setListener(&listener);
    parser.parseFile(input);

    ERROR_IF(listener.hasErrors(), "Failed to parse input file " << input.string());

    if (listener.droppedRegions() > 0)
        std::cerr << "Dropped " << listener.droppedRegions() << " round-robin regions\n";

    return 0;
}
