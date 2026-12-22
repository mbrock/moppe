#pragma once

#include <moppe/render/shrub_window.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace moppe::nhal::world {
  // The fragment stage already uses all eight WebGPU storage bindings.
  // Keep the two GPU producers in disjoint ranges of one frame-local
  // index. Chips are many-to-one, shrubs have one writer per planting
  // cell. Word 4 counts overflow. Words 5..7 describe the shrub window.
  struct ScatterGrid {
    static constexpr std::uint32_t chip_limit = 4096;
    static constexpr std::uint32_t side = 40;
    static constexpr std::uint32_t slots = 16;
    static constexpr std::uint32_t offset = 3 * chip_limit;
    static constexpr std::uint32_t header = 8;
    static constexpr std::uint32_t cells = side * side;
    static constexpr std::array<std::uint32_t, 4> layout {
      side, slots, offset, header
    };

    static constexpr std::uint32_t roots = header + cells;
    static constexpr std::uint32_t width = 80;
    static constexpr std::uint32_t words = roots + 2 * width * width;
    static constexpr auto pitch = render::ShrubWindow::pitch;
    // The four sites around the nearest vertex must be in range at
    // 24 m. Each signed millimetre offset fits in a biased half word.
    static_assert ((width / 2 - 2) * pitch > 24.f * u::m);
    static_assert ((width / 2 + 1) * pitch < 32.f * u::m);

    static constexpr auto size (bool enabled, bool shrubs) {
      return enabled ? (shrubs ? words : roots) : header;
    }

    // Initialise the upload slice directly. Even the full 80 x 80
    // window never needs a second copy on the host stack.
    static void reset (std::span<std::uint32_t> data,
                       bool enabled,
                       bool shrubs) {
      std::ranges::fill (data, 0u);
      if (enabled) {
        std::ranges::copy (layout, data.begin ());
        if (shrubs) {
          data[5] = width;
          data[6] = roots;
          data[7] = std::uint32_t (pitch.numerical_value_in (u::mm) + .5f);
        }
      }
    }
  };
}
