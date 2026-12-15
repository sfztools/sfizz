// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "StructureView.h"
#include "imgui.h"
#include "parser/Parser.h"
#include "parser/ParserListener.h"
#include "utility/U8Strings.h"
#include <system_error>

namespace {
constexpr size_t kMaxSummaryLength = 300;
constexpr ImVec4 kOpcodeNameColor { 0.55f, 0.75f, 0.95f, 1.0f };
}

/**
 * @brief Collects the blocks of the parser into nodes, nested like the engine
 * does: a header is the child of the last header of a wider scope.
 */
class StructureView::Builder : public sfz::ParserListener {
public:
    explicit Builder(std::vector<Node>& nodes)
        : nodes_(nodes)
    {
    }

    void onParseFullBlock(const std::string& header, const std::vector<sfz::Opcode>& opcodes) override
    {
        Node node;
        if (header == "global")
            node.level = Level::Global;
        else if (header == "master")
            node.level = Level::Master;
        else if (header == "group")
            node.level = Level::Group;
        else if (header == "region")
            node.level = Level::Region;
        else
            return; // control, curve, effect...: not part of the hierarchy

        closeUpTo(node.level);
        node.depth = static_cast<int>(parents_.size());
        node.label = "<" + header + ">";
        if (node.level == Level::Region) {
            node.label += " " + std::to_string(numRegions_++);
            for (size_t parent : parents_)
                ++nodes_[parent].numRegions;
        }

        node.opcodes.reserve(opcodes.size());
        for (const sfz::Opcode& opcode : opcodes) {
            node.opcodes.emplace_back(opcode.name, opcode.value);
            if (opcode.name == header + "_label")
                node.label += " " + opcode.value;

            if (node.summary.size() < kMaxSummaryLength) {
                if (!node.summary.empty())
                    node.summary += "  ";

                node.summary += opcode.name + "=" + opcode.value;
            }
        }
        if (node.summary.size() > kMaxSummaryLength) {
            // Do not cut a UTF-8 sequence in half.
            size_t length = kMaxSummaryLength;
            while (length > 0 && (static_cast<unsigned char>(node.summary[length]) & 0xC0) == 0x80)
                --length;

            node.summary.resize(length);
            node.summary += "...";
        }

        parents_.push_back(nodes_.size());
        nodes_.push_back(std::move(node));
    }

    void onParseEnd() override { closeUpTo(Level::Global); }

private:
    //! End the current nodes which cannot contain a header of this level.
    void closeUpTo(Level level)
    {
        while (!parents_.empty() && nodes_[parents_.back()].level >= level) {
            nodes_[parents_.back()].end = nodes_.size();
            parents_.pop_back();
        }
    }

    std::vector<Node>& nodes_;
    std::vector<size_t> parents_;
    size_t numRegions_ = 0;
};

void StructureView::loadFile(const std::string& path)
{
    // Like the engine, resolve links so that includes are found.
    const fs::path file = u8Path(path);
    std::error_code ec;
    const fs::path realFile = fs::canonical(file, ec);

    nodes_.clear();
    Builder builder(nodes_);
    sfz::Parser parser;
    parser.setListener(&builder);
    parser.parseFile(ec ? file : realFile);
    unfoldUpTo(Level::Master);
    scrollToTop_ = true;
}

void StructureView::loadString(const std::string& path, const std::string& text)
{
    nodes_.clear();
    Builder builder(nodes_);
    sfz::Parser parser;
    parser.setListener(&builder);
    parser.parseString(u8Path(path), text);
    unfoldUpTo(Level::Master);
    scrollToTop_ = true;
}

// Unfold the levels wider than this one, and fold the others.
void StructureView::unfoldUpTo(Level level)
{
    for (Node& node : nodes_)
        node.open = node.level < level;

    rowsDirty_ = true;
}

void StructureView::rebuildRows()
{
    rows_.clear();
    for (size_t i = 0; i < nodes_.size();) {
        const Node& node = nodes_[i];
        rows_.push_back({ i, Row::header });
        if (!node.open) {
            i = node.end;
            continue;
        }

        for (size_t opcode = 0; opcode < node.opcodes.size(); ++opcode)
            rows_.push_back({ i, opcode });

        ++i;
    }
    rowsDirty_ = false;
}

void StructureView::drawHeader(size_t index)
{
    Node& node = nodes_[index];
    const bool leaf = node.opcodes.empty() && node.end == index + 1;
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (leaf)
        flags |= ImGuiTreeNodeFlags_Leaf;

    ImGui::PushID(static_cast<int>(index));
    ImGui::SetNextItemOpen(node.open);
    const bool open = ImGui::TreeNodeEx("##node", flags, "%s", node.label.c_str());
    ImGui::PopID();
    if (!leaf && open != node.open) {
        node.open = open;
        rowsDirty_ = true;
    }

    if (node.level != Level::Region) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%zu region%s)", node.numRegions, node.numRegions == 1 ? "" : "s");
    }
    if (!node.open && !node.summary.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", node.summary.c_str());
    }
}

void StructureView::drawOpcode(const Node& node, size_t opcode) const
{
    const auto& [name, value] = node.opcodes[opcode];
    ImGui::PushStyleColor(ImGuiCol_Text, kOpcodeNameColor);
    ImGui::TextUnformatted(name.c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::TextUnformatted("=");
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::TextUnformatted(value.c_str());
}

void StructureView::drawContents()
{
    if (ImGui::Button("Fold all"))
        unfoldUpTo(Level::Global);

    ImGui::SameLine();
    if (ImGui::Button("Show regions"))
        unfoldUpTo(Level::Region);

    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Unfold everything but the regions");

    ImGui::SameLine();
    if (ImGui::Button("Unfold all")) {
        for (Node& node : nodes_)
            node.open = true;

        rowsDirty_ = true;
    }

    ImGui::Separator();

    if (scrollToTop_) {
        ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
        scrollToTop_ = false;
    }
    ImGui::BeginChild("structurescroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    if (rowsDirty_)
        rebuildRows();

    if (rows_.empty())
        ImGui::TextDisabled("No region in the file");

    // Only submit the visible lines: unfolded instruments can have 100k+ of them.
    const float indent = ImGui::GetStyle().IndentSpacing;
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows_.size()));
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const Row& row = rows_[static_cast<size_t>(i)];
            const Node& node = nodes_[row.node];
            const bool isHeader = row.opcode == Row::header;
            const float x = indent * static_cast<float>(isHeader ? node.depth : node.depth + 1);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + x);
            if (isHeader)
                drawHeader(row.node);
            else
                drawOpcode(node, row.opcode);
        }
    }
    ImGui::EndChild();
}
