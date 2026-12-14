// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../Opcode.h"
#include "../Filesystem.h"
#include <absl/types/optional.h>
#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>
#include <array>
#include <cstdint>
#include <string>
#include <memory>

namespace sfz {

class Reader;
class SourceStream;
class ParserListener;
struct CharSpan;
struct LocatedChar;
struct SourceLocation;
struct SourceRange;

/**
 * @brief Context-dependent parser for SFZ files
 */
class Parser {
public:
    Parser();
    ~Parser();

    void clear();

    void addExternalDefinition(absl::string_view id, absl::string_view value);
    void clearExternalDefinitions();

    void parseFile(const fs::path& path);
    void parseString(const fs::path& path, absl::string_view sfzView);
    void parseVirtualFile(const fs::path& path, std::unique_ptr<Reader> reader);

    void setRecursiveIncludeGuardEnabled(bool en) { _recursiveIncludeGuardEnabled = en; }
    void setMaximumIncludeDepth(size_t depth) { _maxIncludeDepth = depth; }
    void setMaximumExpansionDepth(size_t depth) { _maxExpansionDepth = depth; }

    const fs::path& originalDirectory() const noexcept { return _originalDirectory; }

    typedef absl::flat_hash_set<std::string> IncludeFileSet;
    typedef absl::flat_hash_map<std::string, std::string> DefinitionSet;

    const IncludeFileSet& getIncludedFiles() const noexcept { return _pathsIncluded; }
    const DefinitionSet& getDefines() const noexcept { return _currentDefinitions; }

    size_t getErrorCount() const noexcept { return _errorCount; }
    size_t getWarningCount() const noexcept { return _warningCount; }

    using Listener = ParserListener;

    void setListener(Listener* listener) noexcept { _listener = listener; }

private:
    void includeNewFile(const fs::path& path, std::unique_ptr<Reader> reader, const SourceRange& includeStmtRange, uint32_t macroTraceId = 0);
    void addDefinition(absl::string_view id, absl::string_view value);
    void rebuildDefinitionMetadata();
    void recordDefinitionMetadata(absl::string_view id);
    void processTopLevel();
    void processDirective();
    void processHeader();
    void processOpcode();

    // errors and warnings
    std::string withMacroContext(const SourceStream* stream, uint32_t macroTraceId, const std::string& message) const;
    void emitError(const SourceRange& range, const std::string& message);
    void emitError(const SourceStream& stream, const CharSpan& startSpan, const CharSpan& endSpan, const std::string& message, uint32_t macroTraceId = 0);
    void emitWarning(const SourceRange& range, const std::string& message);
    void emitWarning(const SourceStream& stream, const CharSpan& startSpan, const CharSpan& endSpan, const std::string& message, uint32_t macroTraceId = 0);

    // recover after error
    void recover();

    // state handling
    void flushCurrentHeader();

    // expanded stream helpers
    bool getCharExpanded(SourceStream& stream, LocatedChar& out);
    bool peekCharExpanded(SourceStream& stream, LocatedChar& out);
    void expandDollarInStream(SourceStream& stream, const CharSpan& dollarSpan);
    size_t skipWhitespaceExpanded(SourceStream& stream);
    size_t skipComment(SourceStream& stream);

    // predicates
    static bool isIdentifierChar(char c);
    static bool isSpaceChar(char c);
    static bool isWhitespaceChar(char c);
    static bool isIdentifier(absl::string_view s);

private:
    Listener* _listener = nullptr;

    fs::path _originalDirectory { fs::current_path() };
    DefinitionSet _externalDefinitions;

    // a current list of files included, last one at the back
    std::vector<std::unique_ptr<SourceStream>> _included;

    // recursive include guard & macro expansion limits
    size_t _maxIncludeDepth = 32;
    size_t _maxExpansionDepth = 32;
    bool _recursiveIncludeGuardEnabled = false;
    IncludeFileSet _pathsIncluded;
    DefinitionSet _currentDefinitions;
    size_t _maxDefineNameLength = 0;
    std::array<bool, 256> _defineNameChars {};

    // parsing state
    absl::optional<std::string> _currentHeader;
    std::vector<Opcode> _currentOpcodes;

    // errors and warnings
    size_t _errorCount = 0;
    size_t _warningCount = 0;
};

/**
 * @brief Source file location for errors and warnings.
 */
struct SourceLocation {
    std::shared_ptr<fs::path> filePath;
    size_t lineNumber = 0;
    size_t columnNumber = 0;
    explicit operator bool() const noexcept { return filePath != nullptr; }
};

/**
 * @brief Range of source file.
 */
struct SourceRange {
    SourceLocation start;
    SourceLocation end;
    explicit operator bool() const noexcept { return bool(start) && bool(end); }
};

} // namespace sfz
