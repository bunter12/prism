#pragma once
#include <string>
#include <vector>
#include <span>

namespace prism::formats {

struct ArchiveEntry {
    std::string path;
    size_t size{0};
    size_t data_offset{0};
    bool is_directory{false};
};

std::vector<ArchiveEntry> parse_tar(std::span<const uint8_t> data);

} // namespace prism::formats