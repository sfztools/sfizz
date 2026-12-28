// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/parser/Parser.h"
#include "sfizz/parser/ParserListener.h"
#include <iostream>
#include "Catch.h"
#include "absl/strings/string_view.h"
#include "absl/strings/str_cat.h"
using namespace Catch::literals;

struct ParsingMocker: sfz::Parser::Listener
{
    void onParseBegin() override
    {
        beginnings++;
    }
    void onParseEnd() override
    {
        endings++;
    }
    void onParseHeader(const sfz::SourceRange&, const std::string& header) override
    {
        headers.push_back(header);
    }
    void onParseOpcode(const sfz::SourceRange& rangeOpcode, const sfz::SourceRange& rangeValue, const std::string& name, const std::string& value) override
    {
        opcodes.emplace_back(name, value);
        opcodeRanges.push_back(rangeOpcode);
        valueRanges.push_back(rangeValue);
    }
    void onParseError(const sfz::SourceRange& range, const std::string& message) override
    {
        errors.push_back(range);
        errorMessages.push_back(message);
    }
    void onParseWarning(const sfz::SourceRange& range, const std::string& message) override
    {
        warnings.push_back(range);
        warningMessages.push_back(message);
    }
    // high-level parsing
    void onParseFullBlock(const std::string& header, const std::vector<sfz::Opcode>& opcodes) override
    {
        fullBlockHeaders.push_back(header);
        fullBlockMembers.push_back(opcodes);
    }

    int beginnings { 0 };
    int endings { 0 };
    std::vector<sfz::SourceRange> errors;
    std::vector<std::string> errorMessages;
    std::vector<sfz::SourceRange> warnings;
    std::vector<std::string> warningMessages;
    std::vector<sfz::Opcode> opcodes;
    std::vector<sfz::SourceRange> opcodeRanges;
    std::vector<sfz::SourceRange> valueRanges;
    std::vector<std::string> headers;
    std::vector<std::string> fullBlockHeaders;
    std::vector<std::vector<sfz::Opcode>> fullBlockMembers;
};

TEST_CASE("[Parsing] Empty")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/empty.sfz", "");
    REQUIRE(mock.beginnings == 1);
    REQUIRE(mock.endings == 1);
    REQUIRE(mock.errors.empty());
    REQUIRE(mock.warnings.empty());
    REQUIRE(mock.opcodes.empty());
    REQUIRE(mock.headers.empty());
    REQUIRE(mock.fullBlockHeaders.empty());
    REQUIRE(mock.fullBlockMembers.empty());
}

static const absl::string_view emptySfz {
R"(

)"
};

TEST_CASE("[Parsing] Empty2")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/empty2.sfz", emptySfz);
    REQUIRE(mock.beginnings == 1);
    REQUIRE(mock.endings == 1);
    REQUIRE(mock.errors.empty());
    REQUIRE(mock.warnings.empty());
    REQUIRE(mock.opcodes.empty());
    REQUIRE(mock.headers.empty());
    REQUIRE(mock.fullBlockHeaders.empty());
    REQUIRE(mock.fullBlockMembers.empty());
}

namespace sfz{
bool operator==(const Opcode& lhs, const Opcode& rhs)
{
    return (lhs.name == rhs.name) && (lhs.value == rhs.value);
}
}

