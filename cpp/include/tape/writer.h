#pragma once

#include <tape/core/writer.h>
#include <tape/io.h>
#include <tape/meta.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace tape {

using BlockLimits = tape_block_limits;
using WriterOptions = tape_writer_options;

class Writer {
  static constexpr WriterOptions defaults{{1 << 20, 0, 0}, {0, 256, 0}};

  struct State {
    Sink sink;
    tape_writer *writer = nullptr;

    Result<void> close() {
      if (!writer) {
        return {};
      }
      auto streams = std::move(sink);
      auto result = detail::check(tape_writer_close(std::exchange(writer, nullptr)));
      for (auto *const stream : {streams.data.get(), streams.meta.get(), streams.index.get()}) {
        if (!result) {
          break;
        }
        result = stream->close();
      }
      return result;
    }

    ~State() { (void)close(); }
  };

  std::unique_ptr<State> state;
  explicit Writer(std::unique_ptr<State> s) : state(std::move(s)) {}

public:
  [[nodiscard]] static Result<Writer> create(
      const std::filesystem::path &path,
      const WriterOptions options = defaults) {
    if (!options.chunk.bytes) {
      return std::unexpected(Status::Invalid);
    }
    auto sink = FileSink::create(path);
    if (!sink) {
      return std::unexpected(sink.error());
    }
    return create(std::move(*sink), options);
  }

  [[nodiscard]] static Result<Writer> create(Sink sink, const WriterOptions options = defaults) {
    if (!sink.meta || !sink.index || !sink.data || !options.chunk.bytes) {
      return std::unexpected(Status::Invalid);
    }
    Uuid uuid;
    if (const auto result = detail::check(tape_uuid_generate(&uuid)); !result) {
      return std::unexpected(result.error());
    }
    auto s = std::make_unique<State>();
    s->sink = std::move(sink);
    const tape_sink output{detail::output(s->sink.meta.get()),
                           detail::output(s->sink.index.get()),
                           detail::output(s->sink.data.get())};
    const auto status = tape_writer_open(uuid, output, options, &s->writer);
    if (status != TAPE_OK) {
      return std::unexpected(static_cast<Status>(status));
    }
    return Writer(std::move(s));
  }

  [[nodiscard]] Result<TypeId> addType(
      std::string_view name,
      std::string_view encoding = "raw",
      Bytes schema = {}) {
    TypeId id;
    auto status = tape_writer_add_type(
        state->writer,
        detail::view(name),
        detail::view(encoding),
        {schema.data(), schema.size()},
        &id);
    if (status != TAPE_OK) {
      return std::unexpected(static_cast<Status>(status));
    }
    return id;
  }

  [[nodiscard]] Result<TopicId> addTopic(
      std::string_view name,
      TypeId type,
      Compression compression = Compression::None) {
    TopicId id;
    auto status = tape_writer_add_topic(
        state->writer,
        detail::view(name),
        type,
        static_cast<tape_compression>(compression),
        &id);
    if (status != TAPE_OK) {
      return std::unexpected(static_cast<Status>(status));
    }
    return id;
  }

  [[nodiscard]] Result<void> write(
      TopicId topic,
      Bytes payload,
      Timestamp publish_ts,
      std::optional<Timestamp> source_ts = {}) {
    return detail::check(tape_writer_write(
        state->writer,
        topic,
        {publish_ts, source_ts.value_or(publish_ts), {payload.data(), payload.size()}}));
  }

  [[nodiscard]] Result<void> flush() { return detail::check(tape_writer_flush(state->writer)); }

  [[nodiscard]] Result<void> close() { return state->close(); }
};

} // namespace tape
