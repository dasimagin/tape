#if (defined(__linux__) || defined(__EMSCRIPTEN__)) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <tape/core/uuid.h>

#include <time.h>

#ifdef _WIN32
#include <windows.h>
// BCrypt declarations depend on Windows types.
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <sys/random.h>
#else
#include <unistd.h>
#endif

bool tape_uuid_is_valid(const tape_uuid uuid) {
  return (uuid.bytes[6] & 0xf0) == 0x70 && (uuid.bytes[8] & 0xc0) == 0x80;
}

tape_status tape_uuid_timestamp_ms(const tape_uuid uuid, uint64_t* const out) {
  if (!out || !tape_uuid_is_valid(uuid)) {
    return TAPE_INVALID;
  }
  uint64_t ms = 0;
  for (size_t i = 0; i < 6; ++i) {
    ms = (ms << 8) | uuid.bytes[i];
  }
  *out = ms;
  return TAPE_OK;
}

tape_status tape_uuid_generate(tape_uuid* const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  struct timespec now;
  if (timespec_get(&now, TIME_UTC) != TIME_UTC) {
    return TAPE_IO_ERROR;
  }
  constexpr uint64_t max_ms = (UINT64_C(1) << 48) - 1;
  if ((uint64_t)now.tv_sec > max_ms / 1000) {
    return TAPE_OVERFLOW;
  }
  uint64_t ms = (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
  if (ms > max_ms) {
    return TAPE_OVERFLOW;
  }

  tape_uuid id;
#ifdef _WIN32
  if (BCryptGenRandom(nullptr, id.bytes + 6, 10, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
    return TAPE_IO_ERROR;
  }
#else
  if (getentropy(id.bytes + 6, 10) != 0) {
    return TAPE_IO_ERROR;
  }
#endif
  for (size_t i = 6; i > 0; --i) {
    id.bytes[i - 1] = (uint8_t)ms;
    ms >>= 8;
  }
  id.bytes[6] = (id.bytes[6] & 0x0f) | 0x70;
  id.bytes[8] = (id.bytes[8] & 0x3f) | 0x80;
  *out = id;
  return TAPE_OK;
}
