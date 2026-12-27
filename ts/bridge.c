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

// One recording. JavaScript reads the files and passes their contents.
typedef struct {
  tape_header header; // of meta
  tape_meta_reader* meta;
  tape_index_reader* index; // nullptr until meta is finished
  tape_chunk_cache* cache;
  size_t max_chunk_bytes;
  tape_stats stats; // result of read_stats
} reader;

API void close_reader(reader* const r) {
  tape_chunk_cache_close(r->cache);
  tape_index_reader_close(r->index);
  tape_meta_reader_close(r->meta);
  free(r);
}

API reader* open_reader(const size_t max_chunk_bytes, const size_t max_cache_bytes) {
  reader* const r = calloc(1, sizeof(*r));
  if (!r) {
    return nullptr;
  }
  r->max_chunk_bytes = max_chunk_bytes;
  if (tape_meta_reader_open(&r->meta) != TAPE_OK
      || tape_chunk_cache_open(max_cache_bytes, &r->cache) != TAPE_OK) {
    close_reader(r);
    return nullptr;
  }
  return r;
}

// Check that all three files belong to the same recording. Start with meta.
API int read_header(
    reader* const r,
    const tape_file_type type,
    const uint8_t* const bytes,
    const size_t size) {
  tape_header header;
  const tape_status status = tape_header_read((tape_bytes_view){bytes, size}, &header);
  if (status != TAPE_OK) {
    return status;
  }
  if (type == TAPE_FILE_META) {
    r->header = header;
  }
  return header.type == type && tape_header_match(r->header, header) ? TAPE_OK : TAPE_CORRUPTED;
}

API int push_meta(reader* const r, const uint8_t* const bytes, const size_t size) {
  return tape_meta_reader_push(r->meta, (tape_bytes_view){bytes, size});
}

API int finish_meta(reader* const r) {
  const tape_status status = tape_meta_reader_finish(r->meta);
  if (status != TAPE_OK) {
    return status;
  }
  return tape_index_reader_open(tape_meta_reader_topics(r->meta).size, &r->index);
}

API int push_index(reader* const r, const uint8_t* const bytes, const size_t size) {
  return tape_index_reader_push(r->index, (tape_bytes_view){bytes, size});
}

API int finish_index(reader* const r) { return tape_index_reader_finish(r->index); }

API const uint8_t* get_uuid(const reader* const r) { return r->header.uuid.bytes; }

EM_JS(
    void,
    add_type,
    (uint32_t id,
     const char* name,
     size_t name_size,
     const char* encoding,
     size_t encoding_size,
     const uint8_t* schema,
     size_t schema_size),
    {
      Module["addType"](
          id,
          HEAPU8.slice(name, name + name_size),
          HEAPU8.slice(encoding, encoding + encoding_size),
          HEAPU8.slice(schema, schema + schema_size));
    });

EM_JS(
    void,
    add_topic,
    (uint32_t id, const char* name, size_t name_size, uint32_t type_id, int compression),
    { Module["addTopic"](id, HEAPU8.slice(name, name + name_size), type_id, compression); });

// Pass all types and topics to JavaScript.
API void list_topics(const reader* const r) {
  const tape_type_view types = tape_meta_reader_types(r->meta);
  for (size_t i = 0; i < types.size; ++i) {
    const tape_type_descriptor* const t = &types.data[i];
    add_type(
        t->id,
        t->name.data,
        t->name.size,
        t->encoding.data,
        t->encoding.size,
        t->schema.data,
        t->schema.size);
  }
  const tape_topic_view topics = tape_meta_reader_topics(r->meta);
  for (size_t i = 0; i < topics.size; ++i) {
    const tape_topic_descriptor* const t = &topics.data[i];
    add_topic(t->id, t->name.data, t->name.size, t->type_id, t->compression);
  }
}

// tape.mts reads the result as five 64-bit numbers.
static_assert(sizeof(tape_stats) == 5 * sizeof(uint64_t));

