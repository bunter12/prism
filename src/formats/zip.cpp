#include "formats/archive.hpp"
#include <sys/types.h>
#include <algorithm>

namespace prism::formats {

namespace {
    constexpr uint32_t kEocdSignature = 0x06054b50;
    constexpr uint32_t kCdfhSignature = 0x02014b50;
    constexpr size_t   kMinEocdSize   = 22;
    constexpr size_t   kMaxCommentLen = 65535;
    constexpr size_t   kMinCdfhSize   = 46;

    uint16_t read_le16(const uint8_t* ptr) noexcept {
        return static_cast<uint16_t>(
            static_cast<uint16_t>(ptr[0]) |
            (static_cast<uint16_t>(ptr[1]) << 8));
    }

    uint32_t read_le32(const uint8_t* ptr) noexcept {
        return static_cast<uint32_t>(ptr[0]) |
                (static_cast<uint32_t>(ptr[1]) << 8) |
                (static_cast<uint32_t>(ptr[2]) << 16) |
                (static_cast<uint32_t>(ptr[3]) << 24);
    }

    bool find_eocd_offset(std::span<const uint8_t> data, size_t& out_offset) noexcept {
        if (data.size() < kMinEocdSize) {
            return false;
        }

        size_t max_search = std::min(data.size(), kMinEocdSize + kMaxCommentLen);
        size_t min_pos = data.size() - max_search;

        for (size_t pos = data.size() - kMinEocdSize; ; --pos) {
            if (read_le32(data.data() + pos) == kEocdSignature) {
                uint16_t comment_len = read_le16(data.data() + pos + 20);
                if (pos + kMinEocdSize + comment_len == data.size()) {
                    out_offset = pos;
                    return true;
                }
            }

            if (pos == min_pos) {
                break;
            }
        }
        return false;
    }

} // namespace

std::vector<ArchiveEntry> parse_zip(std::span<const uint8_t> data){
    std::vector<ArchiveEntry> entries;

    size_t eocd_offset = 0;
    if (!find_eocd_offset(data, eocd_offset)) {
        return entries;
    }

    const uint8_t* eocd = data.data() + eocd_offset;
    uint16_t total_entries = read_le16(eocd + 10);
    uint32_t cd_size       = read_le32(eocd + 12);
    uint32_t cd_offset     = read_le32(eocd + 16);

    if (static_cast<size_t>(cd_offset) + static_cast<size_t>(cd_size) > data.size()) {
        return entries;
    }

    entries.reserve(total_entries);

    size_t pos = cd_offset;
    size_t cd_end = static_cast<size_t>(cd_offset) + static_cast<size_t>(cd_size);

    for (uint16_t i = 0; i < total_entries; ++i) {
        if (pos + kMinCdfhSize > cd_end || pos + kMinCdfhSize > data.size()) {
            break;
        }

        const uint8_t* hdr = data.data() + pos;
        if (read_le32(hdr) != kCdfhSignature) {
            break;
        }

        uint16_t method            = read_le16(hdr + 10);
        uint32_t compressed_size   = read_le32(hdr + 20);
        uint32_t uncompressed_size = read_le32(hdr + 24);
        uint16_t name_len          = read_le16(hdr + 28);
        uint16_t extra_len         = read_le16(hdr + 30);
        uint16_t comment_len       = read_le16(hdr + 32);
        uint32_t local_hdr_offset  = read_le32(hdr + 42);

        size_t next_pos = pos + kMinCdfhSize + name_len + extra_len + comment_len;
        if (next_pos > data.size()) {
            break;
        }

        std::string path(reinterpret_cast<const char*>(hdr + kMinCdfhSize), name_len);
        bool is_dir = !path.empty() && path.back() == '/';

        if (!path.starts_with("__MACOSX/")) {
            entries.push_back(ArchiveEntry{
                .path = std::move(path),
                .size = uncompressed_size,
                .compressed_size = compressed_size,
                .data_offset = local_hdr_offset,
                .compression_method = method,
                .is_directory = is_dir
            });
        }

        pos = next_pos;
    }

    return entries;
}

} // namespace prism::formats