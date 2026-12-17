#pragma once

#include <tape/metadata.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_reader tape_reader;

// Keep the input buffers immutable and alive until reader_close.
[[nodiscard]] tape_status tape_reader_open(tape_bytes meta, tape_bytes index,
                                           tape_bytes data,
                                           size_t max_body_size,
                                           tape_reader **out);
const tape_meta *tape_reader_meta(const tape_reader *reader);
bool tape_reader_finished(const tape_reader *reader);
void tape_reader_close(tape_reader *reader);

#ifdef __cplusplus
}
#endif
