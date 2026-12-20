#pragma once

#include <moppe/nhal/nhal.hh>
#include <moppe/render/renderer.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace moppe::nhal::world {
  // A local index into analytic sections. A tiny foot can be narrower
  // than a ground texel. Keep the shape, rather than sampling its distance
  // into an atlas. Each cell has the whole list for a 60 cm band beyond
  // any edge, including corners in adjacent cells.
  inline Transient contact_grid (auto& arena,
                                 const render::FrameParams& frame) {
    using ContactLane = std::array<float, 4>;
    constexpr int side = 24;
    constexpr meters_t pitch = 2.f * u::m;
    constexpr meters_t band = .6f * u::m;
    const auto visit = [&] (const render::GroundContact& c, auto emit) {
      const auto delta =
        quantity_cast<isq::displacement> (c.at - frame.camera_pos);
      const auto pad = c.radius + c.half_length + band;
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
    if (frame.contact_view != render::ContactView::off)
      for (const auto& c : frame.contacts)
        visit (c, [&] (int cell, displacement_t) {
          ++cursor[cell];
          ++count;
        });
    if (!count) {
      const auto empty = arena.allocate (sizeof (ContactLane));
      std::memset (empty.data, 0, sizeof (ContactLane));
      return empty;
    }

    // One write-only frame slice. No indirect reads beyond the cell span.
    std::uint32_t start = 1 + side * side;
    const auto slice =
      arena.allocate ((start + 2 * count) * sizeof (ContactLane));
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
      visit (c, [&] (int cell, displacement_t delta) {
        const auto d = displacement_value (delta);
        const auto a = direction_value (c.along);
        put (cursor[cell]++,
             { d[0], d[2], meters_value (c.radius), float (c.kind) });
        put (cursor[cell]++,
             { a[0], a[2], meters_value (c.half_length), d[1] });
      });
    return slice;
  }
}
