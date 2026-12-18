// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "Catch.h"
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#if !defined(_WIN32)
#include <sys/wait.h>
#endif

#ifndef SFIZZ_UNRANDOMIZE_BIN
#define SFIZZ_UNRANDOMIZE_BIN "sfizz_unrandomize"
#endif

namespace {

int runCommand(const std::string& command)
{
#if defined(_WIN32)
    // cmd.exe /c strips the outer quotes of a command that starts with one;
    // wrap the whole command in an extra pair of quotes to keep them intact.
    int rc = std::system(("\"" + command + "\"").c_str());
#else
    int rc = std::system(command.c_str());
    if (rc != -1 && WIFEXITED(rc))
        rc = WEXITSTATUS(rc);
#endif
    return rc;
}

int runUnrandomize(const fs::path& input, const fs::path& output, const std::string& extraArgs = "")
{
    return runCommand("\"" SFIZZ_UNRANDOMIZE_BIN "\" --input \"" + input.string() +
        "\" --output \"" + output.string() + "\" " + extraArgs);
}

std::string readFile(const fs::path& path)
{
    std::ifstream stream(path);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

size_t countOccurrences(const std::string& text, const std::string& needle)
{
    size_t count = 0;
    for (size_t pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + 1))
        ++count;

    return count;
}

void requireNoRandomOpcodes(const std::string& text)
{
    REQUIRE(text.find("lorand") == std::string::npos);
    REQUIRE(text.find("hirand") == std::string::npos);
    REQUIRE(text.find("tune_random") == std::string::npos);
    REQUIRE(text.find("direction") == std::string::npos);
}

void requireNoSeqOpcodes(const std::string& text)
{
    REQUIRE(text.find("seq_length") == std::string::npos);
    REQUIRE(text.find("seq_position") == std::string::npos);
}

// Two sequential RRs (positions 1 and 2, plus a multi-digit position 10),
// two random RRs (lorand region and a hirand-only first region), one region
// with a random opcode, and one with a random direction.
const char* fixture = R"(<group> seq_length=2
<region> sample=a.wav key=60 seq_position=1
<region> sample=b.wav key=60 seq_position=2
<region> sample=f.wav key=60 seq_position=10
<region> sample=c.wav key=61 lorand=0.5 hirand=0.75
<region> sample=d.wav key=61 hirand=0.5
<region> sample=e.wav key=62 tune_random=5
<region> sample=g.wav key=63 direction=random
)";

fs::path writeFixture(const TempDir& dir)
{
    fs::path input = dir.path / "fixture.sfz";
    std::ofstream stream(input);
    stream << fixture;
    return input;
}

} // namespace

TEST_CASE("[Unrandomize] default keeps seq opcodes and layers random RRs", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = writeFixture(dir);
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output) == 0);

    const std::string text = readFile(output);
    REQUIRE(countOccurrences(text, "<region>") == 7);
    REQUIRE(text.find("seq_length") != std::string::npos);
    REQUIRE(text.find("seq_position") != std::string::npos);
    REQUIRE(text.find("sample=b.wav") != std::string::npos);
    REQUIRE(text.find("sample=c.wav") != std::string::npos);
    requireNoRandomOpcodes(text);
}

TEST_CASE("[Unrandomize] rr-mode=first drops random RR regions but keeps seq", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = writeFixture(dir);
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output, "--rr-mode=first") == 0);

    const std::string text = readFile(output);
    REQUIRE(countOccurrences(text, "<region>") == 6);
    REQUIRE(text.find("sample=c.wav") == std::string::npos);
    REQUIRE(text.find("sample=b.wav") != std::string::npos);
    REQUIRE(text.find("sample=f.wav") != std::string::npos);
    REQUIRE(text.find("seq_position") != std::string::npos);
    requireNoRandomOpcodes(text);
}

TEST_CASE("[Unrandomize] seq-mode=first drops later sequential RRs", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = writeFixture(dir);
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output, "--seq-mode=first") == 0);

    const std::string text = readFile(output);
    REQUIRE(countOccurrences(text, "<region>") == 5);
    REQUIRE(text.find("sample=a.wav") != std::string::npos);
    REQUIRE(text.find("sample=b.wav") == std::string::npos);
    REQUIRE(text.find("sample=f.wav") == std::string::npos);
    REQUIRE(text.find("sample=c.wav") != std::string::npos);
    requireNoSeqOpcodes(text);
    requireNoRandomOpcodes(text);
}

TEST_CASE("[Unrandomize] seq-mode=layer removes seq opcodes keeping all regions", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = writeFixture(dir);
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output, "--seq-mode=layer") == 0);

    const std::string text = readFile(output);
    REQUIRE(countOccurrences(text, "<region>") == 7);
    REQUIRE(text.find("sample=b.wav") != std::string::npos);
    REQUIRE(text.find("sample=f.wav") != std::string::npos);
    requireNoSeqOpcodes(text);
    requireNoRandomOpcodes(text);
}

TEST_CASE("[Unrandomize] combined first modes drop both RR kinds", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = writeFixture(dir);
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output, "--rr-mode=first --seq-mode=first") == 0);

    const std::string text = readFile(output);
    REQUIRE(countOccurrences(text, "<region>") == 4);
    REQUIRE(text.find("sample=a.wav") != std::string::npos);
    REQUIRE(text.find("sample=d.wav") != std::string::npos);
    REQUIRE(text.find("sample=e.wav") != std::string::npos);
    REQUIRE(text.find("sample=g.wav") != std::string::npos);
    REQUIRE(text.find("sample=b.wav") == std::string::npos);
    REQUIRE(text.find("sample=c.wav") == std::string::npos);
    REQUIRE(text.find("sample=f.wav") == std::string::npos);
    requireNoSeqOpcodes(text);
    requireNoRandomOpcodes(text);
}

TEST_CASE("[Unrandomize] rr-mode=first keeps an explicit zero lorand first region", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = dir.path / "fixture.sfz";
    {
        std::ofstream stream(input);
        stream << "<region> sample=first.wav lorand=0.0 hirand=0.5\n"
                  "<region> sample=second.wav lorand=0.5 hirand=1\n";
    }
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output, "--rr-mode=first") == 0);

    const std::string text = readFile(output);
    REQUIRE(countOccurrences(text, "<region>") == 1);
    REQUIRE(text.find("sample=first.wav") != std::string::npos);
    REQUIRE(text.find("sample=second.wav") == std::string::npos);
    requireNoRandomOpcodes(text);
}

TEST_CASE("[Unrandomize] rejects invalid modes", "[Unrandomize]")
{
    TempDir dir("sfizz_unrandomize");
    fs::path input = writeFixture(dir);
    fs::path output = dir.path / "out.sfz";

    REQUIRE(runUnrandomize(input, output, "--rr-mode=bogus") != 0);
    REQUIRE(runUnrandomize(input, output, "--seq-mode=bogus") != 0);
}
