#pragma once

#include <tape/io.h>

#include <filesystem>
#include <optional>

namespace tape::detail {

[[nodiscard]] Result<Sink> makeFileSink(const std::filesystem::path& path);

[[nodiscard]] Result<Source> makeFileSource(const std::filesystem::path& path);

// Contents of an input from makeFileSource. Empty for other inputs.
[[nodiscard]] std::optional<Bytes> getMappedBytes(const Input& input);

} // namespace tape::detail
