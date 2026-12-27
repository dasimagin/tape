#include <tape/reader.h>

#include "cpp/src/io.h"
#include "cpp/src/util.h"
#include <tape/core/header.h>
#include <tape/core/query.h>

#include <algorithm>
#include <utility>

namespace tape {

struct Reader::Impl {
  Source source;
  Uuid uuid{};
  tape_meta_reader* meta = nullptr;
  tape_index_reader* index = nullptr;
  tape_chunk_cache* cache = nullptr;
  size_t max_chunk_bytes = 0;
  TopicStats stats;

  ~Impl() {
    tape_chunk_cache_close(cache);
    tape_index_reader_close(index);
    tape_meta_reader_close(meta);
  }

  Result<void> readHeaders();

  Result<void> readMeta();

  Result<void> readIndex();
};

struct Query::Impl {
  Reader reader;
  Input& data;
  std::vector<uint8_t> buffer; // chunk from an input that is not mapped
  tape_query* cursor = nullptr;

  Impl(const Reader& reader, Input& data) : reader(reader), data(data) {}
  ~Impl() { tape_query_close(cursor); }
};

// Get a part of the input. An input that is not mapped is read into the buffer.
static Result<tape_bytes_view> readPart(
    Input& input,
    const uint64_t offset,
    const size_t size,
    std::vector<uint8_t>& buffer) {
  if (offset > input.size() || size > input.size() - offset) {
    return std::unexpected(Status::Corrupted);
  }
  if (const auto mapped = detail::getMappedBytes(input)) {
    return tape_bytes_view{mapped->data() + offset, size};
  }
  buffer.resize(size);
  for (size_t done = 0; done < size;) {
    const auto count = input.read(offset + done, std::span(buffer).subspan(done));
    if (!count || *count > size - done) {
      return std::unexpected(Status::IoError);
    }
    if (!*count) {
      return std::unexpected(Status::Corrupted);
    }
    done += *count;
  }
  return tape_bytes_view{buffer.data(), size};
}

static Result<tape_header> readHeader(Input& input, const tape_file_type type) {
  std::vector<uint8_t> buffer;
  const auto bytes = readPart(input, 0, TAPE_HEADER_SIZE, buffer);
  if (!bytes) {
    return std::unexpected(bytes.error());
  }
  tape_header header;
  const auto status = tape_header_read(*bytes, &header);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  if (header.type != type) {
    return std::unexpected(Status::Corrupted);
  }
  return header;
}

// Call push with parts of the file after the header.
template <class Push> static Result<void> readContents(Input& input, const Push push) {
  constexpr uint64_t max_part_size = 1 << 20;
  std::vector<uint8_t> buffer;
  for (uint64_t offset = TAPE_HEADER_SIZE; offset < input.size();) {
    const auto size = static_cast<size_t>(std::min(max_part_size, input.size() - offset));
    const auto part = readPart(input, offset, size, buffer);
    if (!part) {
      return std::unexpected(part.error());
    }
    const auto result = detail::check(push(*part));
    if (!result) {
      return result;
    }
    offset += size;
  }
  return {};
}

Result<void> Reader::Impl::readHeaders() {
  const auto meta_header = readHeader(*source.meta, TAPE_FILE_META);
  if (!meta_header) {
    return std::unexpected(meta_header.error());
  }
  const auto index_header = readHeader(*source.index, TAPE_FILE_INDEX);
  if (!index_header) {
    return std::unexpected(index_header.error());
  }
  const auto data_header = readHeader(*source.data, TAPE_FILE_DATA);
  if (!data_header) {
    return std::unexpected(data_header.error());
  }
  if (!tape_header_match(*meta_header, *index_header)
      || !tape_header_match(*meta_header, *data_header)) {
    return std::unexpected(Status::Corrupted);
  }
  uuid = meta_header->uuid;
  return {};
}

Result<void> Reader::Impl::readMeta() {
  const auto opened = detail::check(tape_meta_reader_open(&meta));
  if (!opened) {
    return opened;
  }
  const auto result = readContents(*source.meta, [this](const tape_bytes_view part) {
    return tape_meta_reader_push(meta, part);
  });
  return result ? detail::check(tape_meta_reader_finish(meta)) : result;
}

Result<void> Reader::Impl::readIndex() {
  const auto topic_count = tape_meta_reader_topics(meta).size;
  const auto opened = detail::check(tape_index_reader_open(topic_count, &index));
  if (!opened) {
    return opened;
  }
  const auto result = readContents(*source.index, [this](const tape_bytes_view part) {
    return tape_index_reader_push(index, part);
  });
  return result ? detail::check(tape_index_reader_finish(index)) : result;
}

const TopicStat& TopicStats::total() const { return total_; }

std::optional<TopicStat> TopicStats::topic(const TopicId id) const {
  if (id >= topics_.size()) {
    return std::nullopt;
  }
  return topics_[id];
}

Query::Query(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Query::Query(Query&&) noexcept = default;
Query& Query::operator=(Query&&) noexcept = default;
Query::~Query() = default;

Result<std::optional<Message>> Query::next() {
  tape_message msg;
  tape_byte_range needed;
  auto status = tape_query_next(impl_->cursor, &msg, &needed);
  while (status == TAPE_NEED_CHUNK) {
    const auto chunk = readPart(impl_->data, needed.offset, needed.size, impl_->buffer);
    if (!chunk) {
      return std::unexpected(chunk.error());
    }
    status = tape_query_add_chunk(impl_->cursor, *chunk);
    if (status == TAPE_OK) {
      status = tape_query_next(impl_->cursor, &msg, &needed);
    }
  }
  if (status == TAPE_EOF) {
    return std::nullopt;
  }
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return Message{msg.topic_id, msg.publish_ts, msg.source_ts, {msg.payload.data, msg.payload.size}};
}

Reader::Reader(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

// An empty list selects all topics. Cannot fail because the topics exist.
static TopicStat getStat(
    const tape_index_reader* const index,
    const std::span<const TopicId> topics) {
  tape_stats stats{};
  (void)tape_index_reader_stats(index, topics.data(), topics.size(), &stats);
  return {stats.publish, stats.source, stats.message_count};
}

Result<Reader> Reader::open(const std::filesystem::path& path, const ReaderOptions& options) {
  auto source = detail::makeFileSource(path);
  if (!source) {
    return std::unexpected(source.error());
  }
  return open(std::move(*source), options);
}

Result<Reader> Reader::open(Source source, const ReaderOptions& options) {
  if (!source.meta || !source.index || !source.data) {
    return std::unexpected(Status::Invalid);
  }
  auto s = std::make_shared<Impl>();
  s->source = std::move(source);
  s->max_chunk_bytes = options.max_chunk_bytes;
  const auto result =
      s->readHeaders()
          .and_then([&] { return s->readMeta(); })
          .and_then([&] { return s->readIndex(); })
          .and_then([&] {
            return detail::check(tape_chunk_cache_open(options.max_cache_bytes, &s->cache));
          });
  if (!result) {
    return std::unexpected(result.error());
  }

  s->stats.total_ = getStat(s->index, {});
  const auto topics = tape_meta_reader_topics(s->meta);
  for (const auto& topic : std::span(topics.data, topics.size)) {
    s->stats.topics_.push_back(getStat(s->index, {&topic.id, 1}));
  }
  return Reader(std::move(s));
}

Uuid Reader::uuid() const { return impl_->uuid; }

std::vector<TopicDescriptor> Reader::topics() const {
  const auto view = tape_meta_reader_topics(impl_->meta);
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
  const auto view = tape_meta_reader_types(impl_->meta);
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

const TopicStats& Reader::stats() const { return impl_->stats; }

Result<Query> Reader::query(const QueryOptions& options) {
  auto query = std::make_unique<Query::Impl>(*this, *impl_->source.data);
  const tape_query_options core_options{
      options.topics.data(),
      options.topics.size(),
      static_cast<tape_timeline>(options.timeline),
      options.time,
      options.include_previous,
      impl_->max_chunk_bytes,
  };
  const auto status =
      tape_query_open(impl_->meta, impl_->index, impl_->cache, &core_options, &query->cursor);
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return Query(std::move(query));
}

} // namespace tape
