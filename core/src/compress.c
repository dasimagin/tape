#include "core/src/compress.h"

#include <lz4.h>
#include <zstd.h>

#include <limits.h>

static tape_status compress_lz4(
    const tape_bytes_view bytes,
    tape_buffer* const buffer,
    tape_bytes_view* const out) {
  if (bytes.size > LZ4_MAX_INPUT_SIZE) {
    return TAPE_INVALID;
  }
  const int capacity = LZ4_compressBound((int)bytes.size);
  if (!tape_buffer_reserve(buffer, (size_t)capacity)) {
    return TAPE_NO_MEMORY;
  }
  // Cannot fail with this capacity.
  const int size =
      LZ4_compress_default((const char*)bytes.data, (char*)buffer->data, (int)bytes.size, capacity);
  buffer->size = (size_t)size;
  *out = (tape_bytes_view){buffer->data, buffer->size};
  return TAPE_OK;
}

static tape_status compress_zstd(
    const tape_bytes_view bytes,
    tape_buffer* const buffer,
    tape_bytes_view* const out) {
  const size_t capacity = ZSTD_compressBound(bytes.size);
  if (!tape_buffer_reserve(buffer, capacity)) {
    return TAPE_NO_MEMORY;
  }
  // With this capacity only the allocation inside zstd can fail.
  const size_t size = ZSTD_compress(buffer->data, capacity, bytes.data, bytes.size, 1);
  if (ZSTD_isError(size)) {
    return TAPE_NO_MEMORY;
  }
  buffer->size = size;
  *out = (tape_bytes_view){buffer->data, buffer->size};
  return TAPE_OK;
}

tape_status tape_compress(
    const tape_compression compression,
    const tape_bytes_view bytes,
    tape_buffer* const buffer,
    tape_bytes_view* const out) {
  switch (compression) {
    case TAPE_COMPRESSION_NONE:
      *out = bytes;
      return TAPE_OK;
    case TAPE_COMPRESSION_LZ4:
      return compress_lz4(bytes, buffer, out);
    case TAPE_COMPRESSION_ZSTD:
      return compress_zstd(bytes, buffer, out);
  }
  return TAPE_INVALID;
}

static tape_status uncompress_lz4(
    const tape_bytes_view bytes,
    const size_t size,
    tape_buffer* const buffer,
    tape_bytes_view* const out) {
  if (bytes.size > INT_MAX || size > INT_MAX) {
    return TAPE_CORRUPTED;
  }
  if (!tape_buffer_reserve(buffer, size)) {
    return TAPE_NO_MEMORY;
  }
  const int written =
      LZ4_decompress_safe((const char*)bytes.data, (char*)buffer->data, (int)bytes.size, (int)size);
  if (written != (int)size) {
    return TAPE_CORRUPTED;
  }
  buffer->size = size;
  *out = (tape_bytes_view){buffer->data, buffer->size};
  return TAPE_OK;
}

static tape_status uncompress_zstd(
    const tape_bytes_view bytes,
    const size_t size,
    tape_buffer* const buffer,
    tape_bytes_view* const out) {
  if (!tape_buffer_reserve(buffer, size)) {
    return TAPE_NO_MEMORY;
  }
  const size_t written = ZSTD_decompress(buffer->data, size, bytes.data, bytes.size);
  if (ZSTD_isError(written) || written != size) {
    return TAPE_CORRUPTED;
  }
  buffer->size = size;
  *out = (tape_bytes_view){buffer->data, buffer->size};
  return TAPE_OK;
}

tape_status tape_uncompress(
    const tape_compression compression,
    const tape_bytes_view bytes,
    const size_t size,
    tape_buffer* const buffer,
    tape_bytes_view* const out) {
  switch (compression) {
    case TAPE_COMPRESSION_NONE:
      *out = bytes;
      return bytes.size == size ? TAPE_OK : TAPE_CORRUPTED;
    case TAPE_COMPRESSION_LZ4:
      return uncompress_lz4(bytes, size, buffer, out);
    case TAPE_COMPRESSION_ZSTD:
      return uncompress_zstd(bytes, size, buffer, out);
  }
  return TAPE_CORRUPTED;
}