TEST_CASE("[Parsing] Jpcima good region")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/goodRegion.sfz", R"(
<region> sample=*silence key=69
sample=My Directory/My Wave.wav // path with spaces and a comment
sample=My Directory/My Wave.wav key=69 // path with spaces, and other opcode following
)");
    std::vector<std::vector<sfz::Opcode>> expectedMembers = {
        {{"sample", "*silence"}, {"key", "69"}, {"sample", "My Directory/My Wave.wav"}, {"sample", "My Directory/My Wave.wav"}, {"key", "69"}}
    };
    std::vector<std::string> expectedHeaders = {
        "region"
    };
    std::vector<sfz::Opcode> expectedOpcodes;

    for (auto& members: expectedMembers)
        for (auto& opcode: members)
            expectedOpcodes.push_back(opcode);

    REQUIRE(mock.beginnings == 1);
    REQUIRE(mock.endings == 1);
    REQUIRE(mock.errors.empty());
    REQUIRE(mock.warnings.empty());
    REQUIRE(mock.opcodes == expectedOpcodes);
    REQUIRE(mock.headers == expectedHeaders);
    REQUIRE(mock.fullBlockHeaders == expectedHeaders);
    REQUIRE(mock.fullBlockMembers == expectedMembers);
}

void memberTestNew(absl::string_view member, absl::string_view opcode, absl::string_view value)
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/memberTestNew.sfz", absl::StrCat("<region> ", member));
    REQUIRE(mock.opcodes.size() == 1);
    REQUIRE(mock.headers.size() == 1);
    REQUIRE(mock.fullBlockHeaders.size() == 1);
    REQUIRE(mock.fullBlockMembers.size() == 1);
    REQUIRE(mock.headers[0] == "region");
    REQUIRE(mock.opcodes[0].name == opcode);
    REQUIRE(mock.opcodes[0].value == value);
    REQUIRE(mock.fullBlockHeaders[0] == "region");
    REQUIRE(mock.fullBlockMembers[0][0].name == opcode);
    REQUIRE(mock.fullBlockMembers[0][0].value == value);
}

TEST_CASE("[Parsing] Members (new parser)")
{
    memberTestNew("param=value", "param", "value");
    memberTestNew("param=113", "param", "113");
    memberTestNew("param1=value", "param1", "value");
    memberTestNew("param_1=value", "param_1", "value");
    memberTestNew("param_1=value", "param_1", "value");
    memberTestNew("ampeg_sustain_oncc74=-100", "ampeg_sustain_oncc74", "-100");
    memberTestNew("lorand=0.750", "lorand", "0.750");
    memberTestNew("sample=value", "sample", "value");
    memberTestNew("sample=value-()*", "sample", "value-()*");
    memberTestNew("sample=../sample.wav", "sample", "../sample.wav");
    memberTestNew("sample=..\\sample.wav", "sample", "..\\sample.wav");
    memberTestNew("sample=subdir\\subdir\\sample.wav", "sample", "subdir\\subdir\\sample.wav");
    memberTestNew("sample=subdir/subdir/sample.wav", "sample", "subdir/subdir/sample.wav");
    memberTestNew("sample=subdir_underscore\\sample.wav", "sample", "subdir_underscore\\sample.wav");
    memberTestNew("sample=subdir space\\sample.wav", "sample", "subdir space\\sample.wav");
    memberTestNew("sample=..\\Samples\\pizz\\a0_vl3_rr3.wav", "sample", "..\\Samples\\pizz\\a0_vl3_rr3.wav");
    memberTestNew("sample=..\\Samples\\SMD Cymbals Stereo (Samples)\\Hi-Hat (Samples)\\01 Hat Tight 1\\RR1\\09_Hat_Tight_Cnt_RR1.wav", "sample", "..\\Samples\\SMD Cymbals Stereo (Samples)\\Hi-Hat (Samples)\\01 Hat Tight 1\\RR1\\09_Hat_Tight_Cnt_RR1.wav");
    memberTestNew("sample=..\\G&S CW-Drum Kit-1\\SnareFX\\SNR-OFF-V08-CustomWorks-6x13.wav", "sample", "..\\G&S CW-Drum Kit-1\\SnareFX\\SNR-OFF-V08-CustomWorks-6x13.wav");
}

