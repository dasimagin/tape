#pragma once

#include <tape/io.h>

#include <filesystem>

namespace tape::detail {

[[nodiscard]] Result<Sink> makeFileSink(const std::filesystem::path& path);

[[nodiscard]] Result<Source> makeFileSource(const std::filesystem::path& path);

} // namespace tape::detail
