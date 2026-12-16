#include "tui/hex_view.hpp"
#include "tui/renderer.hpp"

#include <unistd.h>

#include <algorithm>
#include <format>
#include <string>

namespace prism::tui {

namespace {

constexpr char kHexDigits[] = "0123456789abcdef";

std::string format_hex_size(size_t bytes) {
    constexpr double kib = 1024.0;
    constexpr double mib = 1024.0 * 1024.0;
    constexpr double gib = 1024.0 * 1024.0 * 1024.0;

    if (bytes < 1024) return std::format("{} B", bytes);
    if (bytes < 1024 * 1024) return std::format("{:.1f} KB", static_cast<double>(bytes) / kib);
    if (bytes < 1024 * 1024 * 1024) return std::format("{:.1f} MB", static_cast<double>(bytes) / mib);
    return std::format("{:.2f} GB", static_cast<double>(bytes) / gib);
}

inline void append_hex_byte(std::string& out, uint8_t b) {
    out.push_back(kHexDigits[(b >> 4U) & 0x0FU]);
    out.push_back(kHexDigits[b & 0x0FU]);
}

inline bool is_printable_ascii(uint8_t b) noexcept {
    return b >= 0x20 && b <= 0x7E;
}

} // namespace

HexView::HexView(std::span<const uint8_t> data) noexcept : data_(data) {}

size_t HexView::total_rows() const noexcept {
    if (data_.empty()) return 0;
    return (data_.size() + kBytesPerRow - 1) / kBytesPerRow;
}

size_t HexView::max_top_row(size_t content_rows) const noexcept {
    size_t rows = total_rows();
    if (rows <= content_rows) return 0;
    return rows - content_rows;
}

void HexView::render(size_t top_row, std::string_view title) {
    auto [rows, cols] = get_terminal_size();
    if (rows < 3 || cols == 0) return;

    size_t content_rows = rows - 2;
    size_t all_rows = total_rows();
    bool show_ascii = (cols >= 78);

    std::string frame;
    frame.reserve(rows * 160 + 512);

    frame += "\033[1;1H\033[1m";
    std::string header = show_ascii
        ? " OFFSET    00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f  ASCII"
        : " OFFSET    00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f";
    if (header.size() >= cols) {
        header = header.substr(0, cols > 0 ? cols - 1 : 0);
    }
    frame.append(header);
    frame += "\033[K\033[0m";

    for (size_t i = 0; i < content_rows; ++i) {
        frame += std::format("\033[{};1H", i + 2);

        size_t row_idx = top_row + i;
        if (row_idx < all_rows) {
            size_t base_offset = row_idx * kBytesPerRow;
            size_t count = std::min(kBytesPerRow, data_.size() - base_offset);

            frame += std::format(" \033[33m{:08x}\033[0m  ", base_offset);

            for (size_t col = 0; col < kBytesPerRow; ++col) {
                if (col == 8) {
                    frame.push_back(' ');
                }
                if (col < count) {
                    uint8_t b = data_[base_offset + col];
                    if (b == 0x00) {
                        frame += "\033[90m00\033[0m "; // Серый для NULL
                    } else if (is_printable_ascii(b)) {
                        frame += "\033[32m";           // Зелёный для ASCII-текста
                        append_hex_byte(frame, b);
                        frame += "\033[0m ";
                    } else {
                        append_hex_byte(frame, b);
                        frame.push_back(' ');
                    }
                } else {
                    frame += "   ";
                }
            }

            if (show_ascii) {
                frame += " \033[90m|\033[0m";
                for (size_t col = 0; col < count; ++col) {
                    uint8_t b = data_[base_offset + col];
                    if (is_printable_ascii(b)) {
                        frame += "\033[32m";
                        frame.push_back(static_cast<char>(b));
                        frame += "\033[0m";
                    } else {
                        frame += "\033[90m.\033[0m";
                    }
                }
                for (size_t col = count; col < kBytesPerRow; ++col) {
                    frame.push_back(' ');
                }
                frame += "\033[90m|\033[0m";
            }

            frame += "\033[K";
        } else {
            frame += "~\033[K";
        }
    }

    frame += std::format("\033[{};1H", rows);

    size_t bottom_row = std::min(top_row + content_rows, all_rows);
    size_t percent = (all_rows > 0) ? (bottom_row * 100) / all_rows : 100;
    size_t current_byte = std::min(top_row * kBytesPerRow, data_.size());

    std::string name = title.empty() ? "prism" : std::string(title);
    std::string status;

    if (cols >= 75) {
        status = std::format(
            " {} [HEX] ({}) | Offset 0x{:08x} ({}%) | j/k/PgDn: scroll | q: exit",
            name, format_hex_size(data_.size()), current_byte, percent
        );
    } else {
        status = std::format(
            " {} [HEX] | 0x{:x} ({}%)",
            name, current_byte, percent
        );
    }

    if (status.size() >= cols) {
        status = status.substr(0, cols > 0 ? cols - 1 : 0);
    }

    frame += "\033[7m";
    frame.append(status);
    frame += "\033[K\033[0m";

    ::write(STDOUT_FILENO, frame.data(), frame.size());
}

} // namespace prism::tui