TEST_CASE("[Parsing] bad headers")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/badHeaders.sfz",
R"(<>
<ab@cd> dummy_member=no
)"
    );
    REQUIRE(mock.errors.size() == 2);
    REQUIRE(mock.errors[0].start.lineNumber == 0);
    REQUIRE(mock.errors[0].start.columnNumber == 0);
    REQUIRE(mock.errors[1].start.lineNumber == 1);
    REQUIRE(mock.errors[1].start.columnNumber == 0);
    REQUIRE(mock.errors[0].end.lineNumber == 0);
    REQUIRE(mock.errors[0].end.columnNumber == 2);
    REQUIRE(mock.errors[1].end.lineNumber == 1);
    REQUIRE(mock.errors[1].end.columnNumber == 7);
}

void defineTestNew(const std::string& directive, const std::string& variable, const std::string& value)
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/defineTestNew.sfz", directive);
    const auto defines = parser.getDefines();
    REQUIRE(defines.contains(variable));
    REQUIRE(defines.at(variable) == value);
}

TEST_CASE("[Parsing] #define (new parser)")
{
    defineTestNew("#define $empty ", "empty", "");
    defineTestNew("#define $number 1", "number", "1");
    defineTestNew("#define $letters QWERasdf", "letters", "QWERasdf");
    defineTestNew("#define $alphanum asr1t44", "alphanum", "asr1t44");
    defineTestNew("#define  $whitespace   asr1t44   ", "whitespace", "asr1t44");
    // The new parser does greedy matching
    // defineTestNew("#define $lazyMatching  matched  bfasd ", "lazyMatching", "matched");
    defineTestNew("#define $stircut  -12", "stircut", "-12");
    defineTestNew("#define $_ht_under_score_  3fd", "_ht_under_score_", "3fd");
    defineTestNew("#define $ht_under_score  3fd", "ht_under_score", "3fd");
}

TEST_CASE("[Parsing] Malformed includes")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/malformedIncludes.sfz",
R"(#include "MyFileWhichDoesNotExist1.sfz
#include MyFileWhichDoesNotExist1.sfz)");
    REQUIRE(mock.errors.size() == 2);
    REQUIRE(mock.errors[0].start.lineNumber == 0);
    REQUIRE(mock.errors[0].start.columnNumber == 0);
    REQUIRE(mock.errors[1].start.lineNumber == 1);
    REQUIRE(mock.errors[1].start.columnNumber == 0);
    REQUIRE(mock.errors[0].end.lineNumber == 0);
    REQUIRE(mock.errors[0].end.columnNumber == 38);
    REQUIRE(mock.errors[1].end.lineNumber == 1);
    REQUIRE(mock.errors[1].end.columnNumber == 9);
}

TEST_CASE("[Parsing] Headers (new parser)")
{
    SECTION("Basic header match")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/headers.sfz", "<header>param1=value1 param2=value2 <next>");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"param1", "value1"}, {"param2", "value2"}},
            {}
        };
        std::vector<std::string> expectedHeaders = {
            "header", "next"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }

    SECTION("EOL header match")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/eolHeaderMatch.sfz", "<header>param1=value1 param2=value2");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"param1", "value1"}, {"param2", "value2"}}
        };
        std::vector<std::string> expectedHeaders = {
            "header"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }
}

TEST_CASE("[Parsing] External definitions")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.addExternalDefinition("foo", "abc");
        parser.addExternalDefinition("bar", "123");
        parser.parseString("/externalDefinitions.sfz",
R"(<header>
param1=$foo
param2=$bar)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"param1", "abc"}, {"param2", "123"}}
        };
        std::vector<std::string> expectedHeaders = {
            "header"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Block comments")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/blockComments.sfz",
R"(/* A block comment (1) */
/*
A block comment (2) */
/* A block comment (3)
*/
/* A block comment
  (4) */
/* A block comment /* // ** (5) */
)");
        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes.empty());
        REQUIRE(mock.headers.empty());
        REQUIRE(mock.fullBlockHeaders.empty());
        REQUIRE(mock.fullBlockMembers.empty());
}

