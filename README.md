# 💎 prism

[![CI (macOS & Linux)](https://github.com/bunter12/prism/actions/workflows/ci.yml/badge.svg)](https://github.com/bunter12/prism/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](https://en.cppreference.com/w/cpp/20)
[![Platform](https://img.shields.io/badge/Platform-macOS%20%7C%20Linux-lightgrey)]()

**High-performance, zero-copy CLI/TUI file & archive inspector** written in Modern C++20 for macOS and Linux.

Inspect multi-gigabyte files, navigate hierarchical TAR/ZIP trees without extracting to disk, perform destructive space-saving `--in-place` unpacking via filesystem hole punching, and analyze binary files in a color-coded $O(1)$ Hex Viewer.

---

## 📸 Preview

| Hex Inspector (`--hex`) | Hierarchical Archive Tree |
| :---: | :---: |
| ![Hex View](docs/screenshots/hex_view.png) | ![Archive Tree](docs/screenshots/archive_tree.png) |

---

## ⚡ Key Engineering Highlights

- **Zero-Copy Virtual Memory (`mmap` + `std::span`):** Maps files directly into virtual address space with RAII lifecycle management (`MADV_SEQUENTIAL`), achieving **$O(1)$ RAM usage** even on 10+ GB files.
- **Hardware-Accelerated SIMD (`ARM64 NEON` & `x86_64 AVX2 + POPCNT`):**
  - 64-byte cache-line unrolled vector scanning on Apple Silicon (**40.73 GB/s** on single core, **4.2x faster** than libc `memchr`).
  - Runtime CPUID dispatch (`__builtin_cpu_supports`) with `__attribute__((target("avx2,popcnt")))` on x86_64 Linux for portability without `SIGILL`.
- **In-Place Space-Saving Unpacking (`--in-place`):**
  - Unpacks archives on low-disk-space environments by deallocating already-extracted blocks on the fly via cross-platform **Hole Punching**:
    - **macOS (APFS):** `fcntl(fd, F_PUNCHHOLE, ...)`
    - **Linux (ext4 / XFS / Btrfs):** `fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, ...)`
  - Strictly aligned to physical filesystem block boundaries (`fstatvfs` / 4 KiB) with `MADV_DONTNEED` page eviction.
- **Zero-Extraction Archive Explorer (TAR & ZIP):**
  - **TAR:** Sequential 512-byte USTAR header jumping without reading payloads.
  - **ZIP:** Reverse EOCD tail scan + Central Directory parsing + streaming 64 KiB `zlib` raw inflate.
  - **Cache-friendly Arena Tree:** Flat `std::vector<TreeNode>` hierarchy with recursive directory size calculation.
  - **Security Hardening:** Protected against **Zip Slip** (Path Traversal) and **Zip Bombs**.
- **Magic-Byte Format Detection & Instant Inspection:**
  - Zero-decode **PNG (`IHDR`)** and **JPEG (`SOF0`/`SOF2`)** header metadata inspection.
  - Automatic detection of **ELF**, **Mach-O**, **TAR**, **ZIP**, **GZIP**, **PNG**, **JPEG**, **GIF**, and **Plain Text**.
- **Custom Flicker-Free POSIX TUI:**
  - RAII `termios` Raw Mode guard with async-signal-safe `SIGINT`/`SIGTERM`/`SIGHUP` restoration.
  - Dynamic window resize handling via `SIGWINCH` (`EINTR` wakeup) and absolute VT100 cursor positioning.

---

## 📊 Benchmarks

### SIMD Newline Scanning & Line Indexing (Apple Silicon ARM64, `-O3`)
*Measured via `prism_bench` on a 64 MB buffer (1,048,576 lines, 15 iterations ≈ 1 GB scanned per algorithm):*

| Algorithm | Throughput / Time | Speedup vs Scalar |
| :--- | :---: | :---: |
| **Newline Counting — Scalar loop** | `6.82 GB/s` | `1.00x` |
| **Newline Counting — `std::memchr`** | `9.65 GB/s` | `1.41x` |
| **Newline Counting — `prism` ARM64 NEON** | **`40.73 GB/s`** | **`5.97x` (`4.22x` vs `memchr`)** |
| **Full Line Indexing (1M lines) — Scalar** | `19.32 ms` | `1.00x` |
| **Full Line Indexing (1M lines) — `prism` SIMD** | **`5.51 ms`** | **`3.50x`** |

### Memory Footprint (`mmap` Zero-Copy)
* Opening a **10 GB** file consumes **~3 MB** peak physical RAM (RSS) with instantaneous startup.

---

## 🏗 Architecture

```text
prism/
├── include/ & src/
│   ├── core/        # RAII mmap wrapper (MappedFile -> std::span<const uint8_t>)
│   ├── platform/    # OS abstraction layer (APFS F_PUNCHHOLE / Linux fallocate)
│   ├── formats/     # Magic-byte detector, PNG/JPEG header parser, TAR & ZIP engines
│   ├── engine/      # Streaming 64 KiB extractor, Zip Slip sanitizer, --in-place unpacker
│   ├── simd/        # ARM64 NEON & x86_64 AVX2 vectorized newline scanner & indexer
│   └── tui/         # RawModeGuard, ANSI keyboard decoder, TextPager, ArchiveView, HexView
└── tests/
    └── bench_simd.cpp  # Bit-exact SIMD verification & throughput benchmark
```

---

## 🛠 Build & Usage

### Prerequisites
- C++20 compiler (`Clang 15+` or `GCC 13+`)
- `CMake 3.20+`
- `zlib` (pre-installed on macOS SDK & standard on Linux via `zlib1g-dev`)

### Build (Release)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
# Install globally to /usr/local/bin
sudo cmake --install build
```

### Build with Sanitizers (ASan + UBSan)
```bash
cmake -B build-san -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
cmake --build build-san
```

### Run SIMD Verification & Benchmark
```bash
./build/prism_bench
```

### CLI Usage
```bash
# Open text file, archive (TAR/ZIP), image (PNG/JPEG), or binary (Mach-O/ELF)
./build/prism <file_path>

# Force Hex Viewer on any file (even archives or text)
./build/prism <file_path> --hex   # or -x

# Destructive space-saving in-place unpacking (with confirmation prompt)
./build/prism archive.zip --in-place
```

### TUI Keybindings

| Key | Text Pager | Archive Tree | Hex Viewer |
| :--- | :--- | :--- | :--- |
| `j` / `k` / `↑` / `↓` | Scroll vertically | Move selection | Scroll rows (16 B) |
| `h` / `l` / `←` / `→` | Scroll horizontally | Collapse / Expand folder | — |
| `Enter` | — | Toggle folder / Preview file | — |
| `e` | — | Extract single file to CWD | — |
| `x` | — | Open selected file in HexView | — |
| `PgUp` / `PgDn` / `Space` | Page scroll | Page scroll | Page scroll |
| `g` / `G` / `Home` / `End` | Top / Bottom | Top / Bottom | Offset 0 / End |
| `q` / `Esc` | Quit / Back | Quit | Quit / Back |

---

## 📄 License
Distributed under the **MIT License**. See [LICENSE](LICENSE) for details.