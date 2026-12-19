#pragma once

#include <tape/io.h>

#include <filesystem>

namespace tape::detail {

[[nodiscard]] Result<Sink> makeFileSink(const std::filesystem::path& path);

struct Mapping {
  tape_bytes_view bytes{};

  Mapping() = default;
  Mapping(const Mapping&) = delete;
  Mapping& operator=(const Mapping&) = delete;
  ~Mapping();

  [[nodiscard]] Result<void> open(const std::filesystem::path& path);
};

} // namespace tape::detail
