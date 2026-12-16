#include "tui/archive_view.hpp"
#include "tui/renderer.hpp"

#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>

namespace prism::tui {

namespace {

std::string format_entry_size(size_t bytes) {
    constexpr double kib = 1024.0;
    constexpr double mib = 1024.0 * 1024.0;
    constexpr double gib = 1024.0 * 1024.0 * 1024.0;

    if (bytes < 1024) return std::format("{} B", bytes);
    if (bytes < 1024 * 1024) return std::format("{:.1f} KB", static_cast<double>(bytes) / kib);
    if (bytes < 1024 * 1024 * 1024) return std::format("{:.1f} MB", static_cast<double>(bytes) / mib);
    return std::format("{:.2f} GB", static_cast<double>(bytes) / gib);
}

std::string_view truncate_utf8(std::string_view s, size_t max_cols) noexcept {
    size_t cols = 0;
    size_t i = 0;

    while (i < s.size()) {
        uint8_t c = static_cast<uint8_t>(s[i]);
        size_t char_len = 1;
        if ((c & 0x80) == 0x00) char_len = 1;
        else if ((c & 0xE0) == 0xC0) char_len = 2;
        else if ((c & 0xF0) == 0xE0) char_len = 3;
        else if ((c & 0xF8) == 0xF0) char_len = 4;

        if (cols + 1 > max_cols || i + char_len > s.size()) {
            break;
        }
        i += char_len;
        ++cols;
    }

    return s.substr(0, i);
}

} // namespace

ArchiveView::ArchiveView(std::span<const formats::ArchiveEntry> entries, bool is_zip)
    : entries_(entries), is_zip_(is_zip) {
    build_tree();
}

void ArchiveView::build_tree() {
    nodes_.clear();

    nodes_.push_back(TreeNode{
        .name = "",
        .is_directory = true,
        .expanded = true,
        .parent = 0
    });

    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& entry = entries_[i];
        std::string_view path = entry.path;

        while (path.starts_with("./")) path.remove_prefix(2);
        while (path.starts_with('/')) path.remove_prefix(1);
        while (path.ends_with('/')) path.remove_suffix(1);
        if (path.empty()) continue;

        size_t curr = 0;
        size_t start = 0;

        while (start < path.size()) {
            size_t slash = path.find('/', start);
            bool is_last = (slash == std::string_view::npos);
            std::string_view seg = is_last ? path.substr(start) : path.substr(start, slash - start);
            start = is_last ? path.size() : slash + 1;

            if (seg.empty() || seg == ".") continue;

            std::optional<size_t> found_child;
            for (size_t child_idx : nodes_[curr].children) {
                if (nodes_[child_idx].name == seg) {
                    found_child = child_idx;
                    break;
                }
            }

            if (found_child) {
                curr = *found_child;
                if (is_last) {
                    nodes_[curr].entry_idx = i;
                    if (!entry.is_directory) {
                        nodes_[curr].total_size = entry.size;
                    }
                }
            } else {
                size_t new_idx = nodes_.size();
                bool node_is_dir = is_last ? entry.is_directory : true;

                nodes_.push_back(TreeNode{
                    .name = std::string(seg),
                    .is_directory = node_is_dir,
                    .expanded = false,
                    .parent = curr,
                    .entry_idx = is_last ? std::optional<size_t>{i} : std::nullopt,
                    .total_size = (is_last && !node_is_dir) ? entry.size : 0
                });

                nodes_[curr].children.push_back(new_idx);
                curr = new_idx;
            }
        }
    }

    sort_subtree(0);
    compute_dir_sizes(0);

    if (nodes_[0].children.size() <= 3) {
        for (size_t child_idx : nodes_[0].children) {
            if (nodes_[child_idx].is_directory) {
                nodes_[child_idx].expanded = true;
            }
        }
    }

    rebuild_visible_rows();
}

void ArchiveView::sort_subtree(size_t node_idx) {
    auto& kids = nodes_[node_idx].children;
    std::sort(kids.begin(), kids.end(), [&](size_t a, size_t b) {
        const auto& na = nodes_[a];
        const auto& nb = nodes_[b];
        if (na.is_directory != nb.is_directory) {
            return na.is_directory > nb.is_directory;
        }
        return na.name < nb.name;
    });

    for (size_t child_idx : kids) {
        if (nodes_[child_idx].is_directory) {
            sort_subtree(child_idx);
        }
    }
}

size_t ArchiveView::compute_dir_sizes(size_t node_idx) {
    if (!nodes_[node_idx].is_directory) {
        return nodes_[node_idx].total_size;
    }

    size_t sum = 0;
    for (size_t child_idx : nodes_[node_idx].children) {
        sum += compute_dir_sizes(child_idx);
    }
    nodes_[node_idx].total_size = sum;
    return sum;
}

void ArchiveView::rebuild_visible_rows() {
    visible_rows_.clear();
    collect_visible(0, "", 0);
}

void ArchiveView::collect_visible(size_t node_idx, const std::string& indent, size_t depth) {
    const auto& kids = nodes_[node_idx].children;

    for (size_t i = 0; i < kids.size(); ++i) {
        size_t child_idx = kids[i];
        bool is_last = (i + 1 == kids.size());

        std::string prefix;
        std::string next_indent;

        if (depth == 0) {
            prefix = "";
            next_indent = "";
        } else {
            prefix = indent + (is_last ? "└─ " : "├─ ");
            next_indent = indent + (is_last ? "   " : "│  ");
        }

        visible_rows_.push_back(VisibleRow{
            .node_idx = child_idx,
            .prefix = std::move(prefix)
        });

        if (nodes_[child_idx].is_directory && nodes_[child_idx].expanded) {
            collect_visible(child_idx, next_indent, depth + 1);
        }
    }
}

