#pragma once

#include "formats/archive.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace prism::engine {

struct ExtractResult {
    bool ok{false};
    std::filesystem::path output_path{};
    size_t bytes_written{0};
    std::string error{};
};

struct InPlaceStats {
    bool ok{false};
    size_t files_extracted{0};
    size_t dirs_created{0};
    size_t fs_block_size{4096};
    size_t punch_calls{0};
    size_t bytes_punched{0};
    size_t disk_bytes_before{0};
    size_t disk_bytes_after{0};
    std::string error{};
};

std::optional<std::filesystem::path> sanitize_relative_path(std::string_view raw_path);

InPlaceStats unpack_in_place(const std::filesystem::path& archive_path,
                             std::span<const uint8_t> archive_data,
                             std::span<const formats::ArchiveEntry> entries,
                             bool is_zip,
                             const std::filesystem::path& dest_dir);

ExtractResult extract_tar_entry(std::span<const uint8_t> archive,
                                const formats::ArchiveEntry& entry,
                                const std::filesystem::path& dest_dir,
                                bool preserve_dirs = false);

ExtractResult extract_zip_entry(std::span<const uint8_t> archive,
                                const formats::ArchiveEntry& entry,
                                const std::filesystem::path& dest_dir,
                                bool preserve_dirs = false);

} // namespace prism::engine