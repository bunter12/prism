#include "simd/newline.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__x86_64__)
#include <immintrin.h>
#endif

namespace prism::simd {

size_t count_newlines_scalar(std::span<const uint8_t> data) noexcept {
    size_t count = 0;
    const uint8_t* ptr = data.data();
    const size_t n = data.size();
    for (size_t i = 0; i < n; ++i) {
        count += (ptr[i] == '\n') ? 1U : 0U;
    }
    return count;
}

size_t count_newlines_memchr(std::span<const uint8_t> data) noexcept {
    size_t count = 0;
    const uint8_t* ptr = data.data();
    const uint8_t* end = ptr + data.size();

    while (ptr < end) {
        const void* found = ::memchr(ptr, '\n', static_cast<size_t>(end - ptr));
        if (!found) break;
        ++count;
        ptr = static_cast<const uint8_t*>(found) + 1;
    }
    return count;
}

void index_lines_scalar(std::span<const uint8_t> data,
                        std::vector<size_t>& out_offsets,
                        size_t& out_max_line_len) {
    out_offsets.clear();
    out_max_line_len = 0;
    if (data.empty()) return;

    out_offsets.push_back(0);
    size_t line_start = 0;

    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '\n') {
            size_t len = (i > line_start && data[i - 1] == '\r')
                             ? (i - 1 - line_start)
                             : (i - line_start);
            out_max_line_len = std::max(out_max_line_len, len);

            if (i + 1 < data.size()) {
                out_offsets.push_back(i + 1);
            }
            line_start = i + 1;
        }
    }

    if (line_start < data.size()) {
        out_max_line_len = std::max(out_max_line_len, data.size() - line_start);
    }
}

#if defined(__aarch64__)

namespace {

size_t count_newlines_neon(std::span<const uint8_t> data) noexcept {
    const uint8_t* ptr = data.data();
    const size_t n = data.size();
    size_t i = 0;
    size_t total = 0;

    const uint8x16_t nl = vdupq_n_u8(static_cast<uint8_t>('\n'));

    while (i + 64 <= n) {
        uint8x16_t acc = vdupq_n_u8(0);
        size_t chunks = std::min<size_t>((n - i) / 64, 63);

        for (size_t c = 0; c < chunks; ++c) {
            uint8x16_t v0 = vld1q_u8(ptr + i);
            uint8x16_t v1 = vld1q_u8(ptr + i + 16);
            uint8x16_t v2 = vld1q_u8(ptr + i + 32);
            uint8x16_t v3 = vld1q_u8(ptr + i + 48);

            acc = vsubq_u8(acc, vceqq_u8(v0, nl));
            acc = vsubq_u8(acc, vceqq_u8(v1, nl));
            acc = vsubq_u8(acc, vceqq_u8(v2, nl));
            acc = vsubq_u8(acc, vceqq_u8(v3, nl));

            i += 64;
        }

        total += static_cast<size_t>(vaddlvq_u8(acc));
    }

    if (i + 16 <= n) {
        uint8x16_t acc = vdupq_n_u8(0);
        while (i + 16 <= n) {
            uint8x16_t v = vld1q_u8(ptr + i);
            acc = vsubq_u8(acc, vceqq_u8(v, nl));
            i += 16;
        }
        total += static_cast<size_t>(vaddlvq_u8(acc));
    }

    for (; i < n; ++i) {
        total += (ptr[i] == '\n') ? 1U : 0U;
    }

    return total;
}

inline uint32_t neon_movemask(uint8x16_t cmp) noexcept {
    static constexpr uint8_t kBitWeights[16] = {
        1, 2, 4, 8, 16, 32, 64, 128,
        1, 2, 4, 8, 16, 32, 64, 128
    };
    const uint8x16_t weights = vld1q_u8(kBitWeights);
    const uint8x16_t masked = vandq_u8(cmp, weights);
    const uint8_t lo = vaddv_u8(vget_low_u8(masked));
    const uint8_t hi = vaddv_u8(vget_high_u8(masked));
    return static_cast<uint32_t>(lo) | (static_cast<uint32_t>(hi) << 8);
}

void index_lines_neon(std::span<const uint8_t> data,
                      std::vector<size_t>& out_offsets,
                      size_t& out_max_line_len) {
    out_offsets.clear();
    out_max_line_len = 0;
    if (data.empty()) return;

    size_t estimated_lines = count_newlines_neon(data) + 1;
    out_offsets.reserve(estimated_lines);
    out_offsets.push_back(0);

    const uint8_t* ptr = data.data();
    const size_t n = data.size();
    const uint8x16_t nl = vdupq_n_u8(static_cast<uint8_t>('\n'));

    size_t line_start = 0;
    size_t i = 0;

    while (i + 16 <= n) {
        uint8x16_t v = vld1q_u8(ptr + i);
        uint8x16_t cmp = vceqq_u8(v, nl);

        if (vmaxvq_u8(cmp) != 0) {
            uint32_t mask = neon_movemask(cmp);
            while (mask != 0) {
                size_t nl_pos = i + static_cast<size_t>(std::countr_zero(mask));
                size_t len = (nl_pos > line_start && ptr[nl_pos - 1] == '\r')
                                 ? (nl_pos - 1 - line_start)
                                 : (nl_pos - line_start);
                out_max_line_len = std::max(out_max_line_len, len);

                if (nl_pos + 1 < n) {
                    out_offsets.push_back(nl_pos + 1);
                }
                line_start = nl_pos + 1;
                mask &= (mask - 1);
            }
        }
        i += 16;
    }

    for (; i < n; ++i) {
        if (ptr[i] == '\n') {
            size_t len = (i > line_start && ptr[i - 1] == '\r')
                             ? (i - 1 - line_start)
                             : (i - line_start);
            out_max_line_len = std::max(out_max_line_len, len);
            if (i + 1 < n) {
                out_offsets.push_back(i + 1);
            }
            line_start = i + 1;
        }
    }

    if (line_start < n) {
        out_max_line_len = std::max(out_max_line_len, n - line_start);
    }
}

} // namespace

