// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ParserPrivate.h"
#include <algorithm>

namespace sfz {

Reader::Reader(const fs::path& filePath)
{
    _loc.filePath = std::make_shared<fs::path>(filePath);
}

//------------------------------------------------------------------------------

FileReader::FileReader(const fs::path& filePath)
    : Reader(filePath), _fileStream(extendedLengthPath(filePath))
{
}

bool FileReader::hasError()
{
    return !_fileStream.is_open() || _fileStream.bad();
}

absl::string_view FileReader::nextChunk()
{
    _fileStream.read(_buffer.data(), _buffer.size());
    return { _buffer.data(), static_cast<size_t>(_fileStream.gcount()) };
}

StringViewReader::StringViewReader(const fs::path& filePath, absl::string_view sfzView)
    : Reader(filePath), _sfzView(sfzView)
{
}

absl::string_view StringViewReader::nextChunk()
{
    absl::string_view chunk = _sfzView;
    _sfzView = {};
    return chunk;
}

//------------------------------------------------------------------------------

SourceStream::SourceStream(std::unique_ptr<Reader> reader)
    : _reader(std::move(reader))
{
    _levels.emplace_back();
    _traces.emplace_back();
}

SourceRange SourceStream::makeRange(const CharSpan& start, const CharSpan& end) const
{
    SourceRange range;
    range.start.filePath = _reader->location().filePath;
    range.start.lineNumber = start.startLine;
    range.start.columnNumber = start.startColumn;
    range.end.filePath = range.start.filePath;
    range.end.lineNumber = end.endLine;
    range.end.columnNumber = end.endColumn;
    return range;
}

bool SourceStream::getFileChar(LocatedChar& out)
{
    const SourceLocation& loc = _reader->location();
    out.span.startLine = static_cast<uint32_t>(loc.lineNumber);
    out.span.startColumn = static_cast<uint32_t>(loc.columnNumber);

    const int byte = _reader->getChar();
    if (byte == Reader::kEof)
        return false;

    out.ch = static_cast<char>(byte);
    out.span.endLine = static_cast<uint32_t>(loc.lineNumber);
    out.span.endColumn = static_cast<uint32_t>(loc.columnNumber);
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
