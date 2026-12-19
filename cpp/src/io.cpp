#include "cpp/src/io.h"

#include <fstream>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tape::detail {
namespace {

class FileOutput final : public Output {
  std::ofstream file;

public:
  explicit FileOutput(std::ofstream stream) : file(std::move(stream)) {}

  Result<void> write(const Bytes bytes) override {
    if (!std::in_range<std::streamsize>(bytes.size()) ||
        !file.write(
            reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()))) {
      return std::unexpected(Status::IoError);
    }
    return {};
  }

  Result<void> flush() override {
    if (!file.is_open() || !file.flush()) {
      return std::unexpected(Status::IoError);
    }
    return {};
  }

  Result<void> close() override {
    if (!file.is_open()) {
      return {};
    }
    file.close();
    if (!file) {
      return std::unexpected(Status::IoError);
    }
    return {};
  }
};

std::unique_ptr<Output> openFile(const std::filesystem::path& path) {
  std::ofstream file(path, std::ios::binary | std::ios::noreplace);
  return file ? std::make_unique<FileOutput>(std::move(file)) : nullptr;
}

} // namespace

Result<Sink> makeFileSink(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::create_directory(path, ec)) {
    return std::unexpected(ec ? Status::IoError : Status::AlreadyExists);
  }
  Sink sink{openFile(path / "meta"), openFile(path / "index"), openFile(path / "data")};
  if (!sink.meta || !sink.index || !sink.data) {
    return std::unexpected(Status::IoError);
  }
  return sink;
}

Mapping::~Mapping() {
  if (bytes.size) {
    munmap(const_cast<uint8_t*>(bytes.data), bytes.size);
  }
}

Result<void> Mapping::open(const std::filesystem::path& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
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
  void* const p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
  ::close(fd);
  if (p == MAP_FAILED) {
    return std::unexpected(Status::IoError);
  }
  bytes = {static_cast<const uint8_t*>(p), size};
  return {};
}

} // namespace tape::detail
