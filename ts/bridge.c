#include <emscripten.h>
#include <stdlib.h>
#include <string.h>

#include <tape/core.h>

#define API EMSCRIPTEN_KEEPALIVE

// JavaScript copies each view before returning to C.
EM_JS(void, emit, (int file, const uint8_t* p, size_t size), {
  Module["emit"](file, HEAPU8.slice(p, p + size));
});

static tape_ssize append(void* const ctx, const uint8_t* const p, const size_t size) {
  emit((int)(uintptr_t)ctx, p, size);
  return (tape_ssize)size;
}

API tape_writer* create(const size_t bytes, const size_t messages) {
  tape_uuid id;
  if (tape_uuid_generate(&id) != TAPE_OK) {
    return nullptr;
  }
  tape_writer* w;
  const tape_sink sink = {
      .meta = {(void*)0, append},
      .index = {(void*)1, append},
      .data = {(void*)2, append},
  };
  const tape_writer_options opts = {
      .chunk_bytes = bytes,
      .chunk_messages = messages,
  };
  return tape_writer_open(id, &sink, &opts, &w) == TAPE_OK ? w : nullptr;
}

API int64_t
add(tape_writer* const w,
    const char* const name,
    const char* const type,
    const char* const encoding,
    const uint16_t compression,
    const uint8_t* const schema,
    const size_t size) {
  tape_type_id type_id;
  tape_status status = tape_writer_add_type(
      w,
      (tape_string_view){type, strlen(type)},
      (tape_string_view){encoding, strlen(encoding)},
      (tape_bytes_view){schema, size},
      &type_id);
  if (status != TAPE_OK && status != TAPE_ALREADY_EXISTS) {
    return -(int64_t)status;
  }
  tape_topic_id id;
  status =
      tape_writer_add_topic(w, (tape_string_view){name, strlen(name)}, type_id, compression, &id);
  return status == TAPE_OK ? (int64_t)id : -(int64_t)status;
}

API int put(
    tape_writer* const w,
    const uint32_t id,
    const uint8_t* const p,
    const size_t n,
    const uint64_t pub,
    const uint64_t src) {
  return tape_writer_write(w, &(tape_message){id, pub, src, {p, n}});
}

EM_JS(
    void,
    topic,
    (uint32_t id,
     const char* name,
     size_t n,
     const char* type,
     size_t t,
     const char* enc,
     size_t e,
     int codec,
     const uint8_t* schema,
     size_t size),
    {
      Module["topic"](
          id,
          UTF8ToString(name, n),
          UTF8ToString(type, t),
          UTF8ToString(enc, e),
          codec,
          HEAPU8.slice(schema, schema + size));
    });

EM_ASYNC_JS(tape_ssize, read_bytes, (void* context, uint64_t offset, uint8_t* data, size_t size), {
  return BigInt(await Module["read"](context, offset, data, size));
});

API tape_reader* open_reader(
    const uint64_t meta_size,
    const uint64_t index_size,
    const uint64_t data_size,
    const size_t limit) {
  tape_reader* r;
  const tape_source source = {
      .meta = {(void*)0, read_bytes, meta_size},
      .index = {(void*)1, read_bytes, index_size},
      .data = {(void*)2, read_bytes, data_size},
  };
  const tape_reader_options options = {
      .max_chunk_bytes = limit,
      .max_cache_bytes = 256 << 20,
  };
  if (tape_reader_open(&source, &options, &r) != TAPE_OK) {
    return nullptr;
  }
  const tape_topic_view topics = tape_reader_topics(r);
  const tape_type_view types = tape_reader_types(r);
  for (size_t j = 0; j < topics.size; ++j) {
    const tape_topic_descriptor* const s = &topics.data[j];
    for (size_t k = 0; k < types.size; ++k) {
      const tape_type_descriptor* const t = &types.data[k];
      if (s->type_id != t->id) {
        continue;
      }
      topic(
          s->id,
          s->name.data,
          s->name.size,
          t->name.data,
          t->name.size,
          t->encoding.data,
          t->encoding.size,
          s->compression,
          t->schema.data,
          t->schema.size);
      break;
    }
  }
  return r;
}

API tape_query* query(
    tape_reader* const r,
    const uint32_t* const ids,
    const size_t count,
    const int timeline,
    const uint64_t start,
    const uint64_t end) {
  tape_query* q;
  const tape_query_options options = {
      .topics = ids,
      .topic_count = count,
      .timeline = timeline,
      .time = {start, end},
  };
  return tape_reader_query(r, &options, &q) == TAPE_OK ? q : nullptr;
}

EM_JS(bool, message, (uint32_t id, uint64_t pub, uint64_t src, const uint8_t* p, size_t size), {
  return Module["message"](id, pub, src, HEAPU8.slice(p, p + size));
});

EM_ASYNC_JS(bool, deliver, (void), { return await Module["deliver"](); });

API int read_query(tape_query* const q) {
  while (true) {
    tape_message m;
    const tape_status status = tape_query_next(q, &m);
    if (status != TAPE_OK) {
      return status == TAPE_EOF ? 0 : (int)status;
    }
    if (message(m.topic_id, m.publish_ts, m.source_ts, m.payload.data, m.payload.size)
        && !deliver()) {
      return 0;
    }
  }
}
