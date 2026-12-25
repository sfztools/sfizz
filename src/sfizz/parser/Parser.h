// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../Opcode.h"
#include "../Filesystem.h"
#include "../FileSource.h"
#include <absl/types/optional.h>
#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>
#include <cstdint>
#include <string>
#include <memory>
#include <vector>

namespace sfz {

class SourceStream;
class ParserListener;
struct CharSpan;
struct LocatedChar;
struct TokenRange;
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

    /**
     * @brief Set where the parsed file and the files that it includes are read
     * from, which is the file system by default.
     */
    void setFileSource(std::shared_ptr<const FileSource> source) { _fileSource = std::move(source); }

    void parseFile(const fs::path& path);
    void parseString(const fs::path& path, absl::string_view sfzView);

    void setRecursiveIncludeGuardEnabled(bool en) { _recursiveIncludeGuardEnabled = en; }
    void setMaximumIncludeDepth(size_t depth) { _maxIncludeDepth = depth; }
    void setMaximumExpansionDepth(size_t depth) { _maxExpansionDepth = depth; }
    void setMaximumExpansionSize(size_t bytes) { _maxExpansionSize = bytes; }

    const fs::path& originalDirectory() const noexcept { return _originalDirectory; }

    typedef absl::flat_hash_set<std::string> IncludeFileSet;
    typedef absl::flat_hash_map<std::string, std::string> DefinitionSet;

    const IncludeFileSet& getIncludedFiles() const noexcept { return _pathsIncluded; }
    // The main file or the included files which could not be opened, without duplicates
    const std::vector<fs::path>& getMissingFiles() const noexcept { return _missingFiles; }
    const DefinitionSet& getDefines() const noexcept { return _currentDefinitions; }

    size_t getErrorCount() const noexcept { return _errorCount; }
    size_t getWarningCount() const noexcept { return _warningCount; }

    using Listener = ParserListener;

    void setListener(Listener* listener) noexcept { _listener = listener; }

private:
    void parse(const fs::path& path, absl::optional<absl::string_view> text);
    void includeNewFile(const fs::path& path, absl::optional<absl::string_view> text, const TokenRange* includeStmt = nullptr);
    void addDefinition(absl::string_view id, absl::string_view value);
    absl::string_view matchVariable(absl::string_view text) const;
    void processTopLevel();
    void processDirective();
    void processHeader();
    void processOpcode();
    void extractOpcodeValue(SourceStream& stream, std::string& value, TokenRange& range);
    bool startsStatement(SourceStream& stream, std::vector<LocatedChar>& pending);

    // errors and warnings
    void emitError(const SourceRange& range, const std::string& message);
    void emitError(const SourceStream& stream, const TokenRange& range, const std::string& message);
    void emitWarning(const SourceRange& range, const std::string& message);
    void emitWarning(const SourceStream& stream, const TokenRange& range, const std::string& message);
    static std::string withMacroContext(const SourceStream& stream, const TokenRange& range, const std::string& message);

    // recover after error
    void recover();

    // state handling
    void flushCurrentHeader();

    // character stream helpers, which expand `$` variables if `expand` is set
    bool getCharExpanded(SourceStream& stream, LocatedChar& out);
    bool peekCharExpanded(SourceStream& stream, LocatedChar& out);
    void expandDollar(SourceStream& stream, const CharSpan& dollarSpan);
    template <class P>
    size_t extractWhile(SourceStream& stream, bool expand, const P& pred, std::string* dst = nullptr, TokenRange* range = nullptr);
    bool extractExactChar(SourceStream& stream, bool expand, char c, TokenRange& range);
    std::string extractWord(SourceStream& stream, TokenRange* range = nullptr);
    bool getValueChar(SourceStream& stream, LocatedChar& out);
    bool skipComment(SourceStream& stream);
    static bool startsComment(SourceStream& stream, const LocatedChar& lc);

    // predicates
    static bool isIdentifierChar(char c);
    static bool isSpaceChar(char c);
    static bool isWhitespaceChar(char c);
    static bool isIdentifier(absl::string_view s);

private:
    Listener* _listener = nullptr;
    std::shared_ptr<const FileSource> _fileSource { FileSource::fileSystem() };

    fs::path _originalDirectory { fs::current_path() };
    DefinitionSet _externalDefinitions;

    // a current list of files included, last one at the back
    std::vector<std::unique_ptr<SourceStream>> _included;

    // recursive include guard & macro expansion limits
    size_t _maxIncludeDepth = 32;
    size_t _maxExpansionDepth = 32;
    bool _recursiveIncludeGuardEnabled = false;
    IncludeFileSet _pathsIncluded;
    std::vector<fs::path> _missingFiles;
    DefinitionSet _currentDefinitions;
    size_t _maxDefineNameLength = 0;
    size_t _maxExpansionSize = 16 * 1024 * 1024;
    size_t _expansionSize = 0; // total bytes of macro content expanded
    bool _expansionSizeExceeded = false;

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
