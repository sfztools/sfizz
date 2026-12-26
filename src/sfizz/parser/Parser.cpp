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
#include <system_error>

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
    _missingFiles.clear();
    _currentDefinitions = _externalDefinitions;
    _maxDefineNameLength = 0;
    for (const auto& definition : _currentDefinitions)
        _maxDefineNameLength = std::max(_maxDefineNameLength, definition.first.size());

    _expansionSize = 0;
    _expansionSizeExceeded = false;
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
    parse(path, absl::nullopt);
}

void Parser::parseString(const fs::path& path, absl::string_view sfzView)
{
    parse(path, sfzView);
}

void Parser::parse(const fs::path& path, absl::optional<absl::string_view> text)
{
    clear();

    // A relative path starts from the current directory, unless the paths are
    // only names for the source. Not from the directory of the previous file.
    std::error_code ec;
    _originalDirectory = _fileSource->hasNativePaths() ? fs::current_path(ec) : fs::path {};

    if (_listener)
        _listener->onParseBegin();

    includeNewFile(path, text);
    processTopLevel();
    flushCurrentHeader();

    if (_listener)
        _listener->onParseEnd();
}

void Parser::includeNewFile(const fs::path& path, absl::optional<absl::string_view> text, const TokenRange* includeStmt)
{
    fs::path fullPath =
        (path.empty() || path.is_absolute()) ? path : _originalDirectory / path;

    if (_pathsIncluded.empty())
        _originalDirectory = fullPath.parent_path();
    else if (_pathsIncluded.find(fullPath.string()) != _pathsIncluded.end()) {
        if (_recursiveIncludeGuardEnabled)
            return;
    }

    auto includeError = [&](const std::string& message) {
        if (includeStmt) {
            emitError(*_included.back(), *includeStmt, message);
            return;
        }

        SourceLocation loc;
        loc.filePath = std::make_shared<fs::path>(fullPath);
        emitError({ loc, loc }, message);
    };

    if (_included.size() == _maxIncludeDepth) {
        includeError("Exceeded maximum include depth (" + std::to_string(_maxIncludeDepth) + ")");
        return;
    }

    std::unique_ptr<SourceStream> stream = text
        ? absl::make_unique<SourceStream>(path, *text)
        : SourceStream::fromFile(*_fileSource, fullPath);

    if (!stream) {
        includeError("Cannot open file for reading: " + fullPath.string());
        if (std::find(_missingFiles.begin(), _missingFiles.end(), fullPath) == _missingFiles.end())
            _missingFiles.push_back(fullPath);

        return;
    }

    _pathsIncluded.insert(fullPath.string());
    _included.push_back(std::move(stream));
}

void Parser::addDefinition(absl::string_view id, absl::string_view value)
{
    // ARIA: a reference to the variable being redefined is replaced by its
    // previous value, so `#define $X $X-b` appends to `$X`. Other references
    // are kept, and expanded when the variable is used.
    std::string newValue;
    auto previous = _currentDefinitions.find(id);

    if (previous == _currentDefinitions.end())
        newValue = std::string(value);
    else {
        for (size_t i = 0; i < value.size();) {
            if (value[i] != '$') {
                newValue.push_back(value[i++]);
                continue;
            }

            const absl::string_view name = matchVariable(value.substr(i + 1));
            if (name == id)
                newValue += previous->second;
            else {
                newValue.push_back('$');
                newValue.append(name.data(), name.size());
            }

            i += 1 + name.size();
        }
    }

    _currentDefinitions[id] = std::move(newValue);
    _maxDefineNameLength = std::max(_maxDefineNameLength, id.size());
}

absl::string_view Parser::matchVariable(absl::string_view text) const
{
    // ARIA: the variable is the shortest sequence of characters which is defined
    const size_t maxLength = std::min(text.size(), _maxDefineNameLength);

    for (size_t length = 1; length <= maxLength && !isWhitespaceChar(text[length - 1]); ++length) {
        absl::string_view name = text.substr(0, length);
        if (_currentDefinitions.find(name) != _currentDefinitions.end())
            return name;
    }

    return {};
}