TEST_CASE("[Parsing] Unterminated block comments")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/unterminatedBlockComment.sfz",
R"(/* Unterminated block comment
)");
        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes.empty());
        REQUIRE(mock.headers.empty());
        REQUIRE(mock.fullBlockHeaders.empty());
        REQUIRE(mock.fullBlockMembers.empty());
}

TEST_CASE("[Parsing] Comments after values")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/commentsAfterValues.sfz",
R"(<header>
param1=foo param2=bar // line comment
param3=baz param4=quux /* block comment */)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"param1", "foo"}, {"param2", "bar"},
             {"param3", "baz"}, {"param4", "quux"}}
        };
        std::vector<std::string> expectedHeaders = {
            "header"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Overlapping definition identifiers")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/overlappingDefinitionIdentifiers.sfz",
R"(#define $abc foo
#define $abcdef bar
<region> sample=$abc.wav
<region> sample=$abcdef.wav)");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "foo.wav"}},
            {{"sample", "foodef.wav"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region", "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Interpretation of the value of #define")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/defineValues.sfz",
R"(#define $a foo #define $b bar <region> sample=$a-$b.wav
<region>#define $c toto sample=$c.wav)");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "foo-bar.wav"}},
            {{"sample", "toto.wav"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region", "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Recursive expansion")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/recursiveExpansion.sfz",
R"(#define $B foo-$A-baz
#define $A bar
<region> sample=$B.wav)");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "foo-bar-baz.wav"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Strange #define behavior")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/define_cc_bug.sfz",R"(
#define $CCVAL 100
<region> amplitude_oncc$CCVAL=100 sample=*sine
<region> transpose=-12 amplitude_oncc$CCVAL=100 sample=*sine
<region> transpose=-12 amplitude_oncc100=100 sample=*sine
)");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"amplitude_oncc100", "100"},
             {"sample", "*sine"}},
            {{"transpose", "-12"},
             {"amplitude_oncc100", "100"},
             {"sample", "*sine"}},
            {{"transpose", "-12"},
             {"amplitude_oncc100", "100"},
             {"sample", "*sine"}},
        };

        std::vector<std::string> expectedHeaders = {
            "region", "region", "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Opcode value special character")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/opcodeValueSpecialCharacter.sfz",
