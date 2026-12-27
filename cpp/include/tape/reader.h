#pragma once

#include <tape/common.h>
#include <tape/io.h>
#include <tape/meta.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace tape {

struct ReaderOptions {
  size_t max_chunk_bytes = 256 << 20;
  size_t max_cache_bytes = 256 << 20; // zero keeps only chunks in use
};

// Ranges are zero if there are no messages.
struct TopicStat {
  TimeRange publish;
  TimeRange source;
  uint64_t message_count;
};

class TopicStats {
public:
  // All topics together.
  [[nodiscard]] const TopicStat& total() const;

  // Empty if there is no such topic.
  [[nodiscard]] std::optional<TopicStat> topic(const TopicId id) const;

private:
  friend class Reader;
  TopicStat total_{};
  std::vector<TopicStat> topics_; // indexed by topic ID
};

struct QueryOptions {
  std::span<const TopicId> topics = {}; // empty selects all
  Timeline timeline = Timeline::Publish;
  TimeRange time = {0, UINT64_MAX};
  bool include_previous = false; // add the last message before time.min from each topic
};

class Query {
public:
  Query(Query&&) noexcept;
  Query& operator=(Query&&) noexcept;
  ~Query();

  // A message borrows its payload until the next call or query destruction.
  [[nodiscard]] Result<std::optional<Message>> next();

private:
  friend class Reader;
  struct Impl;
  std::unique_ptr<Impl> impl_;
  explicit Query(std::unique_ptr<Impl> impl);
};

// Use a reader and its queries from one thread at a time.
class Reader {
public:
  [[nodiscard]] static Result<Reader> open(
      const std::filesystem::path& path,
      const ReaderOptions& options = {});

  [[nodiscard]] static Result<Reader> open(Source source, const ReaderOptions& options = {});

  [[nodiscard]] Uuid uuid() const;

  [[nodiscard]] std::vector<TopicDescriptor> topics() const;

  [[nodiscard]] std::vector<TypeDescriptor> types() const;

  // The reference is valid while the reader is alive.
  [[nodiscard]] const TopicStats& stats() const;

  [[nodiscard]] Result<Query> query(const QueryOptions& options = {});

private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
  explicit Reader(std::shared_ptr<Impl> impl);
};

} // namespace tape
