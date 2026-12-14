// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Parser.h"
#include "../Filesystem.h"
#include "absl/strings/string_view.h"
#include <absl/container/flat_hash_map.h>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sfz {

/**
 * @brief Utility to extract characters and strings from a source of any kind.
 */
class Reader {
public:
    explicit Reader(const fs::path& filePath);
    virtual ~Reader() {}

    /**
     * @brief Get the current source location.
     */
    const SourceLocation& location() const { return _loc; }

    /**
     * @brief Value of the end-of-file marker.
     */
    static constexpr int kEof = std::char_traits<char>::eof();

    /**
     * @brief Extract the next character.
     */
    int getChar();

    /**
     * @brief Get the next character without extracting it.
     */
    int peekChar();

    /**
     * @brief Put a previously extracted character back into the reader.
     */
    void putBackChar(int c);

    /**
     * @brief Put some previously extracted characters back into the reader.
     */
    void putBackChars(absl::string_view characters);

    /**
     * @brief Extract as long as a predicate holds on the next character.
     */
    template <class P> size_t extractWhile(std::string* dst, const P& pred);

    /**
     * @brief Extract until as a predicate does not hold on the next character.
     */
    template <class P> size_t extractUntil(std::string* dst, const P& pred);

    /**
     * @brief Extract a character if it is equal to the expected value.
     */
    bool extractExactChar(char c);

    /**
     * @brief Skip characters which belong to a given set
     */
    size_t skipChars(absl::string_view chars);

    /**
     * @brief Skip as long as a predicate holds on the next character.
     */
    template <class P> size_t skipWhile(const P& pred);

    /**
     * @brief Skip until as a predicate does not hold on the next character.
     */
    template <class P> size_t skipUntil(const P& pred);

    /**
     * @brief Check if the reader has no more characters.
     */
    bool hasEof();

    /**
     * @brief Check if the reader has one of the following characters next.
     */
    bool hasOneOfChars(absl::string_view chars);

protected:
    virtual int getNextStreamByte() = 0;

private:
    void updateSourceLocationAdding(int byte);
    void updateSourceLocationRemoving(int byte);

private:
    std::string _accum; // new characters at the front, old at the back
    SourceLocation _loc;
    std::vector<int> _lineNumColumns;
};

/**
 * @brief File-based version of Reader.
 */
class FileReader : public Reader {
public:
    explicit FileReader(const fs::path& filePath);
    bool hasError();

protected:
    int getNextStreamByte() override;

private:
    fs::ifstream _fileStream;
};

/**
 * @brief String-view-based version of Reader.
 */
class StringViewReader : public Reader {
public:
    explicit StringViewReader(const fs::path& filePath, absl::string_view sfzView);

protected:
    int getNextStreamByte() override;

private:
    absl::string_view _sfzView;
    size_t position { 0 };
};

/**
 * @brief File coordinate span and optional macro expansion trace id for a character.
 */
struct CharSpan {
    size_t startLine = 0;
    size_t startColumn = 0;
    size_t endLine = 0;
    size_t endColumn = 0;
    uint32_t macroTraceId = 0;
};

/**
 * @brief Character tagged with its file coordinate span.
 */
struct LocatedChar {
    unsigned char ch = 0;
    CharSpan span;
};

/**
 * @brief Per-file character stream with macro expansion frames and location-preserving pushback.
 */
class SourceStream {
public:
    enum class CommentType {
        None,
        Line,
        Block,
    };

    explicit SourceStream(std::unique_ptr<Reader> reader);

    const std::shared_ptr<fs::path>& filePath() const noexcept { return _reader->location().filePath; }
    SourceLocation currentFileLocation() const { return _reader->location(); }
    SourceLocation makeStartLocation(const CharSpan& span) const;
    SourceLocation makeEndLocation(const CharSpan& span) const;
    SourceRange makeRange(const CharSpan& startSpan, const CharSpan& endSpan) const;

    bool getCharRaw(LocatedChar& out);
    bool peekCharRaw(LocatedChar& out);
    void putBackRaw(const LocatedChar& lc);
    void putBackRaw(const std::vector<LocatedChar>& chars);

    void putBackExpanded(const LocatedChar& lc);
    void putBackExpanded(const std::vector<LocatedChar>& chars);

    bool getCharBuffered(LocatedChar& out, bool& alreadyExpanded);

    CommentType getCommentType();

    bool isMacroActive(absl::string_view name) const;
    size_t macroDepth() const noexcept { return _macros.size(); }
    void pushMacro(absl::string_view name, absl::string_view content, const CharSpan& expansionSite);
    const std::string& macroTrace(uint32_t traceId) const;

    void unwindMacros();

private:
    bool getCharFromFrames(LocatedChar& out);

    struct MacroFrame {
        std::string name;
        std::string content;
        size_t cursor = 0;
        CharSpan expansionSite;
    };

    struct BufferedChar {
        LocatedChar lc;
        bool expanded = false;
    };

    std::unique_ptr<Reader> _reader;
    std::vector<MacroFrame> _macros;
    std::vector<BufferedChar> _pushback; // LIFO: next char at back()
    std::vector<std::string> _macroTraces; // index 0 = empty (file)
    absl::flat_hash_map<std::pair<uint32_t, std::string>, uint32_t> _macroTraceCache;
};

}  // namespace sfz

#include "ParserPrivate.hpp"
