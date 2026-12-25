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
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sfz {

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
    /**
     * @brief Stream over `text`, which must outlive the stream.
     */
    SourceStream(const fs::path& filePath, absl::string_view text);

    /**
     * @brief Stream over the contents of a file, or null if it cannot be read.
     */
    static std::unique_ptr<SourceStream> fromFile(const FileSource& source, const fs::path& filePath);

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

    std::shared_ptr<fs::path> _filePath;
    std::string _fileContents; // owned text, for a file
    absl::string_view _text; // text not read yet
    size_t _line = 0; // location of the start of `_text`
    size_t _column = 0;
    std::vector<Level> _levels; // [0] = file
    std::vector<TraceNode> _traces; // [0] = file
    absl::flat_hash_map<std::pair<uint32_t, std::string>, uint32_t> _traceIds;
};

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
    size_t fileCount = 0;
    while (fileCount < _text.size() && pred(_text[fileCount]))
        ++fileCount;

    const absl::string_view extracted = _text.substr(0, fileCount);
    _text.remove_prefix(fileCount);

    const size_t lastNewline = extracted.rfind('\n');
    if (lastNewline == extracted.npos)
        _column += fileCount;
    else {
        _line += std::count(extracted.begin(), extracted.end(), '\n');
        _column = fileCount - lastNewline - 1;
    }

    if (dst)
        dst->append(extracted.data(), extracted.size());

    if (range && fileCount > 0) {
        CharSpan end;
        end.endLine = static_cast<uint32_t>(_line);
        end.endColumn = static_cast<uint32_t>(_column);
        range->extend(end.endPoint());
    }

    return count + fileCount;
}

}  // namespace sfz
