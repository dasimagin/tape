#pragma once

#include <tape/common.h>
#include <tape/meta.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace tape {

struct QueryOptions {
  std::optional<std::span<const TopicId>> topics = std::nullopt;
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

class Reader {
public:
  [[nodiscard]] static Result<Reader> open(
      const std::filesystem::path& path,
      const size_t max_body_size = 256 << 20);
  [[nodiscard]] bool finished() const;
  [[nodiscard]] Uuid uuid() const;

  [[nodiscard]] std::vector<TopicDescriptor> topics() const;

  [[nodiscard]] std::vector<TypeDescriptor> types() const;

  [[nodiscard]] Result<Query> query(const QueryOptions options = {}) const;

private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
  explicit Reader(std::shared_ptr<Impl> impl);
};

} // namespace tape
