#pragma once

#include <moppe/gfx/math.hh>

#include <cstdint>

namespace moppe::game {
  // A local, repeatable sequence for play and procedural decoration.
  // Each consumer keeps its own state, including across replay.
  constexpr std::uint32_t advance_lcg (std::uint32_t& state) noexcept {
    state = state * 1664525u + 1013904223u;
    return state;
  }

  constexpr proportion_t next_share (std::uint32_t& state) noexcept {
    // All 24 bits fit the float significand. The upper endpoint is open.
    return static_cast<float> (advance_lcg (state) >> 8) * (1.f / 16777216.f) *
           proportion[one];
  }
}