R"(<region>
sample=Alto-Flute-sus-C#4-PB-loop.wav
<region>
sample=foo=bar<group>)");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "Alto-Flute-sus-C#4-PB-loop.wav"}},
            {{"sample", "foo=bar"}},
            {},
        };
        std::vector<std::string> expectedHeaders = {
            "region", "region", "group"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Opcode value with inline directives")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/opcodeValueWithInlineDirective.sfz",
R"(
<region>#define $VEL v1 sample=$VEL.wav #define $FOO bar
<region>#define $VEL v2 sample=$VEL.wav #notAdirective 123
)");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "v1.wav"}},
            {{"sample", "v2.wav #notAdirective 123"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region", "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Opcode value with multiple consecutive spaces")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/opcodeValueWithMultipleConsecutiveSpaces.sfz",
R"(<region>  sample=foo  bar  baz  .wav   key=69  )");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "foo  bar  baz  .wav"},
             {"key", "69"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Expanded value of #include")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseFile(testFile("dollar_include_main.sfz"));

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "*sine"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Sample data")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/opcodeValueWithMultipleConsecutiveSpaces.sfz",R"(
#define $test 2
<sample> base64data=fdsfeq==w=ew=/////we/* $test */dsafr
// fderwq==d=
<region> sample=*sine
        )");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"base64data", R"(fdsfeq==w=ew=/////we/* $test */dsafr
// fderwq==d=)"}},
            {{"sample", "*sine"}},
        };
        std::vector<std::string> expectedHeaders = {
            "sample", "region"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Sample data 2")
{
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/opcodeValueWithMultipleConsecutiveSpaces.sfz",R"(
#define $test 2
<region> sample=*sine
<sample> base64data=fdsfeq==w=ew=/////we/* $test */dsafr
// fderwq==d=
        )");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {{"sample", "*sine"}},
            {{"base64data", R"(fdsfeq==w=ew=/////we/* $test */dsafr
// fderwq==d=)"}},
        };
        std::vector<std::string> expectedHeaders = {
            "region", "sample"
        };
        std::vector<sfz::Opcode> expectedOpcodes;

        for (auto& members: expectedMembers)
            for (auto& opcode: members)
                expectedOpcodes.push_back(opcode);

        REQUIRE(mock.beginnings == 1);
        REQUIRE(mock.endings == 1);
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == expectedOpcodes);
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] #define containing '=' (issue #903)")
{
    SECTION("Separate lines")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/issue903.sfz", R"(
#define $rootkey pitch_keycenter=64
#define $lokey lokey=64
#define $hikey hikey=64

<region>
sample=snare.wav
loop_mode=one_shot
$rootkey
$lokey
$hikey
)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            {
                { "sample", "snare.wav" },
                { "loop_mode", "one_shot" },
                { "pitch_keycenter", "64" },
                { "lokey", "64" },
                { "hikey", "64" },
            },
        };
        std::vector<std::string> expectedHeaders = { "region" };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockHeaders == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }

    SECTION("Same line after opcode value with and without spaces")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/issue903_inline.sfz", R"(
#define $rootkey pitch_keycenter=64
#define $part Snare
<region> sample=snare.wav $rootkey
<region> sample=My $part.wav $rootkey lokey=64
)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            { { "sample", "snare.wav" }, { "pitch_keycenter", "64" } },
            { { "sample", "My Snare.wav" }, { "pitch_keycenter", "64" }, { "lokey", "64" } },
        };
        std::vector<std::string> expectedHeaders = { "region", "region" };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);

        // Opcodes from a macro are located at the expansion site, and the
        // locations after it do not drift
        REQUIRE(mock.opcodeRanges.size() == 5);
        // Line 3: "<region> sample=snare.wav $rootkey"
        REQUIRE(mock.opcodeRanges[1].start.columnNumber == 26);
        REQUIRE(mock.opcodeRanges[1].end.columnNumber == 34);
        // Line 4: "<region> sample=My $part.wav $rootkey lokey=64"
        REQUIRE(mock.opcodeRanges[4].start.columnNumber == 38);
        REQUIRE(mock.valueRanges[4].end.columnNumber == 46);
    }
}

TEST_CASE("[Parsing] Cross-token dollar expansions (issue #225)")
{
    SECTION("Opcode macro")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/issue225_opcodes.sfz", R"(
#define $MyOpcodes sample=*sine
<region> $MyOpcodes
)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            { { "sample", "*sine" } },
        };
        std::vector<std::string> expectedHeaders = { "region" };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }

    SECTION("ARIA header and partial-opcode macros with $ in variable name")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/issue225_aria.sfz",
            "#define $give <region> #define $me$ sample=* $give$me$sine");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            { { "sample", "*sine" } },
        };
        std::vector<std::string> expectedHeaders = { "region" };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }

    SECTION("Header name macro and header-expanding macro after opcode")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/issue225_headers.sfz", R"(
#define $h region
#define $grp <group>
<$h> sample=a.wav $grp key=60
)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            { { "sample", "a.wav" } },
            { { "key", "60" } },
        };
        std::vector<std::string> expectedHeaders = { "region", "group" };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.headers == expectedHeaders);
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }

    SECTION("Multi-token external definition")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.addExternalDefinition("MyOpcodes", "pitch_keycenter=69 sample=*sine");
        parser.parseString("/issue225_ext.sfz", "<region> $MyOpcodes");

        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            { { "pitch_keycenter", "69" }, { "sample", "*sine" } },
        };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }

    SECTION("ARIA non-alphanumeric define name characters")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/aria_names.sfz", R"(
#define $my-key 64
#define $my.vel 100
<region> key=$my-key lovel=$my.vel sample=*sine
)");
        std::vector<std::vector<sfz::Opcode>> expectedMembers = {
            { { "key", "64" }, { "lovel", "100" }, { "sample", "*sine" } },
        };

        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.fullBlockMembers == expectedMembers);
    }
}

