#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <span>
#include <optional>

namespace prism::formats {

struct ArchiveEntry {
    std::string path;
    size_t size{0};
    size_t compressed_size{0};
    size_t data_offset{0};
    uint16_t compression_method{0};
    bool is_directory{false};
};

struct EntryData{
    std::vector<uint8_t> owned_buffer{};
    std::span<const uint8_t> borrowed_view{};

    [[nodiscard]] std::span<const uint8_t> span() const noexcept {
        return owned_buffer.empty() ? borrowed_view : std::span<const uint8_t>(owned_buffer);
    }
};

std::vector<ArchiveEntry> parse_tar(std::span<const uint8_t> data);
std::vector<ArchiveEntry> parse_zip(std::span<const uint8_t> data);

std::optional<EntryData> read_tar_entry(std::span<const uint8_t> archive, const ArchiveEntry& entry);
std::optional<EntryData> read_zip_entry(std::span<const uint8_t> archive, const ArchiveEntry& entry);

} // namespace prism::formats