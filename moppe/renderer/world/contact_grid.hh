#pragma once

#include <moppe/nhal/nhal.hh>
#include <moppe/render/renderer.hh>
#include <moppe/renderer/world/boulder_hull.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>

namespace moppe::nhal::world {
  // A local index into sections and sculpted stone. A tiny foot can be
  // narrower than a ground texel. Each cell sees every candidate within
  // 60 cm of its edges, including corners in adjacent cells.
  inline Transient contact_grid (auto& arena,
                                 const render::FrameParams& frame,
                                 std::span<const LocalStone> stones = {}) {
    using ContactLane = std::array<float, 4>;
    constexpr int side = 24;
    constexpr meters_t pitch = 2.f * u::m;
    constexpr meters_t band = .6f * u::m;
    const auto visit =
      [&] (const position_t& centre, meters_t extent, auto emit) {
        const auto delta =
          quantity_cast<isq::displacement> (centre - frame.camera_pos);
        const auto pad = extent + band;
        const auto tile = [&] (meters_t d) {
          return int (std::floor ((d / pitch).numerical_value_in (one))) +
                 side / 2;
        };
        const int x0 = std::max (0, tile (x_of (delta) - pad));
        const int x1 = std::min (side - 1, tile (x_of (delta) + pad));
        const int z0 = std::max (0, tile (z_of (delta) - pad));
        const int z1 = std::min (side - 1, tile (z_of (delta) + pad));
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x)
            emit (z * side + x, delta);
      };

    std::array<std::uint32_t, side * side> cursor {};
    std::uint32_t count = 0;
    std::uint32_t fields = 0;
    const auto reserve = [&] (int cell, displacement_t) {
      ++cursor[cell];
      ++count;
    };
    if (frame.contact_view != render::ContactView::off) {
      for (const auto& c : frame.contacts)
        visit (c.at, c.radius + c.half_length, reserve);
      for (const auto& s : stones)
        if (s.field && s.coverage > proportion_t {}) {
          visit (s.instance.centre, s.field->bound, reserve);
          fields += std::uint32_t (s.field->rows.size ());
        }
    }
    if (!count) {
      const auto empty = arena.allocate (sizeof (ContactLane));
      std::memset (empty.data, 0, sizeof (ContactLane));
      return empty;
    }

    // One write-only slice. Shared cube tables follow all the cell spans.
    std::uint32_t start = 1 + side * side;
    const auto slice =
      arena.allocate ((start + 2 * count + fields) * sizeof (ContactLane));
    const auto put = [&] (std::uint32_t i, const ContactLane& value) {
      auto* out = static_cast<std::byte*> (slice.data);
      std::memcpy (
        out + sizeof (ContactLane) * i, &value, sizeof (ContactLane));
    };
    put (0,
         { float (frame.contact_view),
           float (side),
           1.f / meters_value (pitch),
           meters_value (band) });
    for (unsigned i = 0; i < cursor.size (); ++i) {
      const auto n = cursor[i];
      put (1 + i, { float (start), float (n), 0, 0 });
      cursor[i] = start;
      start += 2 * n;
    }
    for (const auto& c : frame.contacts)
      visit (
        c.at, c.radius + c.half_length, [&] (int cell, displacement_t delta) {
          const auto d = displacement_value (delta);
          const auto a = direction_value (c.along);
          put (cursor[cell]++,
               { d[0], d[2], meters_value (c.radius), float (c.kind) });
          put (cursor[cell]++,
               { a[0], a[2], meters_value (c.half_length), d[1] });
        });
    for (const auto& s : stones) {
      if (!s.field || s.coverage <= proportion_t {})
        continue;
      const auto& f = *s.field;
      // Kind 4 selects a sculpted volume. Keep its absolute
      // lane index, resolution, coverage and vertical offset in row two.
      visit (s.instance.centre, f.bound, [&] (int cell, displacement_t delta) {
        const auto d = displacement_value (delta);
        put (cursor[cell]++, { d[0], d[2], meters_value (f.bound), 4.f });
        put (cursor[cell]++,
             { float (start),
               float (f.side),
               s.coverage.numerical_value_in (one),
               d[1] });
      });
      static_assert (sizeof (BoulderField::Lane) == sizeof (ContactLane));
      auto* out = static_cast<std::byte*> (slice.data);
      std::memcpy (out + sizeof (ContactLane) * start,
                   f.rows.data (),
                   f.rows.size () * sizeof (ContactLane));
      start += std::uint32_t (f.rows.size ());
    }
    return slice;
  }
}
