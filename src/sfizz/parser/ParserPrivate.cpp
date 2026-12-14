// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ParserPrivate.h"
#include <algorithm>

namespace sfz {

Reader::Reader(const fs::path& filePath)
{
    _accum.reserve(256);
    _loc.filePath = std::make_shared<fs::path>(filePath);
    _lineNumColumns.reserve(256);
}

int Reader::getChar()
{
    int byte;

    if (_accum.empty())
        byte = getNextStreamByte();
    else {
        byte = static_cast<unsigned char>(_accum.back());
        _accum.pop_back();
    }

    if (byte != kEof)
        updateSourceLocationAdding(byte);

    return byte;
}

int Reader::peekChar()
{
    int byte;

    if (_accum.empty()) {
        byte = getChar();
        putBackChar(byte);
    }
    else
        byte = static_cast<unsigned char>(_accum.back());

    return byte;
}

bool Reader::extractExactChar(char c)
{
    int next = peekChar();

    if (next == kEof || next != static_cast<unsigned char>(c))
        return false;

    getChar();
    return true;
}

void Reader::putBackChar(int c)
{
    if (c == kEof)
        return;

    char c8bit = static_cast<unsigned char>(c);
    putBackChars(absl::string_view(&c8bit, 1));
}

void Reader::putBackChars(absl::string_view characters)
{
    _accum.append(characters.rbegin(), characters.rend());

    for (size_t i = characters.size(); i-- > 0;)
        updateSourceLocationRemoving(static_cast<unsigned char>(characters[i]));
}

size_t Reader::skipChars(absl::string_view chars)
{
    size_t count = 0;

    while (chars.find(static_cast<unsigned char>(peekChar())) != chars.npos) {
        getChar();
        ++count;
    }

    return count;
}

bool Reader::hasEof()
{
    return peekChar() == kEof;
}

bool Reader::hasOneOfChars(absl::string_view chars)
{
    int c = peekChar();
    if (c == kEof)
        return false;

    return chars.find(static_cast<unsigned char>(c)) != chars.npos;
}

void Reader::updateSourceLocationAdding(int byte)
{
    if (byte != '\n')
        _loc.columnNumber += 1;
    else {
        _lineNumColumns.push_back(_loc.columnNumber);
        _loc.lineNumber += 1;
        _loc.columnNumber = 0;
    }
}

void Reader::updateSourceLocationRemoving(int byte)
{
    if (byte != '\n')
        _loc.columnNumber -= 1;
    else {
        _loc.lineNumber -= 1;
        _loc.columnNumber = _lineNumColumns[_loc.lineNumber];
        _lineNumColumns.pop_back();
    }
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

int FileReader::getNextStreamByte()
{
    return _fileStream.get();
}

StringViewReader::StringViewReader(const fs::path& filePath, absl::string_view sfzView)
    : Reader(filePath), _sfzView(sfzView)
{
}

int StringViewReader::getNextStreamByte()
{
    if (position < _sfzView.length())
        return static_cast<unsigned char>(_sfzView[position++]);

    return kEof;
}

//------------------------------------------------------------------------------

SourceStream::SourceStream(std::unique_ptr<Reader> reader)
    : _reader(std::move(reader))
{
    _pushback.reserve(64);
    _macroTraces.emplace_back(); // index 0: directly from file
}

SourceLocation SourceStream::makeStartLocation(const CharSpan& span) const
{
    SourceLocation loc;
    loc.filePath = filePath();
    loc.lineNumber = span.startLine;
    loc.columnNumber = span.startColumn;
    return loc;
}

SourceLocation SourceStream::makeEndLocation(const CharSpan& span) const
{
    SourceLocation loc;
    loc.filePath = filePath();
    loc.lineNumber = span.endLine;
    loc.columnNumber = span.endColumn;
    return loc;
}

SourceRange SourceStream::makeRange(const CharSpan& startSpan, const CharSpan& endSpan) const
{
    return { makeStartLocation(startSpan), makeEndLocation(endSpan) };
}

bool SourceStream::getCharFromFrames(LocatedChar& out)
{
    while (!_macros.empty() && _macros.back().cursor >= _macros.back().content.size())
        _macros.pop_back();

    if (!_macros.empty()) {
        MacroFrame& frame = _macros.back();
        out.ch = static_cast<unsigned char>(frame.content[frame.cursor++]);
        out.span = frame.expansionSite;
        return true;
    }

    SourceLocation before = _reader->location();
    int byte = _reader->getChar();
    if (byte == Reader::kEof)
        return false;

    SourceLocation after = _reader->location();
    out.ch = static_cast<unsigned char>(byte);
    out.span.startLine = before.lineNumber;
    out.span.startColumn = before.columnNumber;
    out.span.endLine = after.lineNumber;
    out.span.endColumn = after.columnNumber;
    out.span.macroTraceId = 0;
    return true;
}

bool SourceStream::getCharBuffered(LocatedChar& out, bool& alreadyExpanded)
{
    if (!_pushback.empty()) {
        out = _pushback.back().lc;
        alreadyExpanded = _pushback.back().expanded;
        _pushback.pop_back();
        return true;
    }

    alreadyExpanded = false;
    return getCharFromFrames(out);
}

bool SourceStream::getCharRaw(LocatedChar& out)
{
    bool alreadyExpanded = false;
    return getCharBuffered(out, alreadyExpanded);
}

bool SourceStream::peekCharRaw(LocatedChar& out)
{
    bool alreadyExpanded = false;
    if (!getCharBuffered(out, alreadyExpanded))
        return false;

    _pushback.push_back({ out, alreadyExpanded });
    return true;
}

void SourceStream::putBackRaw(const LocatedChar& lc)
{
    _pushback.push_back({ lc, false });
}

void SourceStream::putBackRaw(const std::vector<LocatedChar>& chars)
{
    for (size_t i = chars.size(); i-- > 0;)
        _pushback.push_back({ chars[i], false });
}

void SourceStream::putBackExpanded(const LocatedChar& lc)
{
    _pushback.push_back({ lc, true });
}

void SourceStream::putBackExpanded(const std::vector<LocatedChar>& chars)
{
    for (size_t i = chars.size(); i-- > 0;)
        _pushback.push_back({ chars[i], true });
}

SourceStream::CommentType SourceStream::getCommentType()
{
    LocatedChar c1;
    bool exp1 = false;
    if (!getCharBuffered(c1, exp1))
        return CommentType::None;

    if (c1.ch != '/') {
        _pushback.push_back({ c1, exp1 });
        return CommentType::None;
    }

    CommentType type = CommentType::None;
    LocatedChar c2;
    bool exp2 = false;
    if (getCharBuffered(c2, exp2)) {
        if (c2.ch == '/')
            type = CommentType::Line;
        else if (c2.ch == '*')
            type = CommentType::Block;

        _pushback.push_back({ c2, exp2 });
    }

    _pushback.push_back({ c1, exp1 });
    return type;
}

bool SourceStream::isMacroActive(absl::string_view name) const
{
    for (const MacroFrame& frame : _macros) {
        if (frame.name == name)
            return true;
    }

    return false;
}

void SourceStream::pushMacro(absl::string_view name, absl::string_view content, const CharSpan& expansionSite)
{
    const uint32_t parentTraceId = expansionSite.macroTraceId;
    auto key = std::make_pair(parentTraceId, std::string(name));
    auto it = _macroTraceCache.find(key);
    uint32_t traceId = 0;

    if (it != _macroTraceCache.end())
        traceId = it->second;
    else {
        traceId = static_cast<uint32_t>(_macroTraces.size());
        if (parentTraceId == 0)
            _macroTraces.push_back("$" + std::string(name));
        else
            _macroTraces.push_back(_macroTraces[parentTraceId] + " -> $" + std::string(name));

        _macroTraceCache.emplace(std::move(key), traceId);
    }

    MacroFrame frame;
    frame.name = std::string(name);
    frame.content = std::string(content);
    frame.cursor = 0;
    frame.expansionSite = expansionSite;
    frame.expansionSite.macroTraceId = traceId;
    _macros.push_back(std::move(frame));
}

const std::string& SourceStream::macroTrace(uint32_t traceId) const
{
    static const std::string empty;
    if (traceId < _macroTraces.size())
        return _macroTraces[traceId];

    return empty;
}

void SourceStream::unwindMacros()
{
    _macros.clear();
    _pushback.erase(
        std::remove_if(_pushback.begin(), _pushback.end(),
            [](const BufferedChar& bc) { return bc.lc.span.macroTraceId != 0; }),
        _pushback.end());
}

}  // namespace sfz
