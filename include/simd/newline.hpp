#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace prism::simd {

std::string_view active_backend() noexcept;

size_t count_newlines_scalar(std::span<const uint8_t> data) noexcept;
size_t count_newlines_memchr(std::span<const uint8_t> data) noexcept;
size_t count_newlines_simd(std::span<const uint8_t> data) noexcept;

void index_lines_scalar(std::span<const uint8_t> data,
                        std::vector<size_t>& out_offsets,
                        size_t& out_max_line_len);

void index_lines_simd(std::span<const uint8_t> data,
                      std::vector<size_t>& out_offsets,
                      size_t& out_max_line_len);

} // namespace prism::simd