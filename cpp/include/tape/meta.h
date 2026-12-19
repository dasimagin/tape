#pragma once

#include <tape/core/meta.h>

#include <string_view>

namespace tape {

using TypeId = tape_type_id;
using TopicDescriptor = tape_topic_descriptor;
using TypeDescriptor = tape_type_descriptor;

enum class Compression : uint16_t {
  None = TAPE_COMPRESSION_NONE,
  Lz4 = TAPE_COMPRESSION_LZ4,
  Zstd = TAPE_COMPRESSION_ZSTD,
};

namespace detail {

inline tape_string_view view(std::string_view s) { return {s.data(), s.size()}; }

} // namespace detail

} // namespace tape
