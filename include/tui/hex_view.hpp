#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace prism::tui {

class HexView {
public:
    static constexpr size_t kBytesPerRow = 16;

    explicit HexView(std::span<const uint8_t> data) noexcept;

    void render(size_t top_row, std::string_view title = "");

    [[nodiscard]] size_t total_rows() const noexcept;
    [[nodiscard]] size_t max_top_row(size_t content_rows) const noexcept;

private:
    std::span<const uint8_t> data_;
};

} // namespace prism::tui