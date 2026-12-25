// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ParserPrivate.h"
#include <algorithm>

namespace sfz {

/// Text without the UTF-8 byte order mark which some editors put at the start
static absl::string_view skipByteOrderMark(absl::string_view text)
{
    constexpr absl::string_view mark { "\xEF\xBB\xBF" };
    if (text.substr(0, mark.size()) == mark)
        text.remove_prefix(mark.size());

    return text;
}

SourceStream::SourceStream(const fs::path& filePath, absl::string_view text)
    : _filePath(std::make_shared<fs::path>(filePath))
    , _text(skipByteOrderMark(text))
{
    _levels.emplace_back();
    _traces.emplace_back();
}

std::unique_ptr<SourceStream> SourceStream::fromFile(const FileSource& source, const fs::path& filePath)
{
    const std::unique_ptr<OpenFile> file = source.openDocument(filePath);
    if (!file)
        return nullptr;

    // Read until the end without asking for the size, which a pipe does not have
    constexpr size_t chunkSize = 65536;
    std::string contents;
    size_t length = 0;
    int64_t got = 0;
    do {
        contents.resize(length + chunkSize);
        got = file->read(length, &contents[length], chunkSize);
        if (got < 0)
            return nullptr;

        length += static_cast<size_t>(got);
    } while (got > 0);
    contents.resize(length);

    std::unique_ptr<SourceStream> stream(new SourceStream(filePath, {}));
    stream->_fileContents = std::move(contents);
    stream->_text = skipByteOrderMark(stream->_fileContents);
    return stream;
}

SourceRange SourceStream::makeRange(const CharSpan& start, const CharSpan& end) const
{
    SourceRange range;
    range.start.filePath = _filePath;
    range.start.lineNumber = start.startLine;
    range.start.columnNumber = start.startColumn;
    range.end.filePath = range.start.filePath;
    range.end.lineNumber = end.endLine;
    range.end.columnNumber = end.endColumn;
    return range;
}

bool SourceStream::getFileChar(LocatedChar& out)
{
    if (_text.empty())
        return false;

    out.ch = _text.front();
    _text.remove_prefix(1);

    out.span.startLine = static_cast<uint32_t>(_line);
    out.span.startColumn = static_cast<uint32_t>(_column);
    if (out.ch == '\n') {
        _line += 1;
        _column = 0;
    }
    else
        _column += 1;

    out.span.endLine = static_cast<uint32_t>(_line);
    out.span.endColumn = static_cast<uint32_t>(_column);
    out.span.macroTraceId = 0;
    return true;
}

bool SourceStream::getChar(LocatedChar& out)
{
    while (_levels.size() > 1 && _levels.back().exhausted())
        _levels.pop_back();

    Level& top = _levels.back();
    if (!top.pushback.empty()) {
        out = top.pushback.back();
        top.pushback.pop_back();
        return true;
    }

    if (top.cursor < top.content.size()) {
        out.ch = top.content[top.cursor++];
        out.span = top.site;
        return true;
    }

    return getFileChar(out);
}

bool SourceStream::peekChar(LocatedChar& out)
{
    if (!getChar(out))
        return false;

    putBack(out);
    return true;
}

void SourceStream::putBack(const std::vector<LocatedChar>& chars)
{
    std::vector<LocatedChar>& pushback = _levels.back().pushback;
    pushback.insert(pushback.end(), chars.rbegin(), chars.rend());
}

SourceStream::PushResult SourceStream::pushMacro(absl::string_view name, absl::string_view content, const CharSpan& site, size_t maxDepth)
{
    for (const Level& level : _levels) {
        if (level.name == name)
            return PushResult::Recursive;
    }

    if (_levels.size() > maxDepth)
        return PushResult::TooDeep;

    auto key = std::make_pair(currentTraceId(), std::string(name));
    auto it = _traceIds.find(key);
    if (it == _traceIds.end()) {
        _traces.push_back({ key.first, key.second });
        it = _traceIds.emplace(std::move(key), static_cast<uint32_t>(_traces.size() - 1)).first;
    }

    Level level;
    level.name = std::string(name);
    level.content = std::string(content);
    level.site = site;
    level.site.macroTraceId = it->second;
    _levels.push_back(std::move(level));
    return PushResult::Pushed;
}

std::string SourceStream::macroTrace(uint32_t traceId) const
{
    std::vector<const std::string*> names;
    for (uint32_t id = traceId; id != 0 && id < _traces.size(); id = _traces[id].parent)
        names.push_back(&_traces[id].name);

    std::string trace;
    for (size_t i = names.size(); i-- > 0;) {
        if (!trace.empty())
            trace += " -> ";

        trace += '$';
        trace += *names[i];
    }

    return trace;
}

void SourceStream::unwindMacros()
{
    abortMacros();

    std::vector<LocatedChar>& pushback = _levels.front().pushback;
    pushback.erase(
        std::remove_if(pushback.begin(), pushback.end(),
            [](const LocatedChar& lc) { return lc.span.macroTraceId != 0; }),
        pushback.end());
}

}  // namespace sfz
