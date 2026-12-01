#pragma once

#include "formats/archive.hpp"
#include <string_view>

namespace prism::tui{

class ArchiveView {
public:
    ArchiveView(std::span<const formats::ArchiveEntry> entries, bool iz_zip);

    void render(size_t selected_idx,
                size_t top_idx,
                std::string_view archive_name,
                std::string_view notice = "");

    [[nodiscard]] size_t count() const noexcept { return entries_.size(); }

    bool toggle_expand(size_t visible_row);
    bool expand(size_t visible_row);

    std::optional<size_t> collapse_or_jump_parent(size_t visible_row);

    [[nodiscard]] size_t visible_count() const noexcept { return visible_rows_.size(); }
    [[nodiscard]] bool is_directory(size_t visible_row) const noexcept;
    [[nodiscard]] const formats::ArchiveEntry* entry_at(size_t visible_row) const noexcept;
private:
    std::span<const formats::ArchiveEntry> entries_;
    bool is_zip_{false};

    struct TreeNode {
        std::string name;
        bool is_directory{false};
        bool expanded{false};
        size_t parent{0};
        std::vector<size_t> children;
        std::optional<size_t> entry_idx;
        size_t total_size{0};
    };

    struct VisibleRow {
        size_t node_idx{0};
        std::string prefix;
    };

    void build_tree();
    void sort_subtree(size_t node_idx);
    size_t compute_dir_sizes(size_t node_idx);
    void rebuild_visible_rows();
    void collect_visible(size_t node_idx, const std::string& indent, size_t depth);

    std::vector<TreeNode> nodes_;
    std::vector<VisibleRow> visible_rows_;
};

} // namespace prism::tui