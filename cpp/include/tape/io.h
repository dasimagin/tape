#pragma once

#include <tape/common.h>
#include <tape/core/io.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tape {

namespace detail {

inline tape_sink sink(std::FILE *file) {
  return {file,
          [](void *ctx, const uint8_t *data, size_t size) {
            return std::fwrite(data, 1, size, static_cast<std::FILE *>(ctx));
          },
          [](void *ctx) { return std::fflush(static_cast<std::FILE *>(ctx)) == 0; }};
}

struct Mapping {
  tape_bytes_view bytes{};

  Mapping() = default;
  Mapping(const Mapping &) = delete;
  Mapping &operator=(const Mapping &) = delete;

  ~Mapping() {
    if (bytes.size) {
      munmap(const_cast<uint8_t *>(bytes.data), bytes.size);
    }
  }

  Result<void> open(const std::filesystem::path &path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
      return std::unexpected(Status::IoError);
    }
    struct stat info{};
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
      ::close(fd);
      return std::unexpected(Status::IoError);
    }
    if (info.st_size < static_cast<off_t>(sizeof(Uuid))) {
      ::close(fd);
      return std::unexpected(Status::Truncated);
    }
    const auto size = static_cast<size_t>(info.st_size);
    void *p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (p == MAP_FAILED) {
      return std::unexpected(Status::IoError);
    }
    bytes = {static_cast<const uint8_t *>(p), size};
    return {};
  }
};

} // namespace detail

} // namespace tape
