// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Parser.h"
#include "../Filesystem.h"
#include <absl/strings/string_view.h>
#include <absl/container/flat_hash_map.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sfz {

/**
 * @brief Byte source of an SFZ file, which keeps track of the current location.
 */
class Reader {
public:
    explicit Reader(const fs::path& filePath);
    virtual ~Reader() {}

    /**
     * @brief Get the location of the next character.
     */
    const SourceLocation& location() const { return _loc; }

    /**
     * @brief Value of the end-of-file marker.
     */
    static constexpr int kEof = std::char_traits<char>::eof();

    /**
     * @brief Extract the next character, or `kEof`.
     */
    int getChar()
    {
        if (_chunk.empty()) {
            _chunk = nextChunk();
            if (_chunk.empty())
                return kEof;
        }

        const char c = _chunk.front();
        _chunk.remove_prefix(1);

        if (c == '\n') {
            _loc.lineNumber += 1;
            _loc.columnNumber = 0;
        }
        else
            _loc.columnNumber += 1;

        return static_cast<unsigned char>(c);
    }

    /**
     * @brief Extract characters as long as `pred` holds, and return how many.
     */
    template <class P>
    size_t extractWhile(const P& pred, std::string* dst);

protected:
    /**
     * @brief Get the next bytes of the source, which remain valid until the
     *        next call; empty at the end.
     */
    virtual absl::string_view nextChunk() = 0;

private:
    SourceLocation _loc;
    absl::string_view _chunk;
};

/**
 * @brief File-based version of Reader.
 */
class FileReader : public Reader {
public:
    explicit FileReader(const fs::path& filePath);
    bool hasError();

protected:
    absl::string_view nextChunk() override;

private:
    fs::ifstream _fileStream;
    std::array<char, 4096> _buffer;
};

/**
 * @brief String-view-based version of Reader.
 */
class StringViewReader : public Reader {
public:
    explicit StringViewReader(const fs::path& filePath, absl::string_view sfzView);

protected:
    absl::string_view nextChunk() override;

private:
    absl::string_view _sfzView;
};

/**
 * @brief Location of a character in its file, and the macro expansion it comes from.
 *
 * A character produced by a macro is located at the `$name` which was expanded.
 */
struct CharSpan {
    uint32_t startLine = 0;
    uint32_t startColumn = 0;
    uint32_t endLine = 0;
    uint32_t endColumn = 0;
    uint32_t macroTraceId = 0; // 0 when the character comes directly from the file

    CharSpan startPoint() const { return { startLine, startColumn, startLine, startColumn, macroTraceId }; }
    CharSpan endPoint() const { return { endLine, endColumn, endLine, endColumn, macroTraceId }; }
};

/**
 * @brief Character tagged with its location.
 */
struct LocatedChar {
    char ch = 0;
    CharSpan span;
};

/**
 * @brief Range of characters making up a syntax element, for diagnostics.
 */
struct TokenRange {
    CharSpan start;
    CharSpan end;
    uint32_t macroTraceId = 0; // first macro which contributed a character

    TokenRange() = default;
    explicit TokenRange(const CharSpan& span)
        : start(span)
        , end(span)
        , macroTraceId(span.macroTraceId)
    {
    }

    void extend(const CharSpan& span)
    {
        end = span;
        if (macroTraceId == 0)
            macroTraceId = span.macroTraceId;
    }
};

/**
 * @brief Character stream of one file, with macro expansions and put-back.
 *
 * The stream is a stack of levels: the file at the bottom, and one level per
 * active macro expansion above it. Each level has its own put-back buffer, so
 * characters put back before a macro is expanded are read after its content.
 */
class SourceStream {
public:
    explicit SourceStream(std::unique_ptr<Reader> reader);

    SourceRange makeRange(const CharSpan& start, const CharSpan& end) const;
    SourceRange makeRange(const TokenRange& range) const { return makeRange(range.start, range.end); }

    /**
     * @brief Extract the next character, without expanding macros.
     */
    bool getChar(LocatedChar& out);

