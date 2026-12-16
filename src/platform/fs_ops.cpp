#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include "platform/fs_ops.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#if defined(__linux__)
#include <linux/falloc.h>
#endif

namespace prism::platform {

size_t get_fs_block_size(int fd) noexcept {
    struct statvfs vfs{};
    if (::fstatvfs(fd, &vfs) == 0 && vfs.f_frsize > 0) {
        return static_cast<size_t>(vfs.f_frsize);
    }

    struct stat sb{};
    if (::fstat(fd, &sb) == 0 && sb.st_blksize > 0) {
        return static_cast<size_t>(sb.st_blksize);
    }

    return 4096;
}

size_t get_allocated_bytes(int fd) noexcept {
    struct stat sb{};
    if (::fstat(fd, &sb) == 0 && sb.st_blocks >= 0) {
        return static_cast<size_t>(sb.st_blocks) * 512;
    }
    return 0;
}

bool punch_hole(int fd, off_t offset, off_t length) noexcept {
    if (fd < 0 || offset < 0 || length <= 0) {
        return false;
    }

#if defined(__linux__)
    return ::fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, offset, length) == 0;
#elif defined(__APPLE__)
    fpunchhole_t args{};
    args.fp_flags  = 0;
    args.reserved  = 0;
    args.fp_offset = offset;
    args.fp_length = length;
    return ::fcntl(fd, F_PUNCHHOLE, &args) == 0;
#else
    (void)fd;
    (void)offset;
    (void)length;
    return false;
#endif
}

} // namespace prism::platform