TEST_CASE("[Parsing] Inline #define redefinition and empty macros")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/inline_redefine.sfz", R"(
#define $VEL v1
#define $empty 
<region> sample=$VEL.wav #define $VEL v2 key=$VEL
<region> $empty // comment with $UNDEF
$empty sample=foo.wav$empty // trailing comment with $ALSO_UNDEF
)");
    std::vector<std::vector<sfz::Opcode>> expectedMembers = {
        { { "sample", "v1.wav" }, { "key", "v2" } },
        { { "sample", "foo.wav" } },
    };

    REQUIRE(mock.errors.empty());
    REQUIRE(mock.warnings.empty());
    REQUIRE(mock.fullBlockMembers == expectedMembers);
}

TEST_CASE("[Parsing] Macro expansion cycles and repeated reuse")
{
    SECTION("Sequential reuse is allowed")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/macro_reuse.sfz", R"(
#define $A foo
#define $B $A$A-$A
<region> sample=$B.wav
)");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes.size() == 1);
        REQUIRE(mock.opcodes[0] == sfz::Opcode("sample", "foofoo-foo.wav"));
    }

    SECTION("Direct and mutual cycles are detected cleanly")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/macro_cycle.sfz", R"(
#define $A $B
#define $B $A
#define $C $C$C
<region> key=$A
<region> key=$C
)");
        // One error per expansion site, whose expansion is abandoned
        REQUIRE(mock.errors.size() == 2);
        REQUIRE(mock.errors[0].start.lineNumber == 4);
        REQUIRE(mock.errorMessages[0].find("Recursive macro expansion of $A") != std::string::npos);
        REQUIRE(mock.errorMessages[0].find("$A -> $B") != std::string::npos);
        REQUIRE(mock.errors[1].start.lineNumber == 5);
        REQUIRE(mock.errorMessages[1].find("Recursive macro expansion of $C") != std::string::npos);
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "" }, { "key", "" } });
    }

    SECTION("Self-reference of an undefined variable is an error, and the line goes on")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/macro_self_undef.sfz", R"(
#define $X $X-b
<region> sample=$X.wav key=1
)");
        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.errorMessages[0].find("Recursive macro expansion of $X") != std::string::npos);
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "sample", ".wav" }, { "key", "1" } });
    }

    SECTION("Total expansion size is limited")
    {
        // Each level doubles the size: $a20 would expand to 8 MiB
        // (2-digit names, so that no name is the prefix of another)
        auto level = [](int i) { return std::string(i < 10 ? "$a0" : "$a") + std::to_string(i); };
        std::string text = "#define $a00 xxxxxxxx\n";
        for (int i = 1; i <= 20; ++i)
            text += "#define " + level(i) + " " + level(i - 1) + level(i - 1) + "\n";

        text += "<region> sample=$a20 key=1\n<region> sample=$a00\n";

        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.setMaximumExpansionSize(1024);
        parser.parseString("/macro_size.sfz", text);

        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.errorMessages[0].find("Exceeded maximum macro expansion size (1024 bytes)") != std::string::npos);
        REQUIRE(mock.opcodes.size() == 3);
        REQUIRE(mock.opcodes[0].value.size() < 1024);
        REQUIRE(mock.opcodes[1] == sfz::Opcode("key", "1"));

        // Later variables are not expanded, with a warning for each
        REQUIRE(mock.opcodes[2] == sfz::Opcode("sample", ""));
        REQUIRE(mock.warnings.size() == 1);
        REQUIRE(mock.warnings[0].start.lineNumber == 22);
        REQUIRE(mock.warningMessages[0] == "The variable `a00` is not expanded: maximum macro expansion size exceeded.");
    }
}

