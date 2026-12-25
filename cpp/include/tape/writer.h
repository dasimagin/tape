#pragma once

#include <tape/io.h>
#include <tape/meta.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

namespace tape {

// Zero disables a limit, but chunk_bytes must be positive.
// A single message may exceed a limit.
struct WriterOptions {
  std::optional<Uuid> uuid = std::nullopt; // UUIDv7, generated if omitted
  size_t chunk_bytes = 1 << 20;
  size_t chunk_messages = 0;
  uint64_t chunk_duration_ns = 0; // publish timeline
};

class Writer {
public:
  Writer(Writer&&) noexcept;

  Writer& operator=(Writer&&) noexcept;

  ~Writer();

  [[nodiscard]] static Result<Writer> open(
      const std::filesystem::path& path,
      const WriterOptions& options = {});

  [[nodiscard]] static Result<Writer> open(Sink sink, const WriterOptions& options = {});

  [[nodiscard]] Result<TypeId> addType(
      const std::string_view name,
      const std::string_view encoding = "raw",
      const Bytes schema = {});

  [[nodiscard]] Result<TopicId> addTopic(
      const std::string_view name,
      const TypeId type,
      const Compression compression = Compression::None);

  [[nodiscard]] Result<void> write(
      const TopicId topic,
      const Bytes payload,
      const Timestamp publish_ts);

  [[nodiscard]] Result<void> write(
      const TopicId topic,
      const Bytes payload,
      const Timestamp publish_ts,
      const Timestamp source_ts);

  [[nodiscard]] Result<void> close();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  explicit Writer(std::unique_ptr<Impl> impl);
};

} // namespace tape