void Parser::processTopLevel()
{
    while (!_included.empty()) {
        SourceStream& stream = *_included.back();

        while (extractWhile(stream, true, isWhitespaceChar) || skipComment(stream));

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

    TokenRange range(first.span);

    if (first.ch != '#') {
        emitError(stream, range, "Expected `#` at start of directive.");
        recover();
        return;
    }

    // The directive name is not expanded, so that `#define$X` does not expand `$X`
    std::string directive;
    extractWhile(stream, false, isIdentifierChar, &directive, &range);

    if (directive == "define") {
        // ARIA: the name and the value are single words, which are not expanded
        extractWhile(stream, false, isSpaceChar, nullptr, &range);

        std::string id;
        if (extractExactChar(stream, false, '$', range))
            id = extractWord(stream, &range);

        if (id.empty()) {
            emitError(stream, range, "Expected $identifier after #define.");
            recover();
            return;
        }

        extractWhile(stream, false, isSpaceChar);
        addDefinition(id, extractWord(stream));
    }
    else if (directive == "include") {
        extractWhile(stream, true, isSpaceChar, nullptr, &range);

        std::string path;
        bool valid = extractExactChar(stream, true, '"', range);
        if (valid) {
            extractWhile(stream, true, [](char c) { return c != '"' && c != '\r' && c != '\n'; }, &path, &range);
            valid = extractExactChar(stream, true, '"', range);
        }

        if (!valid) {
            emitError(stream, range, "Expected \"file.sfz\" after #include.");
            recover();
            return;
        }

        std::replace(path.begin(), path.end(), '\\', '/');
        includeNewFile(u8Path(path), absl::nullopt, &range);
    }
    else {
        emitError(stream, range, "Unrecognized directive `" + directive + "`");
        recover();
    }
}

void Parser::processHeader()
{
    SourceStream& stream = *_included.back();

    LocatedChar first;
    if (!getCharExpanded(stream, first))
        return;

    TokenRange range(first.span);

    if (first.ch != '<') {
        emitError(stream, range, "Expected `<` at start of header.");
        recover();
        return;
    }

    std::string name;
    extractWhile(stream, true, [](char c) { return c != '\r' && c != '\n' && c != '>'; }, &name, &range);

    if (!extractExactChar(stream, true, '>', range)) {
        emitError(stream, range, "Expected `>` at end of header.");
        recover();
        return;
    }

    if (!isIdentifier(name)) {
        emitError(stream, range, "The header name `" + name + "` is not a valid identifier.");
        recover();
        return;
    }

    flushCurrentHeader();

    _currentHeader = name;
    if (_listener)
        _listener->onParseHeader(stream.makeRange(range), name);
}

void Parser::processOpcode()
{
    SourceStream& stream = *_included.back();

    LocatedChar first;
    if (!peekCharExpanded(stream, first))
        return;

    TokenRange nameRange(first.span.startPoint());
    std::string name;
    extractWhile(stream, true, isIdentifierChar, &name, &nameRange);

    if (name.empty()) {
        emitError(stream, nameRange, "Expected opcode name.");
        recover();
        return;
    }

    TokenRange equalRange;
    if (!extractExactChar(stream, true, '=', equalRange)) {
        emitError(stream, nameRange, "Expected `=` after opcode name.");
        recover();
        return;
    }

    TokenRange valueRange(equalRange.end.endPoint());
    std::string value;

    if (name == "base64data") {
        // ignore comments and `$` until the next header or directive
        extractWhile(stream, false, [](char c) { return c != '<' && c != '#'; }, &value, &valueRange);
    }
    else {
        extractOpcodeValue(stream, value, valueRange);

        if (!_currentHeader) {
            TokenRange opcodeRange = nameRange;
            opcodeRange.extend(valueRange.end);
            emitWarning(stream, opcodeRange, "The opcode is not under any header.");
        }
    }

    _currentOpcodes.emplace_back(name, value);

    if (_listener)
        _listener->onParseOpcode(stream.makeRange(nameRange), stream.makeRange(valueRange), name, value);
}

void Parser::extractOpcodeValue(SourceStream& stream, std::string& value, TokenRange& range)
{
    auto append = [&](const LocatedChar& lc) {
        range.extend(lc.span);
        value.push_back(lc.ch);
    };

    std::vector<LocatedChar> pending;
    LocatedChar lc;
    while (getValueChar(stream, lc)) {
        if (!isSpaceChar(lc.ch)) {
            append(lc);
            continue;
        }

        // Spaces end the value if they are trailing or followed by another statement
        pending.assign(1, lc);
        bool hasNext;
        while ((hasNext = getValueChar(stream, lc)) && isSpaceChar(lc.ch))
            pending.push_back(lc);

        if (hasNext)
            pending.push_back(lc);

        if (!hasNext || startsStatement(stream, pending)) {
            stream.putBack(pending);
            break;
        }

        for (const LocatedChar& p : pending)
            append(p);
    }
}

bool Parser::startsStatement(SourceStream& stream, std::vector<LocatedChar>& pending)
{
    const char first = pending.back().ch;
    const bool directive = first == '#';
    if (!directive && !isIdentifierChar(first))
        return false;

    // Read the rest of the directive or opcode name into `pending`
    std::string word;
    LocatedChar lc;
    while (directive ? stream.getChar(lc) : getCharExpanded(stream, lc)) {
        if (!isIdentifierChar(lc.ch)) {
            stream.putBack(lc);
            break;
        }

        pending.push_back(lc);
        word.push_back(lc.ch);
    }

    if (directive)
        return word == "define" || word == "include";

    return peekCharExpanded(stream, lc) && lc.ch == '=';
}

std::string Parser::withMacroContext(const SourceStream& stream, const TokenRange& range, const std::string& message)
{
    if (range.macroTraceId == 0)
        return message;

    return message + " (in expansion of " + stream.macroTrace(range.macroTraceId) + ")";
}

void Parser::emitError(const SourceRange& range, const std::string& message)
{
    ++_errorCount;
    if (_listener)
        _listener->onParseError(range, message);
}

void Parser::emitError(const SourceStream& stream, const TokenRange& range, const std::string& message)
{
    emitError(stream.makeRange(range), withMacroContext(stream, range, message));
}

void Parser::emitWarning(const SourceRange& range, const std::string& message)
{
    ++_warningCount;
    if (_listener)
        _listener->onParseWarning(range, message);
}

void Parser::emitWarning(const SourceStream& stream, const TokenRange& range, const std::string& message)
{
    emitWarning(stream.makeRange(range), withMacroContext(stream, range, message));
}

void Parser::recover()
{
    SourceStream& stream = *_included.back();

    // drop the macro expansions in progress, then skip the rest of the line
    stream.unwindMacros();
    extractWhile(stream, false, [](char c) { return c != '\n'; });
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
    while (stream.getChar(out)) {
        if (out.ch != '$')
            return true;

        expandDollar(stream, out.span);
    }

    return false;
}

bool Parser::peekCharExpanded(SourceStream& stream, LocatedChar& out)
{
    if (!getCharExpanded(stream, out))
        return false;

    stream.putBack(out);
    return true;
}

void Parser::expandDollar(SourceStream& stream, const CharSpan& dollarSpan)
{
    // ARIA: the variable is the shortest sequence of characters after `$` which is defined
    std::vector<LocatedChar> probed;
    std::string name;
    auto def = _currentDefinitions.end();
    LocatedChar lc;

    while (name.size() < _maxDefineNameLength && stream.getChar(lc)) {
        if (isWhitespaceChar(lc.ch)) {
            stream.putBack(lc);
            break;
        }

        probed.push_back(lc);
        name.push_back(lc.ch);
        def = _currentDefinitions.find(name);
        if (def != _currentDefinitions.end())
            break;
    }

    if (def == _currentDefinitions.end()) {
        stream.putBack(probed);

        TokenRange range(dollarSpan);
        std::string undefName;
        extractWhile(stream, false, isIdentifierChar, &undefName, &range);

        if (undefName.empty())
            emitWarning(stream, range, "Expected variable name after $.");
        else
            emitWarning(stream, range, "The variable `" + undefName + "` is not defined.");

        return;
    }

    CharSpan site = dollarSpan;
    site.endLine = probed.back().span.endLine;
    site.endColumn = probed.back().span.endColumn;

    // Diagnostics are reported in the context of the enclosing expansion
    TokenRange siteRange(site);
    siteRange.macroTraceId = stream.currentTraceId();

    const std::string& content = def->second;

    // Once the size limit is reached, report every variable left unexpanded
    if (_expansionSizeExceeded && !content.empty()) {
        emitWarning(stream, siteRange, "The variable `" + name + "` is not expanded: maximum macro expansion size exceeded.");
        return;
    }

    if (content.size() > _maxExpansionSize - _expansionSize) {
        emitError(stream, siteRange, "Exceeded maximum macro expansion size (" + std::to_string(_maxExpansionSize) + " bytes).");
        _expansionSizeExceeded = true;
        stream.abortMacros();
        return;
    }

    switch (stream.pushMacro(name, content, site, _maxExpansionDepth)) {
    case SourceStream::PushResult::Pushed:
        _expansionSize += content.size();
        break;
    case SourceStream::PushResult::Recursive:
        emitError(stream, siteRange, "Recursive macro expansion of $" + name + ".");
        stream.abortMacros();
        break;
    case SourceStream::PushResult::TooDeep:
        emitError(stream, siteRange, "Exceeded maximum macro expansion depth (" + std::to_string(_maxExpansionDepth) + ").");
        stream.abortMacros();
        break;
    }
}

template <class P>
size_t Parser::extractWhile(SourceStream& stream, bool expand, const P& pred, std::string* dst, TokenRange* range)
{
    if (!expand)
        return stream.extractRawWhile(pred, dst, range);

    size_t count = 0;
    LocatedChar lc;

    while (getCharExpanded(stream, lc)) {
        if (!pred(lc.ch)) {
            stream.putBack(lc);
            break;
        }

        if (dst)
            dst->push_back(lc.ch);

        if (range)
            range->extend(lc.span);

        ++count;
    }

    return count;
}

bool Parser::extractExactChar(SourceStream& stream, bool expand, char c, TokenRange& range)
{
    LocatedChar lc;
    if (!(expand ? getCharExpanded(stream, lc) : stream.getChar(lc)))
        return false;

    if (lc.ch != c) {
        stream.putBack(lc);
        return false;
    }

    range.extend(lc.span);
    return true;
}

std::string Parser::extractWord(SourceStream& stream, TokenRange* range)
{
    std::string word;
    LocatedChar lc;

    while (stream.getChar(lc)) {
        if (isWhitespaceChar(lc.ch) || startsComment(stream, lc)) {
            stream.putBack(lc);
            break;
        }

        word.push_back(lc.ch);
        if (range)
            range->extend(lc.span);
    }

    return word;
}

bool Parser::getValueChar(SourceStream& stream, LocatedChar& out)
{
    if (!getCharExpanded(stream, out))
        return false;

    if (out.ch == '\r' || out.ch == '\n' || out.ch == '<' || startsComment(stream, out)) {
        stream.putBack(out);
        return false;
    }

    return true;
}

bool Parser::startsComment(SourceStream& stream, const LocatedChar& lc)
{
    LocatedChar next;
    return lc.ch == '/' && stream.peekChar(next) && (next.ch == '/' || next.ch == '*');
}

bool Parser::skipComment(SourceStream& stream)
{
    LocatedChar lc;
    if (!stream.getChar(lc))
        return false;

    if (!startsComment(stream, lc)) {
        stream.putBack(lc);
        return false;
    }

    TokenRange range(lc.span);
    stream.getChar(lc);
    range.extend(lc.span);

    if (lc.ch == '/') {
        // line comment: up to and including the end of line
        extractWhile(stream, false, [](char c) { return c != '\r' && c != '\n'; });
        stream.getChar(lc);
        return true;
    }

    // block comment
    char prev = 0;
    while (stream.getChar(lc)) {
        range.extend(lc.span);
        if (prev == '*' && lc.ch == '/')
            return true;

        prev = lc.ch;
    }

    emitError(stream, range, "Unterminated block comment.");
    return true;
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
