#include "formats/archive.hpp"
#include <cstring>

namespace prism::formats {

namespace {

constexpr size_t align_to_512(size_t size) noexcept {
    return (size + 511) & ~static_cast<size_t>(511);
}

size_t parse_octal(const char* str, size_t max_len) noexcept {
    size_t val = 0;
    size_t i = 0;

    while (i < max_len && (str[i] == ' ' || str[i] == '0')) {
        ++i;
    }

    while (i < max_len && str[i] >= '0' && str[i] <= '7') {
        val = (val << 3) | static_cast<size_t>(str[i] - '0');
        ++i;
    }

    return val;
}

bool is_zero_block(const uint8_t* block) noexcept {
    uint64_t first_qword = 0;
    std::memcpy(&first_qword, block, sizeof(first_qword));
    if (first_qword != 0) return false;

    for (size_t i = 8; i < 512; ++i) {
        if (block[i] != 0) return false;
    }
    return true;
}

std::string_view read_fixed_string(const char* str, size_t max_len) noexcept {
    size_t len = 0;
    while (len < max_len && str[len] != '\0') {
        ++len;
    }
    return {str, len};
}
} // namespace

std::vector<ArchiveEntry> parse_tar(std::span<const uint8_t> data) {
    std::vector<ArchiveEntry> entries;

    size_t offset = 0;
    while (offset + 512 <= data.size()) {
        const uint8_t* header = data.data() + offset;

        if (is_zero_block(header)) {
            break;
        }

        const char* magic = reinterpret_cast<const char*>(header + 257);
        bool is_ustar = (std::memcmp(magic, "ustar", 5) == 0);

        auto name = read_fixed_string(reinterpret_cast<const char*>(header), 100);
        if (name.empty()) {
            break;
        }

        std::string full_path;
        if (is_ustar) {
            auto prefix = read_fixed_string(reinterpret_cast<const char*>(header + 345), 155);
            if (!prefix.empty()) {
                full_path = std::string(prefix) + "/" + std::string(name);
            } else {
                full_path = std::string(name);
            }
        } else {
            full_path = std::string(name);
        }

        size_t file_size = parse_octal(reinterpret_cast<const char*>(header + 124), 12);

        char typeflag = static_cast<char>(header[156]);
        bool is_dir = (typeflag == '5') || (!full_path.empty() && full_path.back() == '/');

        if (typeflag == 'x' || typeflag == 'g') {
            offset += 512 + align_to_512(file_size);
            continue;
        }
        
        size_t data_offset = offset + 512;

        entries.push_back(ArchiveEntry{
            .path = std::move(full_path),
            .size = file_size,
            .data_offset = data_offset,
            .is_directory = is_dir
        });

        offset += 512 + align_to_512(file_size);
    }
    return entries;
}

std::optional<EntryData> read_tar_entry(std::span<const uint8_t> archive, const ArchiveEntry& entry) {
    if (entry.is_directory) {
        return std::nullopt;
    }
    if (entry.data_offset > archive.size() || entry.size > archive.size() - entry.data_offset) {
        return std::nullopt;
    }

    EntryData result;
    result.borrowed_view = archive.subspan(entry.data_offset, entry.size);
    return result;
}

} // namespace prism::formats