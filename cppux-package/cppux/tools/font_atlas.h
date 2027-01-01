#pragma once
#include <cstdint>
#include <stdexcept>
namespace cppux::tools {
inline uint32_t atlas_height(uint32_t y, uint32_t h) {
  // Include the trailing padding row in the same limit as the reader.
  if (uint64_t(y) + h + 1 > 8192)
    throw std::runtime_error("atlas too large; reduce charset/size");
  return y + h + 1;
}
} // namespace cppux::tools