#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))

namespace {

__attribute__((target("avx2,popcnt")))
size_t count_newlines_avx2(std::span<const uint8_t> data) noexcept {
    const uint8_t* ptr = data.data();
    const size_t n = data.size();
    size_t i = 0;
    size_t total = 0;

    const __m256i nl = _mm256_set1_epi8('\n');

    while (i + 64 <= n) {
        __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ptr + i));
        __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ptr + i + 32));

        uint32_t m0 = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(v0, nl)));
        uint32_t m1 = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(v1, nl)));

        total += static_cast<size_t>(std::popcount(m0)) + static_cast<size_t>(std::popcount(m1));
        i += 64;
    }

    while (i + 32 <= n) {
        __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ptr + i));
        uint32_t m = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(v, nl)));
        total += static_cast<size_t>(std::popcount(m));
        i += 32;
    }

    for (; i < n; ++i) {
        total += (ptr[i] == '\n') ? 1U : 0U;
    }

    return total;
}

__attribute__((target("avx2,popcnt")))
void index_lines_avx2(std::span<const uint8_t> data,
                      std::vector<size_t>& out_offsets,
                      size_t& out_max_line_len) {
    out_offsets.clear();
    out_max_line_len = 0;
    if (data.empty()) return;

    size_t estimated_lines = count_newlines_avx2(data) + 1;
    out_offsets.reserve(estimated_lines);
    out_offsets.push_back(0);

    const uint8_t* ptr = data.data();
    const size_t n = data.size();
    const __m256i nl = _mm256_set1_epi8('\n');

    size_t line_start = 0;
    size_t i = 0;

    while (i + 32 <= n) {
        __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ptr + i));
        uint32_t mask = static_cast<uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(v, nl)));

        while (mask != 0) {
            size_t nl_pos = i + static_cast<size_t>(std::countr_zero(mask));
            size_t len = (nl_pos > line_start && ptr[nl_pos - 1] == '\r')
                             ? (nl_pos - 1 - line_start)
                             : (nl_pos - line_start);
            out_max_line_len = std::max(out_max_line_len, len);

            if (nl_pos + 1 < n) {
                out_offsets.push_back(nl_pos + 1);
            }
            line_start = nl_pos + 1;
            mask &= (mask - 1);
        }
        i += 32;
    }

    for (; i < n; ++i) {
        if (ptr[i] == '\n') {
            size_t len = (i > line_start && ptr[i - 1] == '\r')
                             ? (i - 1 - line_start)
                             : (i - line_start);
            out_max_line_len = std::max(out_max_line_len, len);
            if (i + 1 < n) {
                out_offsets.push_back(i + 1);
            }
            line_start = i + 1;
        }
    }

    if (line_start < n) {
        out_max_line_len = std::max(out_max_line_len, n - line_start);
    }
}

bool cpu_has_avx2_popcnt() noexcept {
    static const bool supported =
        __builtin_cpu_supports("avx2") && __builtin_cpu_supports("popcnt");
    return supported;
}

} // namespace

#endif

std::string_view active_backend() noexcept {
#if defined(__aarch64__)
    return "ARM64 NEON (128-bit, 4x Cache-Line Unrolled)";
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    if (cpu_has_avx2_popcnt()) {
        return "x86_64 AVX2 + POPCNT (256-bit, Runtime CPUID)";
    }
    return "x86_64 Scalar/memchr Fallback";
#else
    return "Generic Scalar/memchr Fallback";
#endif
}

size_t count_newlines_simd(std::span<const uint8_t> data) noexcept {
#if defined(__aarch64__)
    return count_newlines_neon(data);
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    if (cpu_has_avx2_popcnt()) {
        return count_newlines_avx2(data);
    }
    return count_newlines_memchr(data);
#else
    return count_newlines_memchr(data);
#endif
}

void index_lines_simd(std::span<const uint8_t> data,
                      std::vector<size_t>& out_offsets,
                      size_t& out_max_line_len) {
#if defined(__aarch64__)
    index_lines_neon(data, out_offsets, out_max_line_len);
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    if (cpu_has_avx2_popcnt()) {
        index_lines_avx2(data, out_offsets, out_max_line_len);
        return;
    }
    index_lines_scalar(data, out_offsets, out_max_line_len);
#else
    index_lines_scalar(data, out_offsets, out_max_line_len);
#endif
}

} // namespace prism::simd