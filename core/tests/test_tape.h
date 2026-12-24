#pragma once

#include <tape/core.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <format>
#include <fstream>
#include <string>
#include <vector>

NLOHMANN_JSON_SERIALIZE_ENUM(
    tape_compression,
    {
        {TAPE_COMPRESSION_NONE, "none"},
        {TAPE_COMPRESSION_LZ4, "lz4"},
        {TAPE_COMPRESSION_ZSTD, "zstd"},
    })

inline void to_json(nlohmann::json& json, const tape_uuid& uuid) {
  std::string hex;
  for (const uint8_t byte : uuid.bytes) {
    hex += std::format("{:02x}", byte);
  }
  json = hex;
}

inline void from_json(const nlohmann::json& json, tape_uuid& uuid) {
  const std::string hex = json.get<std::string>();
  for (size_t i = 0; i < sizeof(uuid.bytes); ++i) {
    uuid.bytes[i] = static_cast<uint8_t>(std::stoi(hex.substr(2 * i, 2), nullptr, 16));
  }
}

namespace tape::core::tests {

struct TestType {
  std::string name;
  std::string encoding;
  std::string schema;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TestType, name, encoding, schema)

struct TestTopic {
  std::string name;
  std::string type;
  tape_compression compression;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TestTopic, name, type, compression)

struct TestMessage {
  std::string topic;
  uint64_t publish_ts;
  uint64_t source_ts;
  std::string payload;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TestMessage, topic, publish_ts, source_ts, payload)

struct TestTape {
  tape_uuid uuid;
  std::vector<TestType> types;
  std::vector<TestTopic> topics;
  std::vector<TestMessage> messages;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TestTape, uuid, types, topics, messages)

inline TestTape loadTestTape(const std::string& name) {
  std::ifstream file("data/tests/" + name + "/tape.json");
  return nlohmann::json::parse(file).get<TestTape>();
}

} // namespace tape::core::tests
