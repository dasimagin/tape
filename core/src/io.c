#include "core/src/io.h"

bool tape_loop_write(const tape_output output, const void* const data, size_t size) {
  const uint8_t* p = data;
  while (size) {
    const tape_ssize n = output.write(output.context, p, size);
    if (n <= 0 || (uint64_t)n > size) {
      return false;
    }
    p += n;
    size -= (size_t)n;
  }
  return true;
}
