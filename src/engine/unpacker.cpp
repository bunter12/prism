#include "engine/unpacker.hpp"

#include <fcntl.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <format>
#include <vector>

namespace prism::engine {

namespace {

constexpr size_t   kStreamChunkSize = 64 * 1024;
constexpr uint32_t kZipLfhSignature = 0x04034b50;
constexpr size_t   kMinZipLfhSize   = 30;

uint16_t read_le16(const uint8_t* ptr) noexcept {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(ptr[0]) |
        (static_cast<uint16_t>(ptr[1]) << 8)
    );
}

uint32_t read_le32(const uint8_t* ptr) noexcept {
    return static_cast<uint32_t>(ptr[0]) |
           (static_cast<uint32_t>(ptr[1]) << 8) |
           (static_cast<uint32_t>(ptr[2]) << 16) |
           (static_cast<uint32_t>(ptr[3]) << 24);
}

struct OutFdGuard {
    int fd{-1};
    ~OutFdGuard() {
        if (fd >= 0) ::close(fd);
    }
};

bool write_all(int fd, const uint8_t* data, size_t size) noexcept {
    size_t written = 0;
    while (written < size) {
        ssize_t n = ::write(fd, data + written, size - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        written += static_cast<size_t>(n);
    }
    return true;
}

std::optional<std::filesystem::path> prepare_target_path(std::string_view raw_entry_path,
                                                         const std::filesystem::path& dest_dir,
                                                         bool preserve_dirs,
                                                         std::string& out_error) {
    auto safe_rel = sanitize_relative_path(raw_entry_path);
    if (!safe_rel) {
        out_error = "Blocked unsafe path (Zip Slip protection)";
        return std::nullopt;
    }

    std::filesystem::path final_path = preserve_dirs
        ? (dest_dir / *safe_rel)
        : (dest_dir / safe_rel->filename());

    if (final_path.filename().empty() || final_path.filename() == "." || final_path.filename() == "..") {
        out_error = "Invalid output filename";
        return std::nullopt;
    }

    std::error_code ec;
    if (final_path.has_parent_path()) {
        std::filesystem::create_directories(final_path.parent_path(), ec);
        if (ec) {
            out_error = "Failed to create directories: " + ec.message();
            return std::nullopt;
        }
    }

    return final_path;
}

} // namespace

std::optional<std::filesystem::path> sanitize_relative_path(std::string_view raw_path) {
    if (raw_path.empty()) return std::nullopt;

    std::string normalized(raw_path);
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    std::filesystem::path raw(normalized);
    std::filesystem::path clean;

    for (const auto& part : raw) {
        std::string s = part.string();
        if (s.empty() || s == "/" || s == ".") {
            continue;
        }
        if (s == "..") {
            return std::nullopt;
        }
        clean /= part;
    }

    if (clean.empty()) {
        return std::nullopt;
    }
    return clean;
}

ExtractResult extract_tar_entry(std::span<const uint8_t> archive,
                                const formats::ArchiveEntry& entry,
                                const std::filesystem::path& dest_dir,
                                bool preserve_dirs) {
    ExtractResult res;

    if (entry.is_directory) {
        res.error = "Cannot extract directory as single file";
        return res;
    }
    if (entry.data_offset > archive.size() || entry.size > archive.size() - entry.data_offset) {
        res.error = "Archive entry out of bounds (corrupt TAR)";
        return res;
    }

    auto target = prepare_target_path(entry.path, dest_dir, preserve_dirs, res.error);
    if (!target) return res;

    int fd = ::open(target->c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        res.error = std::format("Cannot open output file: {}", std::strerror(errno));
        return res;
    }
    OutFdGuard guard{fd};

    const uint8_t* src = archive.data() + entry.data_offset;
    size_t remaining = entry.size;
    size_t offset = 0;

    while (remaining > 0) {
        size_t chunk = std::min(remaining, kStreamChunkSize);
        if (!write_all(fd, src + offset, chunk)) {
            res.error = std::format("Write failed: {}", std::strerror(errno));
            return res;
        }
        offset += chunk;
        remaining -= chunk;
    }

    res.ok = true;
    res.output_path = *target;
    res.bytes_written = entry.size;
    return res;
}

ExtractResult extract_zip_entry(std::span<const uint8_t> archive,
                                const formats::ArchiveEntry& entry,
                                const std::filesystem::path& dest_dir,
                                bool preserve_dirs) {
    ExtractResult res;

    if (entry.is_directory) {
        res.error = "Cannot extract directory as single file";
        return res;
    }

    if (entry.data_offset + kMinZipLfhSize > archive.size()) {
        res.error = "ZIP Local File Header out of bounds";
        return res;
    }

    const uint8_t* lfh = archive.data() + entry.data_offset;
    if (read_le32(lfh) != kZipLfhSignature) {
        res.error = "Invalid ZIP Local File Header signature";
        return res;
    }

    uint16_t lfh_name_len  = read_le16(lfh + 26);
    uint16_t lfh_extra_len = read_le16(lfh + 28);
    size_t payload_offset  = entry.data_offset + kMinZipLfhSize + lfh_name_len + lfh_extra_len;

    if (payload_offset > archive.size() || entry.compressed_size > archive.size() - payload_offset) {
        res.error = "ZIP payload out of bounds";
        return res;
    }

    auto target = prepare_target_path(entry.path, dest_dir, preserve_dirs, res.error);
    if (!target) return res;

    int fd = ::open(target->c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        res.error = std::format("Cannot open output file: {}", std::strerror(errno));
        return res;
    }
    OutFdGuard guard{fd};

    const uint8_t* payload = archive.data() + payload_offset;

    if (entry.compression_method == 0) {
        size_t remaining = entry.size;
        size_t offset = 0;
        while (remaining > 0) {
            size_t chunk = std::min(remaining, kStreamChunkSize);
            if (!write_all(fd, payload + offset, chunk)) {
                res.error = std::format("Write failed: {}", std::strerror(errno));
                return res;
            }
            offset += chunk;
            remaining -= chunk;
        }
        res.ok = true;
        res.output_path = *target;
        res.bytes_written = entry.size;
        return res;
    }

    if (entry.compression_method == 8) {
        z_stream strm{};
        strm.zalloc = nullptr;
        strm.zfree  = nullptr;
        strm.opaque = nullptr;

        if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) {
            res.error = "Failed to initialize zlib inflate";
            return res;
        }

        struct ZlibGuard {
            z_stream* s;
            ~ZlibGuard() { inflateEnd(s); }
        } zguard{&strm};

        std::vector<uint8_t> out_buf(kStreamChunkSize);
        size_t in_offset = 0;
        size_t in_remaining = entry.compressed_size;
        size_t total_written = 0;
        int ret = Z_OK;

        while (ret != Z_STREAM_END) {
            if (strm.avail_in == 0 && in_remaining > 0) {
                size_t in_chunk = std::min(in_remaining, kStreamChunkSize);
                strm.next_in  = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(payload + in_offset));
                strm.avail_in = static_cast<uInt>(in_chunk);
                in_offset    += in_chunk;
                in_remaining -= in_chunk;
            }

            strm.next_out  = reinterpret_cast<Bytef*>(out_buf.data());
            strm.avail_out = static_cast<uInt>(out_buf.size());

            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END) {
                res.error = std::format("Deflate decompression failed (zlib code {})", ret);
                return res;
            }

            size_t produced = out_buf.size() - static_cast<size_t>(strm.avail_out);
            if (produced > 0) {
                if (!write_all(fd, out_buf.data(), produced)) {
                    res.error = std::format("Write failed: {}", std::strerror(errno));
                    return res;
                }
                total_written += produced;
            }
            if (strm.avail_in == 0 && in_remaining == 0 && produced == 0 && ret != Z_STREAM_END) {
                res.error = "Truncated deflate stream";
                return res;
            }
        }

        res.ok = true;
        res.output_path = *target;
        res.bytes_written = total_written;
        return res;
    }

    res.error = std::format("Unsupported ZIP compression method: {}", entry.compression_method);
    return res;
}

} // namespace prism::engine