// Return nullptr on failure. The result is valid until the next call.
API const tape_stats* read_stats(
    reader* const r,
    const tape_topic_id* const topics,
    const size_t count) {
  return tape_index_reader_stats(r->index, topics, count, &r->stats) == TAPE_OK ? &r->stats
                                                                                : nullptr;
}

// Growable bytes.
typedef struct {
  uint8_t* data;
  size_t size;
  size_t capacity;
} buffer;

// Return false if out of memory.
static bool add_bytes(buffer* const b, const void* const data, const size_t size) {
  if (size > b->capacity - b->size) {
    const size_t needed = b->size + size;
    const size_t doubled = 2 * b->capacity;
    const size_t capacity = needed > doubled ? needed : doubled;
    uint8_t* const p = realloc(b->data, capacity);
    if (!p) {
      return false;
    }
    b->data = p;
    b->capacity = capacity;
  }
  if (size) {
    memcpy(b->data + b->size, data, size);
  }
  b->size += size;
  return true;
}

// Message of a batch. tape.mts reads the fields by their offsets.
typedef struct {
  uint64_t publish_ts;
  uint64_t source_ts;
  uint32_t topic_id;
  uint32_t payload_offset; // in the payloads of the batch
  uint32_t payload_size;
  uint32_t reserved;
} batch_message;

static_assert(sizeof(batch_message) == 32);

// A batch ends after this number of bytes.
constexpr size_t BATCH_SIZE = 1 << 20;

// JavaScript takes messages in batches, because a call for each message is slow.
typedef struct {
  tape_query* cursor;
  tape_byte_range needed; // set by TAPE_NEED_CHUNK
  buffer messages;
  buffer payloads;
} query;

API void close_query(query* const q) {
  tape_query_close(q->cursor);
  free(q->messages.data);
  free(q->payloads.data);
  free(q);
}

API query* open_query(
    reader* const r,
    const tape_topic_id* const topics,
    const size_t count,
    const tape_timeline timeline,
    const uint64_t min,
    const uint64_t max,
    const bool include_previous) {
  query* const q = calloc(1, sizeof(*q));
  if (!q) {
    return nullptr;
  }
  const tape_query_options options = {
      .topics = topics,
      .topic_count = count,
      .timeline = timeline,
      .time = {min, max},
      .include_previous = include_previous,
      .max_chunk_bytes = r->max_chunk_bytes,
  };
  if (tape_query_open(r->meta, r->index, r->cache, &options, &q->cursor) != TAPE_OK) {
    close_query(q);
    return nullptr;
  }
  return q;
}

// Fill the next batch. Return TAPE_OK if it is full. TAPE_NEED_CHUNK and TAPE_EOF can also leave
// messages in the batch.
API int read_batch(query* const q) {
  q->messages.size = 0;
  q->payloads.size = 0;
  while (q->messages.size + q->payloads.size < BATCH_SIZE) {
    tape_message message;
    const tape_status status = tape_query_next(q->cursor, &message, &q->needed);
    if (status != TAPE_OK) {
      return status;
    }
    const batch_message m = {
        .publish_ts = message.publish_ts,
        .source_ts = message.source_ts,
        .topic_id = message.topic_id,
        .payload_offset = q->payloads.size,
        .payload_size = message.payload.size,
    };
    if (!add_bytes(&q->messages, &m, sizeof(m))
        || !add_bytes(&q->payloads, message.payload.data, message.payload.size)) {
      return TAPE_NO_MEMORY;
    }
  }
  return TAPE_OK;
}

API const uint8_t* get_messages(const query* const q) { return q->messages.data; }

API size_t get_messages_size(const query* const q) { return q->messages.size; }

API const uint8_t* get_payloads(const query* const q) { return q->payloads.data; }

API size_t get_payloads_size(const query* const q) { return q->payloads.size; }

API uint64_t get_needed_offset(const query* const q) { return q->needed.offset; }

API size_t get_needed_size(const query* const q) { return q->needed.size; }

API int add_chunk(query* const q, const uint8_t* const bytes, const size_t size) {
  return tape_query_add_chunk(q->cursor, (tape_bytes_view){bytes, size});
}