TEST_CASE("[Parsing] Diagnostics inside macro expansions")
{
    SECTION("Errors inside macros report expansion site and macro trace")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/macro_diag.sfz", R"(#define $bad <ab@cd>
#define $wrap $bad
#define $noeq foo
$wrap
<region>
$noeq
sample=*sine
)");
        REQUIRE(mock.errors.size() == 2);
        // Line 3: "$wrap" -> expands "$wrap -> $bad" -> "<ab@cd>"
        REQUIRE(mock.errors[0].start.lineNumber == 3);
        REQUIRE(mock.errors[0].start.columnNumber == 0);
        REQUIRE(mock.errors[0].end.lineNumber == 3);
        REQUIRE(mock.errors[0].end.columnNumber == 5);
        REQUIRE(mock.errorMessages[0].find("in expansion of $wrap -> $bad") != std::string::npos);

        // Line 5: "$noeq" -> expands "$noeq" -> "foo" (missing '=')
        REQUIRE(mock.errors[1].start.lineNumber == 5);
        REQUIRE(mock.errors[1].start.columnNumber == 0);
        REQUIRE(mock.errors[1].end.lineNumber == 5);
        REQUIRE(mock.errors[1].end.columnNumber == 5);
        REQUIRE(mock.errorMessages[1].find("in expansion of $noeq") != std::string::npos);

        // Recovery still parses the following line cleanly
        REQUIRE(mock.fullBlockHeaders == std::vector<std::string>{ "region" });
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "sample", "*sine" } });
    }

    SECTION("Undefined variable followed by defined variable")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/undef_then_def.sfz", R"(
#define $abc foo
#define $me$ bar
<region> sample=$a$me$.wav
)");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.size() == 1);
        REQUIRE(mock.warningMessages[0].find("`a` is not defined") != std::string::npos);
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "sample", "bar.wav" } });
    }

    SECTION("Maximum expansion depth limit")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.setMaximumExpansionDepth(2);
        parser.parseString("/max_depth.sfz", R"(
#define $a $b
#define $b $c
#define $c 64
<region> key=$a
)");
        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.errors[0].start.lineNumber == 4);
        REQUIRE(mock.errorMessages[0].find("Exceeded maximum macro expansion depth (2)") != std::string::npos);
        REQUIRE(mock.errorMessages[0].find("$a -> $b") != std::string::npos);
    }

    SECTION("Directive-expanding macro and comment-adjacent #define")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/dir_macro.sfz", R"(
#define $def #define
$def $k 60//comment
#define $empty_c//comment
<region> key=$k sample=$empty_c*sine
)");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "60" }, { "sample", "*sine" } });
    }
}

TEST_CASE("[Parsing] Redefinition referring to the previous value")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);
    parser.parseString("/self_redefine.sfz", R"(
#define $X a
#define $X $X-b
#define $P dir
#define $P $P/$sub/$P
#define $sub s1
<region> sample=$X.wav
<region> sample=$P.wav
#define $sub s2
<region> sample=$P.wav
)");
    REQUIRE(mock.errors.empty());
    REQUIRE(mock.warnings.empty());
    REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{
        { "sample", "a-b.wav" },
        { "sample", "dir/s1/dir.wav" },
        { "sample", "dir/s2/dir.wav" },
    });
}

