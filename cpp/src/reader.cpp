#include <tape/reader.h>

#include "cpp/src/io.h"
#include <tape/core/reader.h>

#include <cstring>
#include <utility>

namespace tape {

struct Reader::Impl {
  detail::Mapping meta;
  detail::Mapping index;
  detail::Mapping data;
  tape_reader* reader = nullptr;

  ~Impl() { tape_reader_close(reader); }
};

struct Query::Impl {
  Reader reader;
  tape_query* cursor = nullptr;

  explicit Impl(const Reader& reader) : reader(reader) {}
  ~Impl() { tape_query_close(cursor); }
};

Query::Query(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Query::Query(Query&&) noexcept = default;
Query& Query::operator=(Query&&) noexcept = default;
Query::~Query() = default;

Result<std::optional<Message>> Query::next() {
  tape_message msg;
  const auto status = tape_query_next(impl_->cursor, &msg);
  if (status == TAPE_EOF) {
    return std::nullopt;
  }
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return Message{msg.topic_id, msg.publish_ts, msg.source_ts, {msg.payload.data, msg.payload.size}};
}

Reader::Reader(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

static tape_input input(detail::Mapping& mapping) {
  return {
      &mapping,
      [](void* const context, const uint64_t offset, uint8_t* const data, const size_t size) -> tape_ssize {
        const auto bytes = static_cast<const detail::Mapping*>(context)->bytes;
        std::memcpy(data, bytes.data + offset, size);
        return static_cast<tape_ssize>(size);
      },
      mapping.bytes.size,
  };
}

Result<Reader> Reader::open(const std::filesystem::path& path, const size_t max_body_size) {
  auto s = std::make_shared<Impl>();
  if (const auto result = s->index.open(path / "index"); !result) {
    return std::unexpected(result.error());
  }
  if (const auto result = s->meta.open(path / "meta"); !result) {
    return std::unexpected(result.error());
  }
  if (const auto result = s->data.open(path / "data"); !result) {
    return std::unexpected(result.error());
  }
  const tape_source source{input(s->meta), input(s->index), input(s->data)};
  const tape_reader_options options{max_body_size};
  const auto status = tape_reader_open(&source, &options, &s->reader);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return Reader(std::move(s));
}

Uuid Reader::uuid() const { return tape_reader_uuid(impl_->reader); }

std::vector<TopicDescriptor> Reader::topics() const {
  const auto view = tape_reader_topics(impl_->reader);
  std::vector<TopicDescriptor> topics;
  topics.reserve(view.size);
  for (const auto& topic : std::span(view.data, view.size)) {
    topics.push_back(
        {
            .id = topic.id,
            .name = {topic.name.data, topic.name.size},
            .type_id = topic.type_id,
            .compression = static_cast<Compression>(topic.compression),
        });
  }
  return topics;
}

std::vector<TypeDescriptor> Reader::types() const {
  const auto view = tape_reader_types(impl_->reader);
  std::vector<TypeDescriptor> types;
  types.reserve(view.size);
  for (const auto& type : std::span(view.data, view.size)) {
    types.push_back(
        {
            .id = type.id,
            .name = {type.name.data, type.name.size},
            .encoding = {type.encoding.data, type.encoding.size},
            .schema = std::nullopt,
        });
    if (type.schema.size) {
      const Bytes schema{type.schema.data, type.schema.size};
      types.back().schema.emplace(schema.begin(), schema.end());
    }
  }
  return types;
}

Result<Query> Reader::query(const QueryOptions options) const {
  const TopicId empty = 0;
  const auto topics = options.topics.value_or(std::span<const TopicId>{});
  const auto* const ids = options.topics && topics.empty() ? &empty : topics.data();
  auto query = std::make_unique<Query::Impl>(*this);
  const auto status = tape_reader_query(
      impl_->reader,
      ids,
      topics.size(),
      static_cast<tape_timeline>(options.timeline),
      options.time,
      &query->cursor);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return Query(std::move(query));
}

} // namespace tape
