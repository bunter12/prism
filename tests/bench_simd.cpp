#include "simd/newline.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <iostream>
#include <vector>

namespace {

template <typename T>
void do_not_optimize(const T& value) {
    asm volatile("" : : "r,m"(value) : "memory");
}

bool verify_correctness() {
    const std::vector<size_t> edge_sizes = {
        0, 1, 2, 7, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 4031, 4032, 4033, 4096, 8197
    };

    for (size_t sz : edge_sizes) {
        std::vector<uint8_t> buf(sz);
        for (size_t i = 0; i < sz; ++i) {
            if (i % 13 == 0) buf[i] = '\n';
            else if (i % 13 == 12) buf[i] = '\r';
            else buf[i] = static_cast<uint8_t>('a' + (i % 26));
        }

        auto span = std::span<const uint8_t>(buf);
        size_t c_scalar = prism::simd::count_newlines_scalar(span);
        size_t c_memchr = prism::simd::count_newlines_memchr(span);
        size_t c_simd   = prism::simd::count_newlines_simd(span);

        if (c_scalar != c_memchr || c_scalar != c_simd) {
            std::cerr << std::format(
                "❌ Count mismatch at size {}: scalar={}, memchr={}, simd={}\n",
                sz, c_scalar, c_memchr, c_simd
            );
            return false;
        }

        std::vector<size_t> off_scalar, off_simd;
        size_t max_scalar = 0, max_simd = 0;
        prism::simd::index_lines_scalar(span, off_scalar, max_scalar);
        prism::simd::index_lines_simd(span, off_simd, max_simd);

        if (off_scalar != off_simd || max_scalar != max_simd) {
            std::cerr << std::format(
                "❌ Index mismatch at size {}: offsets({} vs {}), max_len({} vs {})\n",
                sz, off_scalar.size(), off_simd.size(), max_scalar, max_simd
            );
            return false;
        }
    }

    return true;
}

template <typename Fn>
double measure_gb_per_sec(std::span<const uint8_t> data, size_t iters, Fn&& fn, size_t& out_res) {
    out_res = fn(data);
    do_not_optimize(out_res);

    auto t0 = std::chrono::steady_clock::now();
    size_t sink = 0;
    for (size_t i = 0; i < iters; ++i) {
        sink += fn(data);
    }
    do_not_optimize(sink);
    auto t1 = std::chrono::steady_clock::now();

    double seconds = std::chrono::duration<double>(t1 - t0).count();
    double total_gb = (static_cast<double>(data.size()) * static_cast<double>(iters)) / (1024.0 * 1024.0 * 1024.0);
    return total_gb / seconds;
}

} // namespace

int main() {
    std::cout << "\n  ⚡ prism SIMD Verification & Microbenchmark\n";
    std::cout << "  ────────────────────────────────────────────────────────────────\n";
    std::cout << "  Active Backend: " << prism::simd::active_backend() << "\n\n";

    if (!verify_correctness()) {
        return 1;
    }
    std::cout << "  ✅ Correctness Verification: PASSED (all edge boundaries bit-exact)\n\n";

    constexpr size_t kBufSize = 64 * 1024 * 1024;
    constexpr size_t kIters   = 15;
    std::vector<uint8_t> payload(kBufSize, static_cast<uint8_t>('x'));
    for (size_t i = 63; i < kBufSize; i += 64) {
        payload[i] = '\n';
    }
    auto span = std::span<const uint8_t>(payload);

    size_t r_scalar = 0, r_memchr = 0, r_simd = 0;
    double gbs_scalar = measure_gb_per_sec(span, kIters, prism::simd::count_newlines_scalar, r_scalar);
    double gbs_memchr = measure_gb_per_sec(span, kIters, prism::simd::count_newlines_memchr, r_memchr);
    double gbs_simd   = measure_gb_per_sec(span, kIters, prism::simd::count_newlines_simd, r_simd);

    std::cout << "  [Benchmark 1: Newline Counting (64 MB x 15 iters)]\n";
    std::cout << std::format("  Scalar loop : {:6.2f} GB/s  (count={})\n", gbs_scalar, r_scalar);
    std::cout << std::format("  std::memchr : {:6.2f} GB/s  (count={})\n", gbs_memchr, r_memchr);
    std::cout << std::format("  prism SIMD  : {:6.2f} GB/s  (count={})  -> {:.2f}x vs Scalar\n\n",
                             gbs_simd, r_simd, gbs_simd / gbs_scalar);

    std::vector<size_t> offsets;
    size_t max_len = 0;

    auto t0 = std::chrono::steady_clock::now();
    prism::simd::index_lines_scalar(span, offsets, max_len);
    auto t1 = std::chrono::steady_clock::now();
    double ms_idx_scalar = std::chrono::duration<double, std::milli>(t1 - t0).count();

    auto t2 = std::chrono::steady_clock::now();
    prism::simd::index_lines_simd(span, offsets, max_len);
    auto t3 = std::chrono::steady_clock::now();
    double ms_idx_simd = std::chrono::duration<double, std::milli>(t3 - t2).count();

    std::cout << "  [Benchmark 2: Full Line Indexing + MaxLen (64 MB, 1M lines)]\n";
    std::cout << std::format("  Scalar index : {:6.2f} ms\n", ms_idx_scalar);
    std::cout << std::format("  SIMD index   : {:6.2f} ms  -> {:.2f}x speedup\n",
                             ms_idx_simd, ms_idx_scalar / ms_idx_simd);
    std::cout << "  ────────────────────────────────────────────────────────────────\n\n";

    return 0;
}