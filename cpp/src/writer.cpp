#include <tape/writer.h>

#include "cpp/src/io.h"
#include "cpp/src/util.h"
#include <tape/core/writer.h>

#include <utility>

namespace tape {
namespace {

tape_output makeOutputStream(Output* const stream) {
  return {
      stream,
      [](void* const ctx, const uint8_t* const data, const size_t size) -> tape_ssize {
        auto* const output = static_cast<Output*>(ctx);
        const auto result = output->write({data, size});
        return result ? static_cast<tape_ssize>(size) : -1;
      },
  };
}

bool isValid(const WriterOptions& options) {
  uint64_t ms; // only UUIDv7 has a timestamp
  return options.chunk_bytes
      && (!options.uuid || tape_uuid_timestamp_ms(*options.uuid, &ms) == TAPE_OK);
}

} // namespace

struct Writer::Impl {
  Sink sink;
  tape_writer* writer = nullptr;

  Result<void> close() {
    if (!writer) {
      return {};
    }
    const auto streams = std::move(sink);
    auto result = detail::check(tape_writer_close(std::exchange(writer, nullptr)));
    for (auto* const stream : {streams.data.get(), streams.meta.get(), streams.index.get()}) {
      if (!result) {
        break;
      }
      result = stream->close();
    }
    return result;
  }

  ~Impl() { (void)close(); }
};

Writer::Writer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Writer::Writer(Writer&&) noexcept = default;
Writer& Writer::operator=(Writer&&) noexcept = default;
Writer::~Writer() = default;

Result<Writer> Writer::open(const std::filesystem::path& path, const WriterOptions& options) {
  if (!isValid(options)) {
    return std::unexpected(Status::Invalid);
  }
  auto sink = detail::makeFileSink(path);
  if (!sink) {
    return std::unexpected(sink.error());
  }
  return open(std::move(*sink), options);
}

Result<Writer> Writer::open(Sink sink, const WriterOptions& options) {
  if (!sink.meta || !sink.index || !sink.data || !isValid(options)) {
    return std::unexpected(Status::Invalid);
  }
  Uuid uuid;
  if (options.uuid) {
    uuid = *options.uuid;
  } else if (const auto result = detail::check(tape_uuid_generate(&uuid)); !result) {
    return std::unexpected(result.error());
  }
  auto impl = std::make_unique<Impl>();
  impl->sink = std::move(sink);
  const tape_sink output{
      makeOutputStream(impl->sink.meta.get()),
      makeOutputStream(impl->sink.index.get()),
      makeOutputStream(impl->sink.data.get()),
  };
  const tape_writer_options core_options{
      .chunk_bytes = options.chunk_bytes,
      .chunk_messages = options.chunk_messages,
      .chunk_duration_ns = options.chunk_duration_ns,
  };
  const auto status = tape_writer_open(uuid, &output, &core_options, &impl->writer);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return Writer(std::move(impl));
}

Result<TypeId> Writer::addType(
    const std::string_view name,
    const std::string_view encoding,
    const Bytes schema) {
  TypeId id;
  const auto status = tape_writer_add_type(
      impl_->writer,
      detail::view(name),
      detail::view(encoding),
      {schema.data(), schema.size()},
      &id);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return id;
}

Result<TopicId> Writer::addTopic(
    const std::string_view name,
    const TypeId type,
    const Compression compression) {
  TopicId id;
  const auto status = tape_writer_add_topic(
      impl_->writer,
      detail::view(name),
      type,
      static_cast<tape_compression>(compression),
      &id);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return id;
}

Result<void> Writer::write(const TopicId topic, const Bytes payload, const Timestamp publish_ts) {
  return write(topic, payload, publish_ts, publish_ts);
}

Result<void> Writer::write(
    const TopicId topic,
    const Bytes payload,
    const Timestamp publish_ts,
    const Timestamp source_ts) {
  const tape_message message{topic, publish_ts, source_ts, {payload.data(), payload.size()}};
  return detail::check(tape_writer_write(impl_->writer, &message));
}

Result<void> Writer::close() { return impl_->close(); }

} // namespace tape