TEST_CASE("[Parsing] Edge cases of $ expansion")
{
    SECTION("#define without space before the name")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/define_glued.sfz", "#define$X 1\n<region> key=$X");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "1" } });
    }

    SECTION("Characters put back by a failed lookup stay after a following expansion")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/putback_order.sfz", R"(
#define $x X
#define $a$zy Q
<region> sample=$a$xy.wav
)");
        REQUIRE(mock.warnings.size() == 1);
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "sample", "Xy.wav" } });
    }

    SECTION("$ without a variable name")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/lone_dollar.sfz", "<region> sample=a $ b.wav key=$");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.size() == 2);
        REQUIRE(mock.warningMessages[0] == "Expected variable name after $.");
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "sample", "a  b.wav" }, { "key", "" } });
    }

    SECTION("Undefined variable as opcode name")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/undef_name.sfz", "<region> $undef=1\nkey=2");
        REQUIRE(mock.warnings.size() == 1);
        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "2" } });
    }

    SECTION("Macro context of an error in an #include path")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/include_ctx.sfz", "#define $f missing\n#include \"$f.sfz\"");
        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.errorMessages[0].find("Cannot open file for reading") != std::string::npos);
        REQUIRE(mock.errorMessages[0].find("(in expansion of $f)") != std::string::npos);
    }

    SECTION("Variable name completed after the end of a macro")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/cross_level.sfz", "#define $P x$\n<region> sample=$PP.wav");
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "sample", "xx.wav" } });
        REQUIRE(mock.warnings.size() == 1);
        REQUIRE(mock.warningMessages[0] == "Expected variable name after $. (in expansion of $P)");
    }

    SECTION("Depth limit with content after the nested expansion")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.setMaximumExpansionDepth(2);
        parser.parseString("/depth.sfz", R"(
#define $a x$b
#define $b y$c
#define $c 64
<region> key=$a
)");
        REQUIRE(mock.errors.size() == 1);
        REQUIRE(mock.errorMessages[0].find("Exceeded maximum macro expansion depth (2)") != std::string::npos);
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "xy" } });
    }

    SECTION("CRLF line endings")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/crlf.sfz", "#define $K 60\r\n<region> key=$K\r\nlokey=$K\r\n");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "60" }, { "lokey", "60" } });
    }

    SECTION("External definition spanning several lines")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.addExternalDefinition("m", "key=1\nhikey=2");
        parser.parseString("/ext_lines.sfz", "<region> $m lokey=3");
        REQUIRE(mock.errors.empty());
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "1" }, { "hikey", "2" }, { "lokey", "3" } });
    }

    SECTION("base64data named by a macro stays raw")
    {
        sfz::Parser parser;
        ParsingMocker mock;
        parser.setListener(&mock);
        parser.parseString("/b64_macro.sfz", "#define $b base64data\n#define $t 2\n<sample> $b=ab$t cd\n<region> key=1");
        REQUIRE(mock.warnings.empty());
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "base64data", "ab$t cd\n" }, { "key", "1" } });
    }
}

TEST_CASE("[Parsing] UTF-8 byte order mark (sfizz-plugins issue #160)")
{
    sfz::Parser parser;
    ParsingMocker mock;
    parser.setListener(&mock);

    SECTION("In a string")
    {
        parser.parseString("/bom.sfz", "\xEF\xBB\xBF#define $K 60\n<region> key=$K");
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "60" } });
    }

    SECTION("In a file and in the one it includes")
    {
        parser.parseFile(testFile("byte_order_mark.sfz"));
        REQUIRE(mock.opcodes == std::vector<sfz::Opcode>{ { "key", "60" }, { "pan", "10" } });
    }

    REQUIRE(mock.errors.empty());
    REQUIRE(mock.warnings.empty());
}

TEST_CASE("[Parsing] A relative path starts from the current directory each time")
{
    sfz::Parser parser;
    const fs::path directory = fs::current_path() / "relative";

    for (int i = 0; i < 3; ++i) {
        parser.parseString("relative/file.sfz", "<region> sample=*sine");
        REQUIRE(parser.originalDirectory() == directory);
    }

    parser.parseFile(testFile("defines.sfz"));
    parser.parseString("relative/file.sfz", "<region> sample=*sine");
    REQUIRE(parser.originalDirectory() == directory);
}
