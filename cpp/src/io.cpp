#include "cpp/src/io.h"

#include <cstring>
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

// A file mapped into memory.
class FileInput final : public Input {
  const Bytes bytes;

public:
  explicit FileInput(const Bytes bytes) : bytes(bytes) {}

  FileInput(const FileInput&) = delete;

  FileInput& operator=(const FileInput&) = delete;

  ~FileInput() override { munmap(const_cast<uint8_t*>(bytes.data()), bytes.size()); }

  Bytes contents() const { return bytes; }

  // The reader never reads past the end.
  Result<size_t> read(const uint64_t offset, const std::span<uint8_t> buffer) override {
    std::memcpy(buffer.data(), bytes.data() + offset, buffer.size());
    return buffer.size();
  }

  uint64_t size() const override { return bytes.size(); }
};

Result<std::unique_ptr<Input>> mapFile(const std::filesystem::path& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return std::unexpected(Status::IoError);
  }
  struct stat info{};
  if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
    ::close(fd);
    return std::unexpected(Status::IoError);
  }
  if (!info.st_size) { // an empty file cannot be mapped
    ::close(fd);
    return std::unexpected(Status::Corrupted);
  }
  const auto size = static_cast<size_t>(info.st_size);
  void* const p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
  ::close(fd);
  if (p == MAP_FAILED) {
    return std::unexpected(Status::IoError);
  }
  return std::make_unique<FileInput>(Bytes{static_cast<const uint8_t*>(p), size});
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

Result<Source> makeFileSource(const std::filesystem::path& path) {
  auto meta = mapFile(path / "meta");
  if (!meta) {
    return std::unexpected(meta.error());
  }
  auto index = mapFile(path / "index");
  if (!index) {
    return std::unexpected(index.error());
  }
  auto data = mapFile(path / "data");
  if (!data) {
    return std::unexpected(data.error());
  }
  return Source{std::move(*meta), std::move(*index), std::move(*data)};
}

std::optional<Bytes> getMappedBytes(const Input& input) {
  const auto* const file = dynamic_cast<const FileInput*>(&input);
  return file ? std::optional(file->contents()) : std::nullopt;
}

} // namespace tape::detail
