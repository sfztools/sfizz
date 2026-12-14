// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Parser.h"
#include "ParserListener.h"
#include "ParserPrivate.h"
#include "utility/U8Strings.h"
#include "absl/memory/memory.h"
#include <algorithm>
#include <cassert>

namespace sfz {

Parser::Parser()
{
}

Parser::~Parser()
{
}

void Parser::clear()
{
    _included.clear();
    _pathsIncluded.clear();
    _currentDefinitions = _externalDefinitions;
    rebuildDefinitionMetadata();
    _currentHeader.reset();
    _currentOpcodes.clear();
    _errorCount = 0;
    _warningCount = 0;
}

void Parser::addExternalDefinition(absl::string_view id, absl::string_view value)
{
    _externalDefinitions[id] = std::string(value);
}

void Parser::clearExternalDefinitions()
{
    _externalDefinitions.clear();
}

void Parser::parseFile(const fs::path& path)
{
    parseVirtualFile(path, nullptr);
}

void Parser::parseString(const fs::path& path, absl::string_view sfzView)
{
    parseVirtualFile(path, absl::make_unique<StringViewReader>(path, sfzView));
}

void Parser::parseVirtualFile(const fs::path& path, std::unique_ptr<Reader> reader)
{
    clear();

    if (_listener)
        _listener->onParseBegin();

    includeNewFile(path, std::move(reader), {});
    processTopLevel();
    flushCurrentHeader();

    if (_listener)
        _listener->onParseEnd();
}

void Parser::includeNewFile(const fs::path& path, std::unique_ptr<Reader> reader, const SourceRange& includeStmtRange, uint32_t macroTraceId)
{
    fs::path fullPath =
        (path.empty() || path.is_absolute()) ? path : _originalDirectory / path;

    if (_pathsIncluded.empty())
        _originalDirectory = fullPath.parent_path();
    else if (_pathsIncluded.find(fullPath.string()) != _pathsIncluded.end()) {
        if (_recursiveIncludeGuardEnabled)
            return;
    }

    auto makeErrorRange = [&]() -> SourceRange {
        if (!includeStmtRange) {
            SourceLocation loc;
            loc.filePath = std::make_shared<fs::path>(fullPath);
            return { loc, loc };
        }

        return includeStmtRange;
    };

    const SourceStream* currentStream = _included.empty() ? nullptr : _included.back().get();

    if (_included.size() == _maxIncludeDepth) {
        emitError(makeErrorRange(), withMacroContext(currentStream, macroTraceId, "Exceeded maximum include depth (" + std::to_string(_maxIncludeDepth) + ")"));
        return;
    }

    if (!reader) {
        auto fileReader = absl::make_unique<FileReader>(fullPath);
        if (fileReader->hasError()) {
            emitError(makeErrorRange(), withMacroContext(currentStream, macroTraceId, "Cannot open file for reading: " + fullPath.string()));
            return;
        }

        reader = std::move(fileReader);
    }

    _pathsIncluded.insert(fullPath.string());
    _included.push_back(absl::make_unique<SourceStream>(std::move(reader)));
}

void Parser::addDefinition(absl::string_view id, absl::string_view value)
{
    _currentDefinitions[id] = std::string(value);
    recordDefinitionMetadata(id);
}

void Parser::rebuildDefinitionMetadata()
{
    _maxDefineNameLength = 0;
    _defineNameChars.fill(false);

    for (const auto& entry : _currentDefinitions)
        recordDefinitionMetadata(entry.first);
}

void Parser::recordDefinitionMetadata(absl::string_view id)
{
    if (id.size() > _maxDefineNameLength)
        _maxDefineNameLength = id.size();

    for (char c : id)
        _defineNameChars[static_cast<unsigned char>(c)] = true;
}

void Parser::processTopLevel()
{
    while (!_included.empty()) {
        SourceStream& stream = *_included.back();

        while (skipWhitespaceExpanded(stream) || skipComment(stream));

        LocatedChar next;
        if (!peekCharExpanded(stream, next)) {
            _included.pop_back();
            continue;
        }

        switch (next.ch) {
        case '#':
            processDirective();
            break;
        case '<':
            processHeader();
            break;
        default:
            processOpcode();
            break;
        }
    }
}

void Parser::processDirective()
{
    SourceStream& stream = *_included.back();

    LocatedChar first;
    if (!getCharExpanded(stream, first))
        return;

    const CharSpan startSpan = first.span;
    CharSpan endSpan = startSpan;

    if (first.ch != '#') {
        emitError(stream, startSpan, endSpan, "Expected `#` at start of directive.");
        recover();
        return;
    }

    std::string directive;
    LocatedChar lc;
    while (peekCharExpanded(stream, lc) && isIdentifierChar(static_cast<char>(lc.ch))) {
        getCharExpanded(stream, lc);
        endSpan = lc.span;
        directive.push_back(static_cast<char>(lc.ch));
    }

    if (directive == "define") {
        while (stream.peekCharRaw(lc) && isSpaceChar(static_cast<char>(lc.ch))) {
            stream.getCharRaw(lc);
            endSpan = lc.span;
        }

        std::string id;
        bool hasDollar = false;
        if (stream.peekCharRaw(lc) && lc.ch == '$') {
            stream.getCharRaw(lc);
            endSpan = lc.span;
            hasDollar = true;

            while (stream.getCommentType() == SourceStream::CommentType::None
                && stream.peekCharRaw(lc)
                && !isWhitespaceChar(static_cast<char>(lc.ch))) {
                stream.getCharRaw(lc);
                endSpan = lc.span;
                id.push_back(static_cast<char>(lc.ch));
            }
        }

        if (!hasDollar || id.empty()) {
            emitError(stream, startSpan, endSpan, "Expected $identifier after #define.");
            recover();
            return;
        }

        while (stream.peekCharRaw(lc) && isSpaceChar(static_cast<char>(lc.ch)))
            stream.getCharRaw(lc);

        // ARIA: stop reading the #define value at the first whitespace or comment
        std::string value;
        while (stream.getCommentType() == SourceStream::CommentType::None
            && stream.peekCharRaw(lc)
            && !isWhitespaceChar(static_cast<char>(lc.ch))) {
            stream.getCharRaw(lc);
            value.push_back(static_cast<char>(lc.ch));
        }

        addDefinition(id, value);
    }
    else if (directive == "include") {
        while (peekCharExpanded(stream, lc) && isSpaceChar(static_cast<char>(lc.ch))) {
            getCharExpanded(stream, lc);
            endSpan = lc.span;
        }

        std::string path;
        bool valid = false;

        if (peekCharExpanded(stream, lc) && lc.ch == '"') {
            getCharExpanded(stream, lc);
            endSpan = lc.span;

            while (peekCharExpanded(stream, lc) && lc.ch != '"' && lc.ch != '\r' && lc.ch != '\n') {
                getCharExpanded(stream, lc);
                endSpan = lc.span;
                path.push_back(static_cast<char>(lc.ch));
            }

            if (peekCharExpanded(stream, lc) && lc.ch == '"') {
                getCharExpanded(stream, lc);
                endSpan = lc.span;
                valid = true;
            }
        }

        if (!valid) {
            emitError(stream, startSpan, endSpan, "Expected \"file.sfz\" after #include.");
            recover();
            return;
        }

        const uint32_t traceId = endSpan.macroTraceId != 0 ? endSpan.macroTraceId : startSpan.macroTraceId;
        std::replace(path.begin(), path.end(), '\\', '/');
        includeNewFile(u8Path(path), nullptr, stream.makeRange(startSpan, endSpan), traceId);
    }
    else {
        emitError(stream, startSpan, endSpan, "Unrecognized directive `" + directive + "`");
        recover();
    }
}

void Parser::processHeader()
{
    SourceStream& stream = *_included.back();

    LocatedChar first;
    if (!getCharExpanded(stream, first))
        return;

    const CharSpan startSpan = first.span;
    CharSpan endSpan = startSpan;

    if (first.ch != '<') {
        emitError(stream, startSpan, endSpan, "Expected `<` at start of header.");
        recover();
        return;
    }

    std::string name;
    LocatedChar lc;
    while (peekCharExpanded(stream, lc) && lc.ch != '\r' && lc.ch != '\n' && lc.ch != '>') {
        getCharExpanded(stream, lc);
        endSpan = lc.span;
        name.push_back(static_cast<char>(lc.ch));
    }

    if (!peekCharExpanded(stream, lc) || lc.ch != '>') {
        emitError(stream, startSpan, endSpan, "Expected `>` at end of header.");
        recover();
        return;
    }

    getCharExpanded(stream, lc);
    endSpan = lc.span;

    if (!isIdentifier(name)) {
        emitError(stream, startSpan, endSpan, "The header name `" + name + "` is not a valid identifier.");
        recover();
        return;
    }

    flushCurrentHeader();

    _currentHeader = name;
    if (_listener)
        _listener->onParseHeader(stream.makeRange(startSpan, endSpan), name);
}

void Parser::processOpcode()
{
    SourceStream& stream = *_included.back();

    LocatedChar first;
    if (!peekCharExpanded(stream, first))
        return;

    const CharSpan opcodeStartSpan = first.span;
    CharSpan opcodeEndSpan {
        first.span.startLine,
        first.span.startColumn,
        first.span.startLine,
        first.span.startColumn,
        first.span.macroTraceId,
    };

    std::string name;
    LocatedChar lc;
    while (peekCharExpanded(stream, lc) && isIdentifierChar(static_cast<char>(lc.ch))) {
        getCharExpanded(stream, lc);
        opcodeEndSpan = lc.span;
        name.push_back(static_cast<char>(lc.ch));
    }

    if (name.empty()) {
        emitError(stream, opcodeStartSpan, opcodeEndSpan, "Expected opcode name.");
        recover();
        return;
    }

    LocatedChar eqChar;
    const bool hasNext = peekCharExpanded(stream, eqChar);
    if (!hasNext || eqChar.ch != '=') {
        const uint32_t traceId = opcodeEndSpan.macroTraceId != 0
            ? opcodeEndSpan.macroTraceId
            : (hasNext && eqChar.span.macroTraceId != 0 ? eqChar.span.macroTraceId : opcodeStartSpan.macroTraceId);
        emitError(stream, opcodeStartSpan, opcodeEndSpan, "Expected `=` after opcode name.", traceId);
        recover();
        return;
    }

    getCharExpanded(stream, eqChar);

    CharSpan valueStartSpan {
        eqChar.span.endLine,
        eqChar.span.endColumn,
        eqChar.span.endLine,
        eqChar.span.endColumn,
        eqChar.span.macroTraceId,
    };
    CharSpan valueEndSpan = valueStartSpan;
    bool hasValue = false;

    // If we're parsing a base64 data field, ignore comments and $ expansions until the next header/directive
    if (name == "base64data") {
        std::string valueRaw;
        while (stream.peekCharRaw(lc) && lc.ch != '<' && lc.ch != '#') {
            stream.getCharRaw(lc);
            if (!hasValue) {
                valueStartSpan = lc.span;
                hasValue = true;
            }

            valueEndSpan = lc.span;
            valueRaw.push_back(static_cast<char>(lc.ch));
        }

        _currentOpcodes.emplace_back(name, valueRaw);

        if (_listener) {
            _listener->onParseOpcode(
                stream.makeRange(opcodeStartSpan, opcodeEndSpan),
                stream.makeRange(valueStartSpan, valueEndSpan),
                name,
                valueRaw);
        }

        return;
    }

    std::string value;
    auto appendChar = [&](const LocatedChar& c) {
        if (!hasValue) {
            valueStartSpan = c.span;
            hasValue = true;
        }

        valueEndSpan = c.span;
        value.push_back(static_cast<char>(c.ch));
    };

    std::vector<LocatedChar> pending;
    for (;;) {
        if (stream.getCommentType() != SourceStream::CommentType::None)
            break;

        if (!peekCharExpanded(stream, lc))
            break;

        if (lc.ch == '/' && stream.getCommentType() != SourceStream::CommentType::None)
            break;

        if (lc.ch == '\r' || lc.ch == '\n' || lc.ch == '<')
            break;

        if (!isSpaceChar(static_cast<char>(lc.ch))) {
            getCharExpanded(stream, lc);
            appendChar(lc);
            continue;
        }

        // Speculatively buffer spaces to determine whether another syntax element follows
        pending.clear();
        while (peekCharExpanded(stream, lc) && isSpaceChar(static_cast<char>(lc.ch))) {
            getCharExpanded(stream, lc);
            pending.push_back(lc);
        }

        if (stream.getCommentType() != SourceStream::CommentType::None) {
            stream.putBackExpanded(pending);
            break;
        }

        if (!peekCharExpanded(stream, lc) || lc.ch == '\r' || lc.ch == '\n' || lc.ch == '<') {
            stream.putBackExpanded(pending);
            break;
        }

        if (lc.ch == '/' && stream.getCommentType() != SourceStream::CommentType::None) {
            stream.putBackExpanded(pending);
            break;
        }

        if (lc.ch == '#') {
            getCharExpanded(stream, lc);
            pending.push_back(lc);

            std::string dir;
            while (peekCharExpanded(stream, lc) && isIdentifierChar(static_cast<char>(lc.ch))) {
                getCharExpanded(stream, lc);
                pending.push_back(lc);
                dir.push_back(static_cast<char>(lc.ch));
            }

            if (dir == "define" || dir == "include") {
                stream.putBackExpanded(pending);
                break;
            }

            for (const LocatedChar& p : pending)
                appendChar(p);

            continue;
        }

        if (isIdentifierChar(static_cast<char>(lc.ch))) {
            while (peekCharExpanded(stream, lc) && isIdentifierChar(static_cast<char>(lc.ch))) {
                getCharExpanded(stream, lc);
                pending.push_back(lc);
            }

            if (peekCharExpanded(stream, lc) && lc.ch == '=') {
                stream.putBackExpanded(pending);
                break;
            }

            for (const LocatedChar& p : pending)
                appendChar(p);

            continue;
        }

        for (const LocatedChar& p : pending)
            appendChar(p);
    }

    if (!_currentHeader)
        emitWarning(stream, opcodeStartSpan, valueEndSpan, "The opcode is not under any header.");

    _currentOpcodes.emplace_back(name, value);

    if (_listener) {
        _listener->onParseOpcode(
            stream.makeRange(opcodeStartSpan, opcodeEndSpan),
            stream.makeRange(valueStartSpan, valueEndSpan),
            name,
            value);
    }
}

std::string Parser::withMacroContext(const SourceStream* stream, uint32_t macroTraceId, const std::string& message) const
{
    if (!stream || macroTraceId == 0)
        return message;

    const std::string& trace = stream->macroTrace(macroTraceId);
    if (trace.empty())
        return message;

    return message + " (in expansion of " + trace + ")";
}

void Parser::emitError(const SourceRange& range, const std::string& message)
{
    ++_errorCount;
    if (_listener)
        _listener->onParseError(range, message);
}

void Parser::emitError(const SourceStream& stream, const CharSpan& startSpan, const CharSpan& endSpan, const std::string& message, uint32_t macroTraceId)
{
    const uint32_t effectiveTraceId = macroTraceId != 0
        ? macroTraceId
        : (endSpan.macroTraceId != 0 ? endSpan.macroTraceId : startSpan.macroTraceId);
    emitError(stream.makeRange(startSpan, endSpan), withMacroContext(&stream, effectiveTraceId, message));
}

void Parser::emitWarning(const SourceRange& range, const std::string& message)
{
    ++_warningCount;
    if (_listener)
        _listener->onParseWarning(range, message);
}

void Parser::emitWarning(const SourceStream& stream, const CharSpan& startSpan, const CharSpan& endSpan, const std::string& message, uint32_t macroTraceId)
{
    const uint32_t effectiveTraceId = macroTraceId != 0
        ? macroTraceId
        : (endSpan.macroTraceId != 0 ? endSpan.macroTraceId : startSpan.macroTraceId);
    emitWarning(stream.makeRange(startSpan, endSpan), withMacroContext(&stream, effectiveTraceId, message));
}

void Parser::recover()
{
    SourceStream& stream = *_included.back();

    // unwind any active macro expansion frames, then skip the rest of the current file line
    stream.unwindMacros();

    LocatedChar lc;
    while (stream.peekCharRaw(lc) && lc.ch != '\n')
        stream.getCharRaw(lc);
}

void Parser::flushCurrentHeader()
{
    if (_currentHeader) {
        if (_listener)
            _listener->onParseFullBlock(*_currentHeader, _currentOpcodes);

        _currentHeader.reset();
    }

    _currentOpcodes.clear();
}

bool Parser::getCharExpanded(SourceStream& stream, LocatedChar& out)
{
    for (;;) {
        bool alreadyExpanded = false;
        if (!stream.getCharBuffered(out, alreadyExpanded))
            return false;

        if (alreadyExpanded || out.ch != '$')
            return true;

        expandDollarInStream(stream, out.span);
    }
}

bool Parser::peekCharExpanded(SourceStream& stream, LocatedChar& out)
{
    if (!getCharExpanded(stream, out))
        return false;

    stream.putBackExpanded(out);
    return true;
}

void Parser::expandDollarInStream(SourceStream& stream, const CharSpan& dollarSpan)
{
    std::vector<LocatedChar> probed;
    std::string candidate;
    probed.reserve(std::min<size_t>(_maxDefineNameLength, 64));
    candidate.reserve(std::min<size_t>(_maxDefineNameLength, 64));

    auto def = _currentDefinitions.end();
    LocatedChar lc;

    // ARIA: accumulate characters after $ until matching the shortest known variable name
    while (candidate.size() < _maxDefineNameLength
        && stream.peekCharRaw(lc)
        && _defineNameChars[lc.ch]) {
        stream.getCharRaw(lc);
        probed.push_back(lc);
        candidate.push_back(static_cast<char>(lc.ch));
        def = _currentDefinitions.find(candidate);
        if (def != _currentDefinitions.end())
            break;
    }

    if (def != _currentDefinitions.end()) {
        CharSpan site = dollarSpan;
        if (!probed.empty()) {
            site.endLine = probed.back().span.endLine;
            site.endColumn = probed.back().span.endColumn;
        }

        if (stream.isMacroActive(candidate)) {
            emitError(stream, site, site, "Recursive macro expansion of $" + candidate + ".", dollarSpan.macroTraceId);
            return;
        }

        if (stream.macroDepth() >= _maxExpansionDepth) {
            emitError(stream, site, site, "Exceeded maximum macro expansion depth (" + std::to_string(_maxExpansionDepth) + ").", dollarSpan.macroTraceId);
            return;
        }

        stream.pushMacro(candidate, def->second, site);
        return;
    }

    stream.putBackRaw(probed);

    std::string undefName;
    CharSpan endSpan = dollarSpan;
    while (stream.peekCharRaw(lc) && isIdentifierChar(static_cast<char>(lc.ch))) {
        stream.getCharRaw(lc);
        endSpan = lc.span;
        undefName.push_back(static_cast<char>(lc.ch));
    }

    if (undefName.empty())
        emitWarning(stream, dollarSpan, endSpan, "Expected variable name after $.", dollarSpan.macroTraceId);
    else
        emitWarning(stream, dollarSpan, endSpan, "The variable `" + undefName + "` is not defined.", dollarSpan.macroTraceId);
}

size_t Parser::skipWhitespaceExpanded(SourceStream& stream)
{
    size_t count = 0;
    LocatedChar lc;

    while (peekCharExpanded(stream, lc) && isWhitespaceChar(static_cast<char>(lc.ch))) {
        getCharExpanded(stream, lc);
        ++count;
    }

    return count;
}

size_t Parser::skipComment(SourceStream& stream)
{
    const SourceStream::CommentType commentType = stream.getCommentType();
    if (commentType == SourceStream::CommentType::None)
        return 0;

    LocatedChar c1;
    LocatedChar c2;
    stream.getCharRaw(c1);
    stream.getCharRaw(c2);

    const CharSpan startSpan = c1.span;
    CharSpan endSpan = c2.span;
    size_t count = 2;
    bool terminated = false;

    switch (commentType) {
    case SourceStream::CommentType::Line:
        while (!terminated) {
            LocatedChar c;
            if (!stream.getCharRaw(c))
                terminated = true;
            else {
                ++count;
                endSpan = c.span;
                terminated = c.ch == '\r' || c.ch == '\n';
            }
        }
        break;
    case SourceStream::CommentType::Block:
        {
            unsigned char prev = 0;
            LocatedChar curr;
            bool hasCurr = stream.getCharRaw(curr);
            if (hasCurr) {
                ++count;
                endSpan = curr.span;
            }

            while (!terminated && hasCurr) {
                prev = curr.ch;
                hasCurr = stream.getCharRaw(curr);
                if (hasCurr) {
                    ++count;
                    endSpan = curr.span;
                    terminated = prev == '*' && curr.ch == '/';
                }
            }
        }
        break;
    default:
        assert(false);
        break;
    }

    if (!terminated)
        emitError(stream, startSpan, endSpan, "Unterminated block comment.");

    return count;
}

bool Parser::isIdentifierChar(char c)
{
    return c == '_' ||
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9');
}

bool Parser::isSpaceChar(char c)
{
    return c == ' ' || c == '\t';
}

bool Parser::isWhitespaceChar(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool Parser::isIdentifier(absl::string_view s)
{
    if (s.empty())
        return false;

    for (char c : s) {
        if (!isIdentifierChar(c))
            return false;
    }

    return true;
}

} // namespace sfz