bool ArchiveView::toggle_expand(size_t visible_row) {
    if (visible_row >= visible_rows_.size()) return false;
    auto& node = nodes_[visible_rows_[visible_row].node_idx];
    if (!node.is_directory) return false;

    node.expanded = !node.expanded;
    rebuild_visible_rows();
    return true;
}

bool ArchiveView::expand(size_t visible_row) {
    if (visible_row >= visible_rows_.size()) return false;
    auto& node = nodes_[visible_rows_[visible_row].node_idx];
    if (!node.is_directory || node.expanded) return false;

    node.expanded = true;
    rebuild_visible_rows();
    return true;
}

std::optional<size_t> ArchiveView::collapse_or_jump_parent(size_t visible_row) {
    if (visible_row >= visible_rows_.size()) return std::nullopt;
    size_t node_idx = visible_rows_[visible_row].node_idx;
    auto& node = nodes_[node_idx];

    if (node.is_directory && node.expanded) {
        node.expanded = false;
        rebuild_visible_rows();
        return visible_row;
    }

    if (node.parent != 0) {
        size_t target_parent = node.parent;
        for (size_t i = 0; i < visible_rows_.size(); ++i) {
            if (visible_rows_[i].node_idx == target_parent) {
                return i;
            }
        }
    }

    return std::nullopt;
}

bool ArchiveView::is_directory(size_t visible_row) const noexcept {
    if (visible_row >= visible_rows_.size()) return false;
    return nodes_[visible_rows_[visible_row].node_idx].is_directory;
}

const formats::ArchiveEntry* ArchiveView::entry_at(size_t visible_row) const noexcept {
    if (visible_row >= visible_rows_.size()) return nullptr;
    const auto& node = nodes_[visible_rows_[visible_row].node_idx];
    if (!node.entry_idx) return nullptr;
    return &entries_[*node.entry_idx];
}

void ArchiveView::render(size_t selected_row,
                         size_t top_row,
                         std::string_view archive_name,
                         std::string_view notice) {
    auto [rows, cols] = get_terminal_size();
    if (rows < 3 || cols == 0) return;

    size_t list_rows = rows - 2;

    std::string frame;
    frame.reserve(rows * cols * 2 + 512);

    frame += "\033[1;1H\033[1m";
    std::string header = is_zip_
        ? std::format(" {:<10} {:<8} {}", "SIZE", "METHOD", "TREE")
        : std::format(" {:<10} {}", "SIZE", "TREE");
    frame.append(truncate_utf8(header, cols > 0 ? cols - 1 : 0));
    frame += "\033[K\033[0m";

    for (size_t i = 0; i < list_rows; ++i) {
        frame += std::format("\033[{};1H", i + 2);

        size_t row_idx = top_row + i;
        if (row_idx < visible_rows_.size()) {
            const auto& vrow = visible_rows_[row_idx];
            const auto& node = nodes_[vrow.node_idx];
            bool is_selected = (row_idx == selected_row);

            std::string size_str = format_entry_size(node.total_size);
            std::string icon = node.is_directory ? (node.expanded ? "▼ " : "▶ ") : "  ";
            std::string display_name = node.is_directory ? (node.name + "/") : node.name;
            std::string tree_col = vrow.prefix + icon + display_name;

            std::string row_text;
            if (is_zip_) {
                std::string method_str = "-";
                if (!node.is_directory && node.entry_idx) {
                    uint16_t m = entries_[*node.entry_idx].compression_method;
                    method_str = (m == 0) ? "Store" : ((m == 8) ? "Deflate" : std::format("M:{}", m));
                }
                row_text = std::format(" {:<10} {:<8} {}", size_str, method_str, tree_col);
            } else {
                row_text = std::format(" {:<10} {}", size_str, tree_col);
            }

            std::string_view safe_row = truncate_utf8(row_text, cols > 0 ? cols - 1 : 0);

            if (is_selected) {
                frame += "\033[7m";
                frame.append(safe_row);
                frame += "\033[K\033[0m";
            } else {
                frame.append(safe_row);
                frame += "\033[K";
            }
        } else {
            frame += "~\033[K";
        }
    }

    frame += std::format("\033[{};1H", rows);
    std::string status;

    if (!notice.empty()) {
        status = std::format(" {} | {}", archive_name, notice);
    } else if (cols >= 78) {
        status = std::format(
            " {} | {}/{} | Enter: open | e: extract | h/l: fold | q: quit",
            archive_name,
            visible_rows_.empty() ? 0 : selected_row + 1,
            visible_rows_.size()
        );
    } else {
        status = std::format(
            " {} ({}/{})",
            archive_name,
            visible_rows_.empty() ? 0 : selected_row + 1,
            visible_rows_.size()
        );
    }

    frame += "\033[7m";
    frame.append(truncate_utf8(status, cols > 0 ? cols - 1 : 0));
    frame += "\033[K\033[0m";

    ::write(STDOUT_FILENO, frame.data(), frame.size());
}

} // namespace prism::tui