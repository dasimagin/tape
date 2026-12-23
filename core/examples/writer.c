#include <tape/core.h>

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static tape_ssize write_bytes(void* const file, const uint8_t* const data, const size_t size) {
  const size_t written = fwrite(data, 1, size, file);
  return ferror(file) ? -1 : (tape_ssize)written;
}

static tape_status record_hello(const tape_sink* const sink) {
  tape_uuid uuid;
  tape_status status = tape_uuid_generate(&uuid);
  if (status != TAPE_OK) {
    return status;
  }

  tape_writer* writer;
  status = tape_writer_open(uuid, sink, nullptr, &writer);
  if (status != TAPE_OK) {
    return status;
  }

  tape_type_id type;
  status = tape_writer_add_type(
      writer,
      (tape_string_view){"text/plain", 10},
      (tape_string_view){"raw", 3},
      (tape_bytes_view){},
      &type);

  tape_topic_id topic;
  if (status == TAPE_OK) {
    status = tape_writer_add_topic(
        writer,
        (tape_string_view){"/hello", 6},
        type,
        TAPE_COMPRESSION_NONE,
        &topic);
  }
  if (status == TAPE_OK) {
    const uint8_t payload[] = "Hello world";
    const tape_message message = {
        .topic_id = topic,
        .publish_ts = 100,
        .source_ts = 95,
        .payload = {payload, sizeof payload - 1},
    };
    status = tape_writer_write(writer, &message);
  }

  const tape_status closed = tape_writer_close(writer);
  return status == TAPE_OK ? closed : status;
}

int main(const int argc, char** const argv) {
  if (argc != 2 || mkdir(argv[1], 0755) || chdir(argv[1])) {
    return 1;
  }

  FILE* const meta = fopen("meta", "wbx");
  FILE* const index = fopen("index", "wbx");
  FILE* const data = fopen("data", "wbx");
  const tape_sink sink = {
      .meta = {meta, write_bytes},
      .index = {index, write_bytes},
      .data = {data, write_bytes},
  };

  bool ok = meta && index && data && record_hello(&sink) == TAPE_OK;
  if (meta && fclose(meta)) {
    ok = false;
  }
  if (index && fclose(index)) {
    ok = false;
  }
  if (data && fclose(data)) {
    ok = false;
  }
  return ok ? 0 : 1;
}
