#pragma once

#include <tape/common.h>

#include <memory>
#include <span>

namespace tape {

class Input {
public:
  virtual ~Input() = default;
  // Short reads are allowed. Zero means EOF.
  [[nodiscard]] virtual Result<size_t> read(
      const uint64_t offset,
      const std::span<uint8_t> buffer) = 0;
  [[nodiscard]] virtual uint64_t size() const = 0;
};

struct Source {
  std::unique_ptr<Input> meta;
  std::unique_ptr<Input> index;
  std::unique_ptr<Input> data;
};

class Output {
public:
  virtual ~Output() = default;
  [[nodiscard]] virtual Result<void> write(const Bytes bytes) = 0;
  [[nodiscard]] virtual Result<void> flush() = 0;
  [[nodiscard]] virtual Result<void> close() = 0;
};

struct Sink {
  std::unique_ptr<Output> meta;
  std::unique_ptr<Output> index;
  std::unique_ptr<Output> data;
};

} // namespace tape
