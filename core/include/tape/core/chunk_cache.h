#pragma once

#include <tape/core/common.h>

// Uncompressed chunks shared by the queries of one recording.
typedef struct tape_chunk_cache tape_chunk_cache;

#ifdef __cplusplus
extern "C" {
#endif

// Chunks in use by open queries stay in memory even above max_bytes.
[[nodiscard]] tape_status tape_chunk_cache_open(
    const size_t max_bytes,
    tape_chunk_cache** const out);

// Close the queries first.
void tape_chunk_cache_close(tape_chunk_cache* const cache);

#ifdef __cplusplus
}
#endif
