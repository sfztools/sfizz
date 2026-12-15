// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Foldable view of the global/master/group/region hierarchy of an SFZ file.
 */

#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief Tree of the headers of the flattened SFZ file (includes and defines
 * expanded), with the opcodes set at each level.
 *
 * The file is parsed separately from the engine, so this never touches the
 * synth. UI thread only.
 */
class StructureView {
public:
    void loadFile(const std::string& path);
    void loadString(const std::string& path, const std::string& text);

    //! ImGui rendering of the contents (no window of its own; the caller
    //! provides the surrounding child window). Call once per frame.
    void drawContents();

private:
    enum class Level {
        Global,
        Master,
        Group,
        Region,
    };

    //! Nodes are stored in file order, i.e. depth first: the descendants of
    //! the node at index i are the nodes in [i + 1, end).
    struct Node {
        Level level;
        int depth = 0;
        size_t end = 0;
        size_t numRegions = 0;
        std::string label;
        std::string summary; //!< opcodes on a single line, shown while folded
        std::vector<std::pair<std::string, std::string>> opcodes;
        bool open = false;
    };

    //! A visible line: the header of a node, or one of its opcodes.
    struct Row {
        static constexpr size_t header = static_cast<size_t>(-1);
        size_t node;
        size_t opcode;
    };

    class Builder;

    void unfoldUpTo(Level level);
    void rebuildRows();
    void drawHeader(size_t index);
    void drawOpcode(const Node& node, size_t opcode) const;

    std::vector<Node> nodes_;
    std::vector<Row> rows_; // of the unfolded nodes, rebuilt when folding changes
    bool rowsDirty_ = false;
    bool scrollToTop_ = false;
};
