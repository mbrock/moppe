#pragma once

#include <array>
#include <bit>
#include <cstdint>

namespace moppe::spatial {
  // Eight immediate neighbours and eight knight moves in clockwise
  // order, starting at +X. The reverse of step k is (k + 8) % 16.
  inline constexpr std::array<std::array<int, 2>, 16> compass_steps { {
    { 1, 0 },
    { 2, 1 },
    { 1, 1 },
    { 1, 2 },
    { 0, 1 },
    { -1, 2 },
    { -1, 1 },
    { -2, 1 },
    { -1, 0 },
    { -2, -1 },
    { -1, -1 },
    { -1, -2 },
    { 0, -1 },
    { 1, -2 },
    { 1, -1 },
    { 2, -1 },
  } };

  // One bit per open destination around a cell. On a diagonal both
  // adjacent cardinal neighbours must be clear. A knight move passes
  // through the cells one bearing to each side. Never cut a corner.
  constexpr std::uint16_t clear_steps (std::uint16_t open) {
    constexpr std::uint16_t axes = 0x1111, diagonals = 0x4444, knights = 0xaaaa;
    return open &
           (axes | (diagonals & std::rotl (open, 2) & std::rotr (open, 2)) |
            (knights & std::rotl (open, 1) & std::rotr (open, 1)));
  }
}
