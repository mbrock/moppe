#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace moppe::render {
  using RgbaMipChain = std::vector<std::vector<std::uint8_t>>;

  // Smaller RGBA8 levels in descending order, excluding the source image.
  RgbaMipChain build_rgba_mips (std::uint32_t width,
                                std::uint32_t height,
                                std::span<const std::uint8_t> pixels,
                                bool srgb);
}
