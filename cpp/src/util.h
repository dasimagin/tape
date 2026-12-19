#pragma once

#include <tape/common.h>

#include <string_view>

namespace tape::detail {

[[nodiscard]] inline Result<void> check(const tape_status status) {
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return {};
}

[[nodiscard]] inline tape_string_view view(const std::string_view s) {
  return {s.data(), s.size()};
}

} // namespace tape::detail
