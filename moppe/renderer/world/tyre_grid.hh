#pragma once

#include <moppe/render/ground_contact.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace moppe::nhal::world {
  // A tail on the solid-contact buffer. The tyres have no bearing on the
  // rock, root and water queries, so give them their own short cell spans.
  // Only allocate the rectangle occupied by this ride, in metre cells.
  inline std::vector<std::array<float, 4>>
  tyre_grid (std::span<const render::TyreMark> marks,
             plan_position_t eye,
             std::uint32_t base) {
    if (marks.empty ())
      return {};

    using TyreRow = std::array<float, 4>;
    constexpr int reach = 24;
    constexpr int side = 2 * reach;
    constexpr int per_cell = 6;
    constexpr auto index = [] (int x, int z) {
      return unsigned ((z + reach) * side + x + reach);
    };
    std::array<std::uint64_t, side * side> cells {};
    std::array<std::array<TyreRow, 3>, 64> strips;
    unsigned n = 0;
    int west = reach, east = -reach, south = reach, north = -reach;
    // The low bits are the newest impressions. Turning back over a mark
    // should cut the new tread even in a bin full of older strokes.
    for (auto it = marks.rbegin (); it != marks.rend () && n < strips.size ();
         ++it) {
      const auto a = it->from - eye;
      const auto b = it->to - eye;
      const auto len = length (b - a);
      const auto s = meters_value (it->station);
      const auto skid = it->skid.numerical_value_in (one);
      const auto valid = [] (render::RutSection r) {
        return r.depth > meters_t {} &&
               std::isfinite (meters_value (r.depth)) &&
               r.berm >= meters_t {} && r.berm <= r.depth;
      };
      if (!(len > meters_t {} && len <= 3.f * u::m) ||
          !(it->half_width > meters_t {} && it->half_width <= 1.f * u::m) ||
          !std::isfinite (s) || !std::isfinite (skid) || !valid (it->entry) ||
          !valid (it->exit))
        continue;
      // tyre-contact admits a clearance of one half-width beyond the
      // tyre face, right up to the outside toe of either berm.
      const auto pad = 2.f * it->half_width;
      const auto bounds = [pad] (meters_t p, meters_t q) {
        const auto cell = [] (meters_t d) {
          const auto x =
            std::clamp (meters_value (d), -1.f - reach, float (reach));
          return int (std::floor (x));
        };
        return std::pair { std::max (-reach, cell (std::min (p, q) - pad)),
                           std::min (reach - 1, cell (std::max (p, q) + pad)) };
      };
      const auto [x0, x1] = bounds (x_of (a), x_of (b));
      const auto [z0, z1] = bounds (z_of (a), z_of (b));
      if (x1 < x0 || z1 < z0)
        continue;
      west = std::min (west, x0);
      east = std::max (east, x1);
      south = std::min (south, z0);
      north = std::max (north, z1);
      const auto start = plan_value (a);
      const auto unit = plan_value (b - a) / meters_value (len);
      strips[n] = {
        TyreRow { start.x (), start.z (), unit.x (), unit.z () },
        TyreRow { meters_value (len), s, meters_value (it->half_width), skid },
        TyreRow { meters_value (it->entry.depth),
                  meters_value (it->entry.berm),
                  meters_value (it->exit.depth),
                  meters_value (it->exit.berm) }
      };
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x)
          cells[index (x, z)] |= std::uint64_t { 1 } << n;
      ++n;
    }
    if (!n)
      return {};

    const int nx = east - west + 1, nz = north - south + 1;
    std::vector<TyreRow> rows;
    rows.reserve (1 + nx * nz + 9 * n);
    rows.resize (1 + nx * nz);
    rows[0] = { float (west), float (south), float (nx), float (nz) };
    unsigned row = 1;
    for (int z = south; z <= north; ++z)
      for (int x = west; x <= east; ++x) {
        auto mask = cells[index (x, z)];
        const auto count = std::min (std::popcount (mask), per_cell);
        rows[row++] = { float (base + rows.size ()), float (count), 0, 0 };
        for (int i = 0; i < count; ++i, mask &= mask - 1) {
          for (const auto& data : strips[std::countr_zero (mask)])
            rows.push_back (data);
        }
      }
    return rows;
  }
}
