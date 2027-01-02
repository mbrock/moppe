#pragma once

#include <moppe/shared/sand_play.hh>

#include <utility>

namespace moppe::game::sand::detail {
  // Centres of equal-area sand columns, reaching to the inside of the rim.
  constexpr auto m = u::m;
  constexpr int columns = 66, rows = 58;
  constexpr auto cell = .03f * m;
  constexpr auto half_x = columns * cell / 2;
  constexpr auto half_z = rows * cell / 2;
  constexpr auto datum = .14f * m;
  constexpr auto base = .039f * m;
  constexpr auto opening = .099f * m;
  constexpr auto rim = .186f * m;
  constexpr auto bowl = .098f * m;
  constexpr auto grip_end = .366f * m;
  constexpr auto litre = .001f * m * m * m;
  constexpr auto scoop = .82f * litre;
  constexpr auto capacity = 3.72f * litre;

  inline std::size_t index (int i, int j) {
    return static_cast<std::size_t> (j * columns + i);
  }

  inline plan_position_t location (int i, int j) {
    return plan_position (cell * (i + .5f) - half_x, cell * (j + .5f) - half_z);
  }

  // A fixed pattern on each tool and on the sand, even after a checkpoint.
  inline proportion_t speck (std::uint32_t n) {
    n ^= n >> 16;
    n *= 0x7feb352dU;
    n ^= n >> 15;
    n *= 0x846ca68bU;
    n ^= n >> 16;
    return ((n & 0xFFFFU) / 65535.f) * proportion[one];
  }

  const std::vector<meters_t>& surface (const SandPlay&);
  void fleck (render::DrawList&, displacement_t, meters_t, int seed);
  meters_t level (const SandPlay&, plan_position_t);
  void rest_tools (SandUtensil&, SandUtensil&, const SandPlay&);
  SandTool hover (const SandPlay&);
  bool over_pail (const SandPlay&);
  std::pair<points_t, points_t>
  project (plan_position_t at, meters_t y, points_t width, points_t height);
}
