#pragma once

#include <cstddef>
#include <sys/types.h>

namespace prism::platform {

size_t get_fs_block_size(int fd) noexcept;

size_t get_allocated_bytes(int fd) noexcept;

bool punch_hole(int fd, off_t offset, off_t length) noexcept;

} // namespace prism::platform