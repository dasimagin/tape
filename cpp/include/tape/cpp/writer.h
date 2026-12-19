#pragma once

#include <tape/cpp/io.h>
#include <tape/cpp/meta.h>
#include <tape/writer.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace tape {

class Writer {
  struct State {
    std::FILE *meta = nullptr, *index = nullptr, *data = nullptr;
    tape_writer *writer = nullptr;

    tape_status close() {
      auto status = writer ? tape_writer_close(writer) : TAPE_OK;
      writer = nullptr;
      for (auto file : {meta, index, data}) {
        if (file && std::fclose(file) && status == TAPE_OK) {
          status = TAPE_IO_ERROR;
        }
      }
      meta = index = data = nullptr;
      return status;
    }

    ~State() { close(); }
  };

  std::unique_ptr<State> state;
  explicit Writer(std::unique_ptr<State> s) : state(std::move(s)) {}

public:
  [[nodiscard]] static Result<Writer>
  create(const std::filesystem::path &path,
         tape_writer_options options = {{1 << 20, 0, 0}, {0, 256, 0}}) {
    if (!options.chunk.bytes) {
      return std::unexpected(TAPE_INVALID);
    }
    tape_uuid uuid;
    auto status = tape_uuid_generate(&uuid);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    std::error_code ec;
    if (!std::filesystem::create_directory(path, ec)) {
      return std::unexpected(ec ? TAPE_IO_ERROR : TAPE_ALREADY_EXISTS);
    }
    auto s = std::make_unique<State>();
    s->meta = std::fopen((path / "meta").c_str(), "wbx");
    s->index = std::fopen((path / "index").c_str(), "wbx");
    s->data = std::fopen((path / "data").c_str(), "wbx");
    if (!s->meta || !s->index || !s->data) {
      return std::unexpected(TAPE_IO_ERROR);
    }
    status =
        tape_writer_open(uuid, detail::sink(s->meta), detail::sink(s->index),
                         detail::sink(s->data), options, &s->writer);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return Writer(std::move(s));
  }

  [[nodiscard]] Result<tape_type_id> add_type(std::string_view name,
                                              std::string_view encoding = "raw",
                                              Bytes schema = {}) {
    tape_type_id id;
    auto status = tape_writer_add_type(state->writer, detail::view(name),
                                       detail::view(encoding),
                                       {schema.data(), schema.size()}, &id);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return id;
  }

  [[nodiscard]] Result<tape_topic_id>
  add_topic(std::string_view name, tape_type_id type,
            tape_compression compression = TAPE_COMPRESSION_NONE) {
    tape_topic_id id;
    auto status = tape_writer_add_topic(state->writer, detail::view(name), type,
                                        compression, &id);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return id;
  }

  [[nodiscard]] Result<void> write(tape_topic_id topic, Bytes payload,
                                   uint64_t publish_ts,
                                   std::optional<uint64_t> source_ts = {}) {
    return detail::check(tape_writer_write(state->writer, topic,
                                           {publish_ts,
                                            source_ts.value_or(publish_ts),
                                            {payload.data(), payload.size()}}));
  }

  [[nodiscard]] Result<void> flush() {
    return detail::check(tape_writer_flush(state->writer));
  }

  [[nodiscard]] Result<void> close() { return detail::check(state->close()); }
};

} // namespace tape
