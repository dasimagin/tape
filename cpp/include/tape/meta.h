#pragma once

#include <tape/common.h>
#include <tape/core/meta.h>

#include <optional>
#include <string>
#include <vector>

namespace tape {

using TypeId = tape_type_id;

enum class Compression : uint16_t {
  None = TAPE_COMPRESSION_NONE,
  Lz4 = TAPE_COMPRESSION_LZ4,
  Zstd = TAPE_COMPRESSION_ZSTD,
};

struct TypeDescriptor {
  TypeId id;
  std::string name;
  std::string encoding = "raw";
  std::optional<std::vector<uint8_t>> schema = std::nullopt;
};

struct TopicDescriptor {
  TopicId id;
  std::string name;
  TypeId type_id;
  Compression compression = Compression::None;
};

} // namespace tape
