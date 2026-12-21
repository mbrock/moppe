#pragma once

#include <moppe/gfx/math.hh>

namespace moppe::render {
  // The finest ground starts to flatten at 938 m in the riding world.
  // Let an outcrop settle into that transition. The streamer measures
  // tile centres, the shader measures each stone. Reserve a full tile
  // diagonal for their difference, plus a few frames to fill the rim.
  inline constexpr meters_t boulder_tile_pitch = 128.f * u::m;
  inline constexpr meters_t boulder_reach = 8 * boulder_tile_pitch;
  inline constexpr meters_t boulder_prefetch = 10 * boulder_tile_pitch;
  inline constexpr meters_t boulder_retire = 12 * boulder_tile_pitch;
  static_assert (boulder_prefetch - boulder_reach > 1.5f * boulder_tile_pitch);
}
