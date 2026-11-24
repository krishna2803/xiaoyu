// line and column of something in the source, both start at 1

#pragma once

#include <cstdint>

namespace xiaoyu {

// where something is in the source
struct SourceLocation {
  std::uint32_t line = 1;
  std::uint32_t column = 1;
};

} // namespace xiaoyu
