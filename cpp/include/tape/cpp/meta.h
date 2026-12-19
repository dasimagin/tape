#pragma once

#include <tape/meta.h>

#include <string_view>

namespace tape {

namespace detail {

inline tape_string_view view(std::string_view s) {
  return {s.data(), s.size()};
}

} // namespace detail

} // namespace tape
