#pragma once

#include <tape/core/writer.h>
#include <tape/io.h>
#include <tape/meta.h>

#include <filesystem>
#include <memory>
#include <string_view>

namespace tape {

using BlockLimits = tape_block_limits;
using WriterOptions = tape_writer_options;

inline constexpr WriterOptions default_writer_options{{1 << 20, 0, 0}, {0, 256, 0}};

class Writer {
public:
  Writer(Writer&&) noexcept;

  Writer& operator=(Writer&&) noexcept;

  ~Writer();

  [[nodiscard]] static Result<Writer> open(
      const std::filesystem::path& path,
      const WriterOptions& options = default_writer_options);

  [[nodiscard]] static Result<Writer> open(
      Sink sink,
      const WriterOptions& options = default_writer_options);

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

  [[nodiscard]] Result<void> flush();

  [[nodiscard]] Result<void> close();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  explicit Writer(std::unique_ptr<Impl> impl);
};

} // namespace tape
