#pragma once

#include <tape/common.h>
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

struct QueryOptions {
  std::span<const TopicId> topics = {}; // empty selects all
  Timeline timeline = Timeline::Publish;
  TimeRange time = {0, UINT64_MAX};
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

  [[nodiscard]] Uuid uuid() const;

  [[nodiscard]] std::vector<TopicDescriptor> topics() const;

  [[nodiscard]] std::vector<TypeDescriptor> types() const;

  [[nodiscard]] Result<Query> query(const QueryOptions& options = {});

private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
  explicit Reader(std::shared_ptr<Impl> impl);
};

} // namespace tape
