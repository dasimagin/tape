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

class Input {
public:
  virtual ~Input() = default;
  // Short reads are allowed. Zero means EOF.
  [[nodiscard]] virtual Result<size_t> read(
      const uint64_t offset,
      const std::span<uint8_t> buffer) = 0;
  [[nodiscard]] virtual uint64_t size() const = 0;
};

struct Source {
  std::unique_ptr<Input> meta;
  std::unique_ptr<Input> index;
  std::unique_ptr<Input> data;
};

class Output {
public:
  virtual ~Output() = default;
  [[nodiscard]] virtual Result<void> write(const Bytes bytes) = 0;
  [[nodiscard]] virtual Result<void> flush() = 0;
  [[nodiscard]] virtual Result<void> close() = 0;
};

struct Sink {
  std::unique_ptr<Output> meta;
  std::unique_ptr<Output> index;
  std::unique_ptr<Output> data;
};

class FileSink {
  class Stream final : public Output {
    std::FILE *file;

  public:
    explicit Stream(std::FILE *const f) : file(f) {}
    ~Stream() override {
      if (file) {
        std::fclose(file);
      }
    }

    Result<void> write(const Bytes bytes) override {
      if (!file || std::fwrite(bytes.data(), 1, bytes.size(), file) != bytes.size()) {
        return std::unexpected(Status::IoError);
      }
      return {};
    }

    Result<void> flush() override {
      if (!file || std::fflush(file)) {
        return std::unexpected(Status::IoError);
      }
      return {};
    }

    Result<void> close() override {
      if (file && std::fclose(std::exchange(file, nullptr))) {
        return std::unexpected(Status::IoError);
      }
      return {};
    }
  };

  static std::unique_ptr<Output> open(const std::filesystem::path &path) {
    auto *const file = std::fopen(path.c_str(), "wbx");
    return file ? std::make_unique<Stream>(file) : nullptr;
  }

public:
  [[nodiscard]] static Result<Sink> create(const std::filesystem::path &path) {
    std::error_code ec;
    if (!std::filesystem::create_directory(path, ec)) {
      return std::unexpected(ec ? Status::IoError : Status::AlreadyExists);
    }
    Sink sink{open(path / "meta"), open(path / "index"), open(path / "data")};
    if (!sink.meta || !sink.index || !sink.data) {
      return std::unexpected(Status::IoError);
    }
    return sink;
  }
};

namespace detail {

inline tape_output output(Output *const stream) {
  return {stream,
          [](void *ctx, const uint8_t *data, const size_t size) -> size_t {
            return static_cast<Output *>(ctx)->write({data, size}) ? size : SIZE_MAX;
          },
          [](void *ctx) { return static_cast<Output *>(ctx)->flush().has_value(); }};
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