    /**
     * @brief Get the next character without extracting it, without expanding macros.
     */
    bool peekChar(LocatedChar& out);

    /**
     * @brief Put back a character, or several in reading order.
     */
    void putBack(const LocatedChar& lc) { _levels.back().pushback.push_back(lc); }
    void putBack(const std::vector<LocatedChar>& chars);

    /**
     * @brief Extract characters as long as `pred` holds, without expanding macros.
     */
    template <class P>
    size_t extractRawWhile(const P& pred, std::string* dst, TokenRange* range);

    enum class PushResult {
        Pushed,
        Recursive,
        TooDeep,
    };

    /**
     * @brief Start reading the content of a macro, expanded at `site`.
     */
    PushResult pushMacro(absl::string_view name, absl::string_view content, const CharSpan& site, size_t maxDepth);

    /**
     * @brief Trace id of the innermost macro expansion being read, or 0.
     */
    uint32_t currentTraceId() const { return _levels.back().site.macroTraceId; }

    /**
     * @brief Get the trace of nested expansions, such as `$a -> $b`.
     */
    std::string macroTrace(uint32_t traceId) const;

    /**
     * @brief Drop the rest of all macro expansions in progress.
     */
    void abortMacros() { _levels.resize(1); }

    /**
     * @brief Drop the rest of all macro expansions, including their characters
     *        which were put back.
     */
    void unwindMacros();

private:
    bool getFileChar(LocatedChar& out);

    struct Level {
        std::string name; // empty for the file level
        std::string content;
        size_t cursor = 0;
        CharSpan site;
        std::vector<LocatedChar> pushback; // next character at back()

        bool exhausted() const { return pushback.empty() && cursor == content.size(); }
    };

    struct TraceNode {
        uint32_t parent = 0;
        std::string name;
    };

    std::unique_ptr<Reader> _reader;
    std::vector<Level> _levels; // [0] = file
    std::vector<TraceNode> _traces; // [0] = file
    absl::flat_hash_map<std::pair<uint32_t, std::string>, uint32_t> _traceIds;
};

template <class P>
size_t Reader::extractWhile(const P& pred, std::string* dst)
{
    size_t count = 0;

    for (;;) {
        if (_chunk.empty()) {
            _chunk = nextChunk();
            if (_chunk.empty())
                return count;
        }

        size_t n = 0;
        while (n < _chunk.size() && pred(_chunk[n]))
            ++n;

        const absl::string_view extracted = _chunk.substr(0, n);
        const size_t lastNewline = extracted.rfind('\n');
        if (lastNewline == extracted.npos)
            _loc.columnNumber += n;
        else {
            _loc.lineNumber += std::count(extracted.begin(), extracted.end(), '\n');
            _loc.columnNumber = n - lastNewline - 1;
        }

        if (dst)
            dst->append(extracted.data(), n);

        _chunk.remove_prefix(n);
        count += n;

        if (!_chunk.empty())
            return count;
    }
}

template <class P>
size_t SourceStream::extractRawWhile(const P& pred, std::string* dst, TokenRange* range)
{
    size_t count = 0;
    LocatedChar lc;

    // Characters from macros or put back, if any
    while (_levels.size() > 1 || !_levels.front().pushback.empty()) {
        if (!getChar(lc))
            return count;

        if (!pred(lc.ch)) {
            putBack(lc);
            return count;
        }

        if (dst)
            dst->push_back(lc.ch);

        if (range)
            range->extend(lc.span);

        ++count;
    }

    // Then directly from the file, in bulk
    const size_t fileCount = _reader->extractWhile(pred, dst);
    if (range && fileCount > 0) {
        const SourceLocation& loc = _reader->location();
        CharSpan end;
        end.endLine = static_cast<uint32_t>(loc.lineNumber);
        end.endColumn = static_cast<uint32_t>(loc.columnNumber);
        range->extend(end.endPoint());
    }

    return count + fileCount;
}

}  // namespace sfz
