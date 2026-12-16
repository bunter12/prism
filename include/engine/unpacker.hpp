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

std::optional<std::filesystem::path> sanitize_relative_path(std::string_view raw_path);

ExtractResult extract_tar_entry(std::span<const uint8_t> archive,
                                const formats::ArchiveEntry& entry,
                                const std::filesystem::path& dest_dir,
                                bool preserve_dirs = false);

ExtractResult extract_zip_entry(std::span<const uint8_t> archive,
                                const formats::ArchiveEntry& entry,
                                const std::filesystem::path& dest_dir,
                                bool preserve_dirs = false);

} // namespace prism